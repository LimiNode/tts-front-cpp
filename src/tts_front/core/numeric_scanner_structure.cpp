#include "tts_front/core/numeric_scanner.hpp"
#include "tts_front/core/text/codepoint_classification.hpp"

#include <algorithm>

namespace tts_front::detail {

namespace {

bool embedded_start(const Utf8Document& document, const std::size_t index) {
    const auto& points = document.points;
    if (!index)
        return false;
    const auto previous = points[index - 1].value;
    return text::is_lexical_numeric_boundary(previous) ||
           (index > 1 &&
            (previous == '-' || previous == '/' || previous == '+' || previous == '=') &&
            text::is_lexical_numeric_boundary(points[index - 2].value));
}

// Only a joined lexical decimal may end before a separately owned field.
// A lexical integer, by contrast, may still own grouped or dimension tails.
bool joined_lexical_decimal(const Utf8Document& document,
                            const std::size_t index,
                            const std::size_t digits_end) {
    const auto& points = document.points;
    if (!index || digits_end >= points.size() ||
        (points[digits_end].value != ',' && points[digits_end].value != '.') ||
        !has_left_numeric_field(document, digits_end + 1))
        return false;
    const auto previous = points[index - 1].value;
    return (text::is_numeric_sign(points[index].value) && text::is_letter(previous)) ||
           (index > 1 && text::is_letter(points[index - 2].value) &&
            (text::is_numeric_sign(previous) || previous == '/' || previous == '='));
}

struct FieldLookahead {
    std::size_t integer_end;
    bool typed;
};

FieldLookahead inspect_field(const Utf8Document& document,
                             const std::size_t point,
                             const SourceRangeIndex* fields) {
    if (!fields || point >= document.points.size())
        return {point, false};
    const auto prefix = scan_numeric_prefix(document, point);
    if (!prefix.valid())
        return {point, false};
    const auto integer_end = scan_grouped_digits_end(document, prefix);
    const bool grouped = integer_end > prefix.digits_end;
    if (!grouped && !has_left_numeric_field(document, integer_end + 1))
        return {integer_end, false};
    // Before grouping a lexical matcher may own only the last triple.
    // After grouping, the same field is indexed under its complete left edge.
    const auto last = document.points[integer_end - 1].offset;
    const auto field = fields->first_overlap({last, 1});
    const bool typed =
        field && (field->offset == document.points[point].offset ||
                  (grouped && field->offset == document.points[integer_end - 3].offset));
    return {integer_end, typed};
}

} // namespace

bool starts_typed_field(const Utf8Document& document,
                        const std::size_t point,
                        const SourceRangeIndex* fields) {
    return inspect_field(document, point, fields).typed;
}

std::size_t next_separated_field(const Utf8Document& document, const std::size_t boundary) {
    const auto& points = document.points;
    if (boundary >= points.size() ||
        (points[boundary].value != ';' && !text::is_context_space(points[boundary].value)))
        return boundary;
    auto next = boundary + 1;
    while (next < points.size() && text::is_context_space(points[next].value))
        ++next;
    return next;
}

bool independent_typed_decimal_follows(const Utf8Document& document,
                                       const std::size_t boundary,
                                       const SourceRangeIndex* fields) {
    if (!fields)
        return false;
    const auto next = next_separated_field(document, boundary);
    return next != boundary && starts_typed_field(document, next, fields);
}

bool fraction_before_typed_decimal(const Utf8Document& document,
                                   const NumericSurface& numeric,
                                   const SourceRangeIndex* fields) {
    if (!fields || !has_left_numeric_field(document, numeric.digits_begin) ||
        !independent_typed_decimal_follows(document, numeric.digits_end, fields))
        return false;
    const auto fraction = numeric.digits_begin - 1;
    auto digits = fraction;
    while (digits && text::is_digit(document.points[digits - 1].value))
        --digits;
    return joined_lexical_decimal(document, numeric_sign_begin(document, digits), fraction);
}

namespace {

// Only a possible phone starts with a plain '+' followed by digits. Exponents,
// punctuated numbers and signed lexical quantities remain numeric candidates.
bool is_positive_quantity(const Utf8Document& document, const NumericSurface& surface) {
    const auto& points = document.points;
    auto probe = surface.digits_end;
    if (probe == points.size())
        return false;
    const auto next = points[probe].value;
    if (surface.exponent != ExponentState::None ||
        (text::is_numeric_connector(next) && next != '-' && next != '/'))
        return true;
    if (!text::is_group_space(next))
        return false;
    // A sign on the left of a connected range belongs to its first
    // operand. An isolated group can still be a phone number.
    const auto integer_end = scan_grouped_digits_end(document, surface);
    if (integer_end > probe && has_left_numeric_field(document, integer_end + 1)) {
        const auto fraction = scan_numeric_prefix(document, integer_end + 1);
        if (attached_group_end(document, fraction.digits_end) > fraction.digits_end)
            return true;
    }
    while (probe < points.size() && text::is_group_space(points[probe].value))
        ++probe;
    return probe < points.size() && text::is_letter(points[probe].value);
}

std::size_t next_structural_group(const Utf8Document& document, std::size_t start, bool grouped) {
    const auto& points = document.points;
    auto end = start;
    while (end < points.size() && text::is_digit(points[end].value))
        ++end;
    const auto width = end - start;
    const bool short_terminal =
        grouped && width && width < 3 &&
        (end == points.size() || text::is_lexical_numeric_boundary(points[end].value));
    return width >= 3 || short_terminal ? end : start;
}

bool scan_structural_surface(const Utf8Document& document,
                             bool parenthesized_prefix,
                             std::size_t initial_digit_count,
                             NumericStructure& analysis,
                             const SourceRangeIndex* fields) {
    const auto& points = document.points;
    bool saw_dot_decimal = false;
    if (analysis.phone) {
        while (analysis.end_index < points.size()) {
            if (text::is_digit(points[analysis.end_index].value)) {
                ++analysis.end_index;
                continue;
            }
            if (points[analysis.end_index].value == '-' ||
                points[analysis.end_index].value == '/') {
                ++analysis.separators;
                ++analysis.end_index;
                continue;
            }
            if (points[analysis.end_index].value == '(' ||
                points[analysis.end_index].value == ')') {
                ++analysis.end_index;
                continue;
            }
            if (text::is_group_space(points[analysis.end_index].value)) {
                auto probe = analysis.end_index + 1;
                while (probe < points.size() && text::is_group_space(points[probe].value))
                    ++probe;
                if (probe < points.size() && points[probe].value == '(') {
                    auto digit_probe = probe + 1;
                    while (digit_probe < points.size() &&
                           text::is_group_space(points[digit_probe].value))
                        ++digit_probe;
                    if (digit_probe < points.size() && text::is_digit(points[digit_probe].value)) {
                        analysis.end_index = probe;
                        continue;
                    }
                }
                if (probe < points.size() && text::is_digit(points[probe].value)) {
                    analysis.end_index = probe;
                    continue;
                }
            }
            break;
        }
        return saw_dot_decimal;
    }

    while (analysis.end_index < points.size()) {
        const auto value = points[analysis.end_index].value;
        // The delimiter and the entire operand form one structural step.
        // Do not feed a final triple back into a language recognizer, even
        // when an earlier decimal already incremented the separator count.
        const auto operand_end = attached_group_end(document, analysis.end_index);
        if (operand_end > analysis.end_index) {
            ++analysis.separators;
            analysis.grouped_seen = true;
            analysis.grouped_operand = true;
            analysis.malformed_compound = true;
            analysis.end_index = operand_end;
            continue;
        }
        if (analysis.grouped_operand && text::is_clause_separator(value))
            break;
        if (text::is_group_space(value) || value == '\n' || value == '\r') {
            bool nonbreaking = text::is_nonbreaking_space(value);
            auto probe = analysis.end_index + 1;
            while (probe < points.size() &&
                   (text::is_group_space(points[probe].value) || points[probe].value == '\n' ||
                    points[probe].value == '\r')) {
                nonbreaking = nonbreaking || text::is_nonbreaking_space(points[probe].value);
                ++probe;
            }
            if (probe < points.size() &&
                (points[probe].value == '%' || text::is_range_connector(points[probe].value))) {
                analysis.end_index = probe;
                continue;
            }
            if (analysis.has_range_connector && !analysis.grouped_operand &&
                probe < points.size() && text::is_digit(points[probe].value)) {
                analysis.end_index = probe;
                continue;
            }
            if (analysis.separators == 0 && initial_digit_count <= 3) {
                const auto group_end =
                    next_structural_group(document, probe, analysis.grouped_seen);
                if (group_end > probe) {
                    analysis.grouped_seen = true;
                    analysis.malformed_grouped =
                        analysis.malformed_grouped || group_end - probe != 3;
                    analysis.nonbreaking_grouped = analysis.nonbreaking_grouped || nonbreaking;
                    if (group_end < points.size() &&
                        text::is_lexical_numeric_boundary(points[group_end].value))
                        analysis.malformed_grouped = true;
                    analysis.end_index = group_end;
                    continue;
                }
            }
            break;
        }
        if (text::is_field_separator(value) &&
            (analysis.end_index + 1 >= points.size() ||
             !text::is_digit(points[analysis.end_index + 1].value))) {
            if (value == '.' && analysis.end_index + 1 < points.size() &&
                points[analysis.end_index + 1].value == '.') {
                auto probe = analysis.end_index;
                while (probe < points.size() && points[probe].value == '.')
                    ++probe;
                if (probe < points.size() && text::is_digit(points[probe].value)) {
                    analysis.malformed_compound = true;
                    analysis.end_index = probe;
                    continue;
                }
            }
            if (analysis.separators != 0 && analysis.end_index + 1 < points.size() &&
                (text::is_numeric_connector(points[analysis.end_index + 1].value) ||
                 text::is_digit(points[analysis.end_index + 1].value))) {
                analysis.malformed_compound = true;
                ++analysis.end_index;
                while (analysis.end_index < points.size() &&
                       (text::is_numeric_connector(points[analysis.end_index].value) ||
                        text::is_digit(points[analysis.end_index].value)))
                    ++analysis.end_index;
                continue;
            }
            break;
        }
        if (value == ';' && analysis.joined_lexical_decimal &&
            independent_typed_decimal_follows(document, analysis.end_index, fields))
            break;
        // A dimension ends before the next clause; other embedded fields
        // (e.g. a slash-delimited date tail) retain their connector grammar.
        if (value == ';' && analysis.begin >= 2 && points[analysis.begin - 1].value == 0x00d7 &&
            text::is_digit(points[analysis.begin - 2].value) &&
            analysis.end_index + 1 < points.size() &&
            text::is_context_space(points[analysis.end_index + 1].value))
            break;
        if (value == ')' && parenthesized_prefix)
            break;
        if (value == '[' || value == ']')
            break;
        if (text::is_numeric_connector(value)) {
            if (value == '.' && analysis.end_index + 1 < points.size() &&
                text::is_digit(points[analysis.end_index + 1].value))
                saw_dot_decimal = true;
            if (analysis.grouped_seen && text::is_field_separator(value))
                analysis.malformed_compound = true;
            if (value == '%') {
                analysis.has_percent = true;
                const auto probe = analysis.end_index + 1;
                if (probe < points.size() &&
                    (text::is_lexical_numeric_boundary(points[probe].value) ||
                     points[probe].value == '%'))
                    analysis.percent_attached_to_numeric = true;
            } else {
                ++analysis.separators;
            }
            if (text::is_range_connector(value))
                analysis.has_range_connector = true;
            if (!text::is_supported_numeric_separator(value) &&
                analysis.end_index + 1 < points.size() &&
                points[analysis.end_index + 1].value != ' ' &&
                points[analysis.end_index + 1].value != '\t' &&
                points[analysis.end_index + 1].value != '\n' &&
                points[analysis.end_index + 1].value != '\r')
                analysis.has_unsupported_numeric_connector = true;
            ++analysis.end_index;
            continue;
        }
        if (text::is_digit(value)) {
            ++analysis.end_index;
            continue;
        }
        break;
    }
    return saw_dot_decimal;
}

std::size_t scan_nonterminal_ellipsis(const std::vector<Utf8CodePoint>& points, std::size_t begin) {
    if (begin + 1 >= points.size() || points[begin].value != '.' || points[begin + 1].value != '.')
        return begin;
    auto continuation = begin;
    while (continuation < points.size() && points[continuation].value == '.')
        ++continuation;
    if (continuation >= points.size() ||
        (!text::is_letter(points[continuation].value) &&
         !text::is_digit(points[continuation].value) && points[continuation].value != '/' &&
         points[continuation].value != '#' && points[continuation].value != '$'))
        return begin;
    while (continuation < points.size() &&
           (text::is_letter(points[continuation].value) ||
            text::is_digit(points[continuation].value) || points[continuation].value == '/' ||
            points[continuation].value == '#' || points[continuation].value == '$'))
        ++continuation;
    return continuation;
}

} // namespace

std::size_t scan_rejected_group_tail(const Utf8Document& document, const std::size_t digits_end) {
    const auto& points = document.points;
    auto digits = digits_end;
    while (digits && text::is_digit(points[digits - 1].value))
        --digits;
    if (digits == digits_end)
        return digits_end;
    auto end = digits_end;
    while (end < points.size() && digits_end - digits <= 3) {
        auto next = end;
        while (next < points.size() && text::is_group_space(points[next].value))
            ++next;
        if (next == end)
            break;
        const auto group = next_structural_group(document, next, end != digits_end);
        if (group == next)
            break;
        end = group;
    }
    const bool grouped = end != digits_end;
    while (has_left_numeric_field(document, end + 1))
        end = scan_numeric_prefix(document, end + 1).digits_end;
    end = rejected_operand_end(document, end);
    if (grouped)
        while (end < points.size() && text::is_lexical_numeric_boundary(points[end].value))
            ++end;
    return end;
}

std::optional<NumericStructure> scan_numeric_structure(const Utf8Document& document,
                                                       std::size_t index,
                                                       NumericScanCursor& numeric,
                                                       AdmissionCursor& contextual,
                                                       const SourceRangeIndex* fields) {
    const auto& points = document.points;
    const auto candidate_surface =
        scan_candidate_surface(document, index, CandidateSurfaceKind::Numeric, &numeric);
    if (!candidate_surface.valid())
        return std::nullopt;
    const auto& surface = candidate_surface.numeric;
    if (fraction_before_typed_decimal(document, surface, fields))
        return std::nullopt;
    const bool positive =
        surface.sign == NumericSign::Plus && is_positive_quantity(document, surface);
    const bool negative =
        surface.sign == NumericSign::Minus || surface.sign == NumericSign::UnicodeMinus;
    NumericStructure analysis;
    analysis.begin = index;
    analysis.prefix_begin = scan_currency_prefix_begin(document, index);
    const bool currency_context = analysis.prefix_begin != index;
    analysis.phone = surface.sign == NumericSign::Plus && !positive;
    if (analysis.phone && currency_context)
        return std::nullopt;
    const auto spaced_continuation =
        scan_spaced_numeric_continuation(document, surface.end, CandidateSurfaceKind::Numeric);
    // Parentheses are ordinary sentence punctuation when they enclose a
    // numeric expression.  Treat a closing parenthesis as a boundary only
    // when the candidate was introduced by an opening parenthesis (or by
    // an opening parenthesis immediately followed by a currency sign).
    // An unmatched suffix such as `1.2)` remains fail-closed below.
    const bool parenthesized_prefix =
        (index > 0 && points[index - 1].value == '(') ||
        (index > 1 && points[index - 2].value == '(' &&
         (points[index - 1].value == '$' || points[index - 1].value == 0x20ac ||
          points[index - 1].value == 0xa3 || points[index - 1].value == 0xa5));
    analysis.end_index = index + 1;
    if (surface.exponent != ExponentState::None && candidate_surface.end > analysis.end_index)
        analysis.end_index = candidate_surface.end;
    if (!currency_context && spaced_continuation > surface.end) {
        analysis.malformed_compound = true;
        analysis.end_index = spaced_continuation;
    }
    if (surface.exponent != ExponentState::None)
        analysis.malformed_compound = true;
    const auto initial_digit_index = surface.digits_end;
    const auto initial_digit_count = analysis.phone ? 0 : surface.digits_end - surface.digits_begin;
    analysis.joined_lexical_decimal =
        fields && joined_lexical_decimal(document, index, initial_digit_index);
    // A leading sign is not part of the supported clock-time grammar. Keep
    // the complete signed expression atomic so the time normalizer cannot
    // match the unsigned suffix after this admission pass.
    const bool signed_time = negative && initial_digit_count > 0 &&
                             initial_digit_index + 1 < points.size() &&
                             points[initial_digit_index].value == ':' &&
                             text::is_digit(points[initial_digit_index + 1].value);
    if (surface.sign == NumericSign::UnicodeMinus)
        analysis.malformed_compound = true;
    analysis.dotted_decimal = scan_structural_surface(
        document, parenthesized_prefix, initial_digit_count, analysis, fields);
    // Currency-prefixed malformed forms (`$ 1`, `$-1`, `$−1`) enter this
    // pass at their numeric component.  Once that context is known, use
    // the same typed endpoint as supported currency cores so an attached
    // or spaced connector tail cannot be rewritten independently.
    if (currency_context) {
        const auto currency_end =
            scan_admission(document, analysis.end_index, CandidateSurfaceKind::Currency).end;
        if (currency_end > analysis.end_index) {
            analysis.malformed_compound = true;
            analysis.end_index = currency_end;
        }
    }
    // Use the shared contextual scanner to catch a combining-mark tail
    // after a connector or lexical short-unit surface. This keeps
    // `2 ú1`, `2 ú/1`, and `2 /́3` atomic without affecting ordinary
    // decomposed words such as `2 café`.
    if (numeric.has_combining(surface.end, points.size())) {
        const auto contextual_end =
            scan_admission(
                document, candidate_surface, CandidateSurfaceKind::Contextual, &contextual)
                .end;
        if (contextual_end > candidate_surface.end &&
            numeric.has_combining(surface.end, contextual_end)) {
            analysis.malformed_compound = true;
            analysis.end_index = contextual_end;
        } else if (candidate_surface.end > analysis.end_index &&
                   numeric.has_combining(surface.end, candidate_surface.end) &&
                   std::any_of(points.begin() + static_cast<std::ptrdiff_t>(surface.end),
                               points.begin() + static_cast<std::ptrdiff_t>(candidate_surface.end),
                               [](const auto& point) {
                                   return point.value == '/' || point.value == '#' ||
                                          point.value == '$' || point.value == '%' ||
                                          point.value == '=' || point.value == '*' ||
                                          text::is_range_connector(point.value);
                               })) {
            analysis.malformed_compound = true;
            analysis.end_index = candidate_surface.end;
        }
    }
    // Signed numeric candidates are already fail-closed when their
    // lexical continuation contains a combining mark. Extend the same
    // atomic span across a spaced suffix so a mixed path cannot leave
    // the mark outside the diagnostic (for example `+2.5 ú`).
    if ((positive || negative) && analysis.end_index < points.size()) {
        const auto suffix = scan_lexical_suffix(document, analysis.end_index);
        if (numeric.has_combining(suffix.continuation_begin, suffix.end)) {
            analysis.malformed_compound = true;
            analysis.end_index = suffix.end;
            const auto continuation = scan_candidate_continuation(
                document, analysis.end_index, CandidateSurfaceKind::Contextual);
            analysis.end_index = std::max(analysis.end_index, continuation);
        }
    }
    const auto numeric_continuation =
        scan_candidate_continuation(document, surface.end, CandidateSurfaceKind::Numeric, &numeric);
    const auto numeric_has_combining = numeric.has_combining(surface.end, numeric_continuation);
    if (numeric_has_combining) {
        analysis.malformed_compound = true;
        analysis.end_index = std::max(analysis.end_index, numeric_continuation);
        const auto suffix = scan_lexical_suffix(document, analysis.end_index);
        if (suffix.end > suffix.continuation_begin)
            analysis.end_index = suffix.end;
        analysis.end_index = std::max(
            analysis.end_index,
            scan_admission(document, analysis.end_index, CandidateSurfaceKind::Contextual).end);
    }
    if (surface.malformed_combining ||
        (candidate_surface.has_combining && analysis.end_index < points.size() &&
         text::is_combining_mark(points[analysis.end_index].value))) {
        analysis.malformed_compound = true;
        auto combining_end = analysis.end_index;
        while (combining_end < points.size() &&
               text::is_combining_mark(points[combining_end].value))
            ++combining_end;
        analysis.end_index = scan_lexical_suffix(document, combining_end).end;
    }
    if (numeric_has_combining || surface.malformed_combining || candidate_surface.has_combining) {
        while (analysis.end_index < points.size() &&
               text::is_combining_mark(points[analysis.end_index].value))
            ++analysis.end_index;
        analysis.end_index = std::max(
            analysis.end_index,
            scan_admission(document, analysis.end_index, CandidateSurfaceKind::Contextual).end);
    }
    if ((positive || surface.sign == NumericSign::UnicodeMinus) &&
        analysis.end_index < points.size()) {
        if (surface.exponent != ExponentState::None) {
            analysis.malformed_compound = true;
            analysis.end_index = std::max(analysis.end_index, surface.end);
            if (surface.exponent == ExponentState::Complete) {
                analysis.end_index =
                    scan_numeric_continuation_points(document, analysis.end_index, false);
                while (analysis.end_index < points.size()) {
                    const auto value = points[analysis.end_index].value;
                    if (text::is_horizontal_space(value)) {
                        auto probe = analysis.end_index;
                        while (probe < points.size() &&
                               text::is_horizontal_space(points[probe].value))
                            ++probe;
                        auto word_end = probe;
                        while (word_end < points.size() && text::is_letter(points[word_end].value))
                            ++word_end;
                        if (word_end == probe)
                            break;
                        analysis.end_index = word_end;
                        continue;
                    }
                    if (text::is_digit(value) || text::is_letter(value) ||
                        text::is_combining_mark(value) || value == '%' || value == '#' ||
                        value == '$' || value == '/' || value == '+' || value == '-' ||
                        text::is_range_connector(value)) {
                        ++analysis.end_index;
                        continue;
                    }
                    break;
                }
            }
        }
        // The existing Unicode-minus surface owns up to two following
        // words; a leading plus owns one. Do not consume a trailing space.
        const auto limit = surface.sign == NumericSign::UnicodeMinus ? 2 : 1;
        for (int word = 0; word < limit; ++word) {
            auto begin = analysis.end_index;
            while (begin < points.size() && text::is_horizontal_space(points[begin].value))
                ++begin;
            auto end = begin;
            while (end < points.size() && text::is_letter(points[end].value))
                ++end;
            if (end == begin)
                break;
            analysis.malformed_compound = true;
            analysis.end_index = end;
        }
    }
    if (initial_digit_count > 9 && analysis.end_index < points.size() &&
        text::is_lexical_numeric_boundary(points[analysis.end_index].value)) {
        while (analysis.end_index < points.size() &&
               text::is_lexical_numeric_boundary(points[analysis.end_index].value))
            ++analysis.end_index;
    }
    if (initial_digit_count > 9 && analysis.end_index < points.size() &&
        text::is_group_space(points[analysis.end_index].value)) {
        auto probe = analysis.end_index;
        while (probe < points.size() && text::is_group_space(points[probe].value))
            ++probe;
        while (probe < points.size() && text::is_letter(points[probe].value))
            ++probe;
        if (probe > analysis.end_index)
            analysis.end_index = probe;
    }
    if (currency_context && analysis.has_percent)
        analysis.end_index = scan_numeric_continuation_points(document, analysis.end_index, false);
    if (signed_time)
        analysis.malformed_compound = true;
    return analysis;
}

SourceSpan scan_numeric_postfix(const Utf8Document& document,
                                NumericStructure& analysis,
                                bool malformed_dotted_percentage) {
    const auto& points = document.points;
    const auto index = analysis.begin;
    if (malformed_dotted_percentage) {
        analysis.malformed_compound = true;
        const auto continuation =
            scan_numeric_continuation_points(document, analysis.end_index, false);
        if (continuation != analysis.end_index)
            analysis.end_index = continuation;
        auto suffix_end = analysis.end_index;
        while (suffix_end < points.size() && text::is_letter(points[suffix_end].value))
            ++suffix_end;
        if (suffix_end > analysis.end_index) {
            analysis.malformed_compound = true;
            analysis.end_index = suffix_end;
        }
        if (analysis.end_index < points.size() &&
            (points[analysis.end_index].value == '/' || points[analysis.end_index].value == '#' ||
             points[analysis.end_index].value == '$')) {
            ++analysis.end_index;
            while (analysis.end_index < points.size() &&
                   (text::is_digit(points[analysis.end_index].value) ||
                    text::is_letter(points[analysis.end_index].value) ||
                    text::is_combining_mark(points[analysis.end_index].value)))
                ++analysis.end_index;
        }
    }
    if (analysis.has_percent && analysis.end_index < points.size() &&
        text::is_lexical_numeric_boundary(points[analysis.end_index].value)) {
        while (analysis.end_index < points.size() &&
               text::is_lexical_numeric_boundary(points[analysis.end_index].value))
            ++analysis.end_index;
        analysis.percent_attached_to_numeric = true;
    }
    // A dotted foreign percentage immediately followed by a technical
    // identifier is one unsupported candidate (for example
    // `1.5%RTX-4090`).  The technical pass deliberately leaves that
    // identifier visible so the warning can cover the complete source
    // span; consume its lexical tail here instead of emitting two
    // diagnostics.
    if (analysis.has_percent && analysis.end_index < points.size()) {
        const auto continuation = scan_candidate_continuation(
            document, analysis.end_index, CandidateSurfaceKind::Technical);
        if (continuation != analysis.end_index) {
            analysis.malformed_compound = true;
            analysis.end_index = continuation;
        }
    }
    // A terminal currency/hash connector is not a supported postfix
    // notation. Preserve it atomically instead of letting the generic
    // number pass rewrite only the leading digits (`1$` -> `one$`).
    if (analysis.end_index < points.size() &&
        (points[analysis.end_index].value == '$' || points[analysis.end_index].value == '#')) {
        analysis.malformed_compound = true;
        ++analysis.end_index;
        while (analysis.end_index < points.size() &&
               (text::is_digit(points[analysis.end_index].value) ||
                text::is_letter(points[analysis.end_index].value) ||
                text::is_combining_mark(points[analysis.end_index].value)))
            ++analysis.end_index;
    }
    // A clock-like expression followed by percent is not an standalone
    // percent candidate (`1:02%`). Keep the whole expression.
    if (analysis.has_percent &&
        std::any_of(points.begin() + static_cast<std::ptrdiff_t>(index),
                    points.begin() + static_cast<std::ptrdiff_t>(analysis.end_index),
                    [](const Utf8CodePoint& point) { return point.value == ':'; }))
        analysis.malformed_compound = true;
    const auto lexical_suffix = analysis.grouped_operand
                                    ? scan_operand_suffix(document, analysis.end_index)
                                    : scan_lexical_suffix(document, analysis.end_index);
    if (lexical_suffix.end > lexical_suffix.continuation_begin) {
        const auto suffix_begin = lexical_suffix.continuation_begin;
        const auto word_end = lexical_suffix.end;
        auto suffix_end = word_end;
        // Include a dotted continuation such as `unit.foo`; a final
        // period by itself remains a valid abbreviation.
        if (suffix_end < points.size() && points[suffix_end].value == '.' &&
            suffix_end + 1 < points.size() && text::is_letter(points[suffix_end + 1].value)) {
            ++suffix_end;
            while (suffix_end < points.size() && text::is_letter(points[suffix_end].value))
                ++suffix_end;
        }
        analysis.dotted_suffix = suffix_end != word_end;
        return document.span_from_codepoints(suffix_begin, suffix_end);
    }
    return {};
}

void finish_numeric_structure(const Utf8Document& document,
                              NumericStructure& analysis,
                              SourceSpan suffix,
                              bool known_stem,
                              bool valid_surface,
                              const SourceRangeIndex* fields) {
    const auto& points = document.points;
    const auto index = analysis.begin;
    if (known_stem) {
        const auto suffix_end = suffix.codepoint_end;
        if (!valid_surface || analysis.dotted_suffix || analysis.grouped_operand) {
            analysis.malformed_compound = true;
            analysis.end_index = suffix_end;
            // Once a language-owned suffix is rejected, consume any
            // attached or spaced continuation through the shared scanner
            // before the next normalizer can see a trailing number.
            analysis.end_index =
                std::max(analysis.end_index,
                         scan_candidate_continuation(
                             document, analysis.end_index, CandidateSurfaceKind::Contextual));
            analysis.end_index =
                std::max(analysis.end_index,
                         scan_spaced_numeric_continuation(
                             document, analysis.end_index, CandidateSurfaceKind::Contextual));
        }
        // An abbreviation ellipsis is terminal only when it is
        // followed by ordinary punctuation or the end of input.
        // `unit...foo` and `unit.../2` are unsupported continuations
        // and must remain one atomic candidate.
        if (!analysis.dotted_suffix) {
            const auto continuation = scan_nonterminal_ellipsis(points, suffix_end);
            if (continuation != suffix_end) {
                analysis.malformed_compound = true;
                analysis.end_index = continuation;
            }
        }
    }
    const bool embedded = embedded_start(document, index);
    if (embedded) {
        std::size_t grouped_end = analysis.end_index;
        while (grouped_end < points.size()) {
            auto probe = grouped_end;
            while (probe < points.size() &&
                   (text::is_group_space(points[probe].value) || points[probe].value == '\n' ||
                    points[probe].value == '\r'))
                ++probe;
            const auto group_begin = probe;
            if (analysis.joined_lexical_decimal && group_begin != grouped_end &&
                group_begin < points.size()) {
                const auto field = inspect_field(document, group_begin, fields);
                if (field.typed)
                    break;
                // Reuse the complete integer even on a miss. Restarting at
                // each untyped triple would walk the same suffix repeatedly.
                if (text::is_digit(points[group_begin].value))
                    probe = field.integer_end;
            }
            while (probe < points.size() && text::is_digit(points[probe].value))
                ++probe;
            if (probe == group_begin)
                break;
            while (probe < points.size()) {
                const auto value = points[probe].value;
                if (text::is_field_separator(value) && probe + 1 < points.size() &&
                    text::is_digit(points[probe + 1].value)) {
                    probe += 1;
                    while (probe < points.size() && text::is_digit(points[probe].value))
                        ++probe;
                    continue;
                }
                if (value == '%') {
                    ++probe;
                    continue;
                }
                break;
            }
            grouped_end = probe;
        }
        analysis.end_index = grouped_end;
    }
    if (analysis.malformed_grouped) {
        while (analysis.end_index < points.size() &&
               text::is_lexical_numeric_boundary(points[analysis.end_index].value))
            ++analysis.end_index;
    }
    analysis.embedded = embedded;
    const auto currency_prefix_begin = analysis.prefix_begin;
    const bool currency_prefix = currency_prefix_begin != index;
    const bool signed_currency_prefix =
        currency_prefix && text::is_numeric_sign(points[currency_prefix_begin].value);
    auto currency_symbol = currency_prefix_begin + (signed_currency_prefix ? 1 : 0);
    while (currency_symbol < index && text::is_horizontal_space(points[currency_symbol].value))
        ++currency_symbol;
    analysis.signed_currency = signed_currency_prefix;
    analysis.currency_symbol = currency_symbol;
}

} // namespace tts_front::detail
