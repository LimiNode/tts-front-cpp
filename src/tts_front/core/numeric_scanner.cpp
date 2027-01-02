#include "tts_front/core.hpp"
#include "tts_front/core/text/codepoint_classification.hpp"

#include <algorithm>
#include <cassert>
#include <unordered_map>
#include <utility>

namespace tts_front::detail {

namespace {

bool mixed_quantity_left_boundary(const std::uint32_t value) {
    return text::is_horizontal_space(value) || value == '\n' || value == '\r' ||
           text::is_opening_delimiter(value);
}

bool has_left_numeric_field(std::string_view input, std::size_t begin) {
    // Both the digits and field separators are ASCII, also in a UTF-8 input.
    return begin > 1 && begin < input.size() && text::is_digit(input[begin - 2]) &&
           text::is_field_separator(input[begin - 1]) && text::is_digit(input[begin]);
}

std::size_t scan_candidate_continuation_impl(const Utf8Document& document,
                                             std::size_t begin,
                                             CandidateSurfaceKind kind,
                                             NumericScanCursor* memo);

bool exponent_marker_at(const Utf8Document& document, std::size_t point) {
    const auto& points = document.points;
    return point && point < points.size() &&
           (points[point].value == 'e' || points[point].value == 'E') &&
           text::is_digit(points[point - 1].value);
}

NumericSurface scan_numeric_surface_impl(const Utf8Document& document,
                                         std::size_t begin,
                                         CandidateSurfaceKind kind,
                                         NumericScanCursor* cursor = nullptr);

bool is_phrase_dash(const Utf8Document& document,
                    std::size_t point,
                    const CandidateSurfaceKind kind) {
    if (kind != CandidateSurfaceKind::SignedColon || point >= document.points.size())
        return false;
    const auto value = document.points[point].value;
    const bool sentence_dash = value == 0x2013 || value == 0x2014 ||
                               ((value == '-' || text::is_range_connector(value)) && point > 0 &&
                                text::is_horizontal_space(document.points[point - 1].value));
    if (!sentence_dash)
        return false;
    ++point;
    while (point < document.points.size() &&
           text::is_horizontal_space(document.points[point].value))
        ++point;
    return point == document.points.size() || !text::is_digit(document.points[point].value);
}

bool is_continuation_connector(const std::uint32_t value, const CandidateSurfaceKind kind) {
    if (kind == CandidateSurfaceKind::Numeric)
        return text::is_numeric_separator(value) && value != '/' && value != '=';
    return text::is_numeric_separator(value) || value == '#' || value == '$' || value == '*';
}

bool is_spaced_connector(const std::uint32_t value, const CandidateSurfaceKind kind) {
    return kind != CandidateSurfaceKind::Numeric && !text::is_field_separator(value) &&
           is_continuation_connector(value, kind);
}

// Re-entry from a previous connector cannot turn a separate currency
// prefix into an attached infix. A postfix such as " $/4" has no amount.
bool separate_currency_field(const Utf8Document& document,
                             std::size_t connector,
                             CandidateSurfaceKind kind) {
    const auto& points = document.points;
    if (kind != CandidateSurfaceKind::SignedColon || !connector ||
        !text::is_currency_symbol(points[connector].value) ||
        !text::is_group_space(points[connector - 1].value))
        return false;
    auto amount = connector + 1;
    while (amount < points.size() && text::is_group_space(points[amount].value))
        ++amount;
    return is_numeric_surface_start(document, amount);
}

bool has_dollar_prefix(const Utf8Document& document, std::size_t begin) {
    const auto& points = document.points;
    while (begin > 0 && text::is_horizontal_space(points[begin - 1].value))
        --begin;
    while (begin > 0 && (text::is_digit(points[begin - 1].value) ||
                         points[begin - 1].value == '.' || points[begin - 1].value == ','))
        --begin;
    if (begin > 0 && text::is_numeric_sign(points[begin - 1].value)) {
        --begin;
        while (begin > 0 && text::is_horizontal_space(points[begin - 1].value))
            --begin;
    }
    return begin > 0 && points[begin - 1].value == '$';
}

AdmissionOutcome merge_admission_outcome(const AdmissionOutcome current,
                                         const AdmissionOutcome step) {
    if (step == AdmissionOutcome::None)
        return current;
    if (current == AdmissionOutcome::None || current == step)
        return step;
    return AdmissionOutcome::Compound;
}

bool record_admission_step(AdmissionResult& result,
                           std::size_t& end,
                           const std::size_t next,
                           const AdmissionOutcome outcome) {
    if (next <= end)
        return false;
    const auto recorded_outcome =
        outcome == AdmissionOutcome::None ? AdmissionOutcome::Compound : outcome;
    result.outcome = merge_admission_outcome(result.outcome, recorded_outcome);
    end = next;
    result.end = end;
    return true;
}

AdmissionOutcome classify_admission_step(const Utf8Document& document,
                                         const std::size_t begin,
                                         const std::size_t attached,
                                         const std::size_t spaced,
                                         const std::size_t punctuated) {
    if (punctuated > std::max(attached, spaced))
        return AdmissionOutcome::Punctuated;
    if (begin < document.points.size() && text::is_horizontal_space(document.points[begin].value) &&
        spaced > begin)
        return AdmissionOutcome::Spaced;
    if (attached > begin)
        return AdmissionOutcome::Attached;
    if (spaced > begin)
        return AdmissionOutcome::Spaced;
    return AdmissionOutcome::None;
}

std::size_t scan_punctuated_continuation(const Utf8Document& document,
                                         const std::size_t begin,
                                         const CandidateSurfaceKind kind,
                                         AdmissionCursor* memo) {
    const auto& points = document.points;
    auto punctuation = begin;
    while (punctuation < points.size() && text::is_field_separator(points[punctuation].value))
        ++punctuation;
    if (punctuation == begin || punctuation >= points.size())
        return begin;

    const auto connector = points[punctuation].value;
    if (!is_spaced_connector(connector, kind))
        return begin;

    auto next = punctuation + 1;
    while (next < points.size() && text::is_horizontal_space(points[next].value))
        ++next;
    if (next >= points.size())
        return begin;
    const auto numeric = scan_numeric_surface_impl(document, next, kind);
    if (numeric.valid())
        return numeric.continuation_end;
    const auto lexical = scan_candidate_continuation_impl(document, punctuation, kind, memo);
    return lexical > punctuation ? lexical : begin;
}

} // namespace

bool AdmissionCursor::reuse_tail(AdmissionResult& result, Grammar requested) {
    if (tails.empty()) {
        grammar = requested;
        tails.resize(continuations.size());
    }
    assert(grammar == requested);
    const auto& suffix = tails[result.end];
    if (suffix.end == uncomputed)
        return false;
    result.outcome = merge_admission_outcome(result.outcome, suffix.outcome);
    finish_tail(result.end);
    result.end = suffix.end;
    return true;
}

void AdmissionCursor::finish_tail(const std::size_t point) {
    if (tails[point].end == uncomputed)
        tails[point] = {point, AdmissionOutcome::None};
    auto suffix = tails[point];
    for (auto step = path.rbegin(); step != path.rend(); ++step) {
        suffix.outcome = merge_admission_outcome(step->second, suffix.outcome);
        tails[step->first] = suffix;
    }
    path.clear();
}

NumericScanCursor::NumericScanCursor(const Utf8Document& document)
    : continuations(document.points.size() + 1, uncomputed), source(&document) {
    for (std::size_t point = 0; point < document.points.size(); ++point)
        if (text::is_combining_mark(document.points[point].value))
            combining.push_back(point);
}

bool NumericScanCursor::has_combining(const std::size_t begin, const std::size_t end) const {
    const auto mark = std::lower_bound(combining.begin(), combining.end(), begin);
    return mark != combining.end() && *mark < end;
}

void NumericScanCursor::check(const Utf8Document& document) const {
    assert(source == &document);
    (void)document;
}

void NumericScanCursor::check(const Utf8Document& document, const CandidateSurfaceKind kind) {
    check(document);
    assert(!surface_kind || *surface_kind == kind);
    surface_kind = kind;
}

std::size_t scan_digits_end(std::string_view input, std::size_t begin) {
    while (begin < input.size() && text::is_digit(input[begin]))
        ++begin;
    return begin;
}

std::size_t skip_numeric_space(std::string_view input, std::size_t begin) {
    while (begin < input.size() &&
           (input[begin] == ' ' || (input[begin] >= '\t' && input[begin] <= '\r')))
        ++begin;
    return begin;
}

std::optional<NumericLiteral>
next_numeric_literal(std::string_view input, std::size_t from, std::string_view separators) {
    auto digits = from;
    while (digits < input.size() && !text::is_digit(input[digits]))
        ++digits;
    if (digits >= input.size())
        return std::nullopt;
    const auto integer_end = scan_digits_end(input, digits);
    auto end = integer_end;
    if (end + 1 < input.size() && separators.find(input[end]) != separators.npos &&
        text::is_digit(input[end + 1]))
        end = scan_digits_end(input, end + 1);
    const auto begin = digits > from && input[digits - 1] == '-' ? digits - 1 : digits;
    return NumericLiteral{begin, integer_end, end};
}

std::size_t
grouped_literal_end(std::string_view input, std::size_t digits, DigitGrouping grouping) {
    const auto first = scan_digits_end(input, digits);
    if (first == digits || first - digits > 3)
        return 0;
    auto end = first;
    while (end < input.size()) {
        const auto start = grouping == DigitGrouping::Comma ? end + (input[end] == ',')
                                                            : skip_numeric_space(input, end);
        if (start == end || start + 3 > input.size() || !text::is_digit(input[start]) ||
            !text::is_digit(input[start + 1]) || !text::is_digit(input[start + 2]))
            break;
        // Whitespace groups require an entire triple. For commas retain
        // the longest syntactic prefix; admission rejects a partial field.
        if (grouping == DigitGrouping::Space && start + 3 < input.size() &&
            text::is_digit(input[start + 3]))
            break;
        end = start + 3;
    }
    if (end == first)
        return 0;
    if (grouping == DigitGrouping::Comma && end + 1 < input.size() && input[end] == '.' &&
        text::is_digit(input[end + 1]))
        end = scan_digits_end(input, end + 1);
    return end;
}

std::optional<SourceRange>
next_grouped_literal(std::string_view input, std::size_t from, DigitGrouping grouping) {
    auto cursor = from;
    while (const auto token = next_numeric_literal(input, cursor)) {
        cursor = token->end;
        auto begin = token->begin;
        const auto digits = begin + (input[begin] == '-');
        // Do not walk a grouped tail from a fractional/clock component:
        // its next digit run can be the head of an independent amount.
        if (cursor - digits > 3 || has_left_numeric_field(input, digits))
            continue;
        if (begin && (begin == from || text::is_digit(input[begin - 1]))) {
            if (begin == digits)
                continue;
            begin = digits;
        }
        if (const auto end = grouped_literal_end(input, digits, grouping))
            return SourceRange{begin, end - begin};
    }
    return std::nullopt;
}

std::size_t percent_end(std::string_view input, std::size_t magnitude_end) {
    const auto suffix = skip_numeric_space(input, magnitude_end);
    return suffix < input.size() && input[suffix] == '%' ? suffix + 1 : 0;
}

std::optional<NumericLiteral> next_delimited_literal(std::string_view input,
                                                     std::size_t from,
                                                     std::string_view separators,
                                                     std::string_view excluded_delimiters) {
    auto cursor = from;
    while (auto token = next_numeric_literal(input, cursor, separators)) {
        cursor = token->integer_end;
        const auto begin = token->begin;
        if (begin != 0) {
            const auto previous = static_cast<unsigned char>(input[begin - 1]);
            const bool delimiter = begin > from && !text::is_digit(previous) &&
                                   !(previous >= 'a' && previous <= 'z') &&
                                   !(previous >= 'A' && previous <= 'Z') &&
                                   excluded_delimiters.find(input[begin - 1]) == input.npos;
            if (!delimiter) {
                if (input[begin] != '-' || excluded_delimiters.find('-') != input.npos)
                    continue;
                ++token->begin; // The hyphen itself is the consumed delimiter.
            }
        }
        return token;
    }
    return std::nullopt;
}

std::optional<SourceRange> next_generic_number(std::string_view input, std::size_t from) {
    while (const auto token = next_delimited_literal(input, from, {}, "_,.:")) {
        from = token->end;
        if (from + 1 < input.size() && text::is_field_separator(input[from]) &&
            text::is_digit(input[from + 1]))
            continue;
        return SourceRange{token->begin, from - token->begin};
    }
    return std::nullopt;
}

std::optional<NumericLiteral> next_mixed_literal(std::string_view input,
                                                 std::size_t from,
                                                 std::string_view separators,
                                                 std::string_view extra_prefixes,
                                                 MixedSearch search) {
    const auto anchored = [&](std::size_t begin) {
        if (begin == 0)
            return true;
        if (begin <= from)
            return false;
        const auto before = input[begin - 1];
        if (search == MixedSearch::Malformed)
            return !text::is_digit(before) && before != '.' && before != ',';
        return mixed_quantity_left_boundary(previous_codepoint(input, begin).value);
    };
    auto cursor = from;
    while (auto token = next_numeric_literal(input, cursor, separators)) {
        const auto digits = token->begin + (input[token->begin] == '-');
        cursor = token->integer_end;
        if (digits > from && extra_prefixes.find(input[digits - 1]) != input.npos)
            token->begin = digits - 1;
        if (!anchored(token->begin)) {
            if (token->begin == digits || !anchored(digits))
                continue;
            token->begin = digits;
        }
        if (input[token->begin] == '$' && search == MixedSearch::Candidate &&
            token->end < input.size()) {
            const auto next = input[token->end];
            if (text::is_digit(next) || (next >= 'A' && next <= 'Z') ||
                (next >= 'a' && next <= 'z') || next == '_') {
                if (!token->decimal())
                    continue;
                // A dot is a legal terminator of the integer dollar core.
                token->end = token->integer_end;
            }
        }
        return token;
    }
    return std::nullopt;
}

NumericSurface scan_numeric_prefix(const Utf8Document& document, std::size_t begin) {
    NumericSurface surface;
    surface.digits_begin = begin;
    surface.digits_end = begin;
    surface.end = begin;
    surface.continuation_end = begin;
    if (begin >= document.points.size())
        return surface;
    const auto first = document.points[begin].value;
    if (text::is_numeric_sign(first)) {
        surface.sign = first == '+'
                           ? NumericSign::Plus
                           : (first == '-' ? NumericSign::Minus : NumericSign::UnicodeMinus);
        surface.digits_begin = begin + 1;
    }
    surface.digits_end = surface.digits_begin;
    while (surface.digits_end < document.points.size() &&
           text::is_digit(document.points[surface.digits_end].value))
        ++surface.digits_end;
    if (!surface.valid())
        return surface;
    surface.end = surface.digits_end;
    surface.continuation_end = surface.end;
    return surface;
}

namespace {

template <typename Scan>
std::size_t scan_endpoint(const Utf8Document& document,
                          const std::size_t begin,
                          std::vector<std::size_t>* ends,
                          Scan scan) {
    if (!ends || begin >= document.points.size())
        return scan(begin);
    if (ends->empty())
        ends->resize(document.points.size(), NumericScanCursor::uncomputed);
    auto& end = (*ends)[begin];
    if (end == NumericScanCursor::uncomputed)
        end = scan(begin);
    return end;
}

template <typename Accept>
std::size_t scan_run(const Utf8Document& document,
                     std::size_t begin,
                     std::vector<std::size_t>* ends,
                     Accept accepts) {
    const auto& points = document.points;
    if (begin >= points.size() || !accepts(points[begin].value))
        return begin;
    return scan_endpoint(document, begin, ends, [&](std::size_t end) {
        ++end;
        while (end < points.size() && accepts(points[end].value))
            ++end;
        return end;
    });
}

NumericSurface scan_numeric_surface_impl(const Utf8Document& document,
                                         std::size_t begin,
                                         const CandidateSurfaceKind kind,
                                         NumericScanCursor* cursor) {
    auto surface = scan_numeric_prefix(document, begin);
    if (!surface.valid())
        return surface;
    if (exponent_marker_at(document, surface.end)) {
        surface.exponent = ExponentState::Incomplete;
        ++surface.end;
        if (surface.end < document.points.size() && (document.points[surface.end].value == '+' ||
                                                     document.points[surface.end].value == '-'))
            ++surface.end;
        const auto exponent_begin = surface.end;
        while (surface.end < document.points.size() &&
               text::is_digit(document.points[surface.end].value))
            ++surface.end;
        if (surface.end > exponent_begin) {
            surface.exponent = ExponentState::Complete;
        } else if (surface.end < document.points.size()) {
            surface.exponent = ExponentState::InvalidContinuation;
            if (cursor && cursor->invalid_begin <= surface.end && surface.end < cursor->invalid_end)
                surface.end = cursor->invalid_end;
            while (surface.end < document.points.size() &&
                   (text::is_digit(document.points[surface.end].value) ||
                    text::is_letter(document.points[surface.end].value) ||
                    text::is_combining_mark(document.points[surface.end].value) ||
                    (kind == CandidateSurfaceKind::SignedColon
                         ? (is_continuation_connector(document.points[surface.end].value, kind) &&
                            !is_phrase_dash(document, surface.end, kind))
                         : (text::is_ascii_punctuation(document.points[surface.end].value) ||
                            text::is_range_connector(document.points[surface.end].value)))))
                ++surface.end;
            if (cursor) {
                cursor->invalid_begin = exponent_begin;
                cursor->invalid_end = surface.end;
            }
        }
    }
    surface.continuation_end = surface.end;
    // Combining marks belong to the numeric surface even though they are not
    // part of the digit grammar.  Keeping them in continuation_end lets all
    // admission paths apply the same byte-accurate boundary policy.
    if (surface.continuation_end < document.points.size() &&
        text::is_combining_mark(document.points[surface.continuation_end].value))
        surface.malformed_combining = true;
    while (surface.continuation_end < document.points.size() &&
           text::is_combining_mark(document.points[surface.continuation_end].value))
        ++surface.continuation_end;
    if (surface.exponent != ExponentState::None && surface.end < document.points.size() &&
        (document.points[surface.end].value == '#' || document.points[surface.end].value == '$')) {
        auto suffix_end = surface.end + 1;
        while (suffix_end < document.points.size() &&
               (text::is_digit(document.points[suffix_end].value) ||
                text::is_letter(document.points[suffix_end].value) ||
                text::is_combining_mark(document.points[suffix_end].value) ||
                document.points[suffix_end].value == '_'))
            ++suffix_end;
        if (suffix_end > surface.end + 1)
            surface.continuation_end = suffix_end;
    }
    const auto suffix = scan_lexical_suffix(document, surface.continuation_end, cursor);
    const auto suffix_begin = suffix.continuation_begin;
    const auto suffix_end = suffix.end;
    if (suffix_end > suffix_begin)
        surface.continuation_end = suffix_end;
    else if (suffix_begin < document.points.size() &&
             (document.points[suffix_begin].value == '/' ||
              document.points[suffix_begin].value == '%')) {
        const auto connector_end = scan_run(document,
                                            suffix_begin + 1,
                                            cursor ? &cursor->connector_ends : nullptr,
                                            [](std::uint32_t value) {
                                                return text::is_letter(value) ||
                                                       text::is_combining_mark(value) ||
                                                       text::is_digit(value);
                                            });
        if (connector_end > suffix_begin + 1)
            surface.continuation_end = connector_end;
    }
    return surface;
}

} // namespace

NumericSurface scan_numeric_surface(const Utf8Document& document, std::size_t begin) {
    return scan_numeric_surface_impl(document, begin, CandidateSurfaceKind::Numeric);
}

bool has_context_boundary(const std::string_view input, const std::size_t byte_begin) {
    return !text::is_lexical_numeric_boundary(previous_codepoint(input, byte_begin).value);
}

bool is_numeric_surface_start(const Utf8Document& document, const std::size_t begin) {
    if (begin >= document.points.size())
        return false;
    const auto value = document.points[begin].value;
    if (text::is_numeric_sign(value))
        return begin + 1 < document.points.size() &&
               text::is_digit(document.points[begin + 1].value);
    return text::is_digit(value) &&
           (begin == 0 || !text::is_digit(document.points[begin - 1].value));
}

namespace {

bool numeric_field_follows(const Utf8Document& document, std::size_t separator) {
    const auto& points = document.points;
    return separator + 1 < points.size() && text::is_numeric_separator(points[separator].value) &&
           text::is_digit(points[separator + 1].value);
}

// Return the start of one complete triple, not a prefix of a longer run.
std::optional<std::size_t>
next_grouped_triple(const Utf8Document& document, std::size_t end, std::size_t limit) {
    const auto& points = document.points;
    if (end >= limit || !text::is_group_space(points[end].value))
        return std::nullopt;
    while (end < limit && text::is_group_space(points[end].value))
        ++end;
    const auto start = end;
    while (end < limit && text::is_digit(points[end].value))
        ++end;
    if (end - start != 3)
        return std::nullopt;
    return start;
}

bool operand_connector(const std::uint32_t value) {
    // Multiplication/division are numeric infixes here, not a change to
    // the language detector's classification of the surrounding text.
    return (is_spaced_connector(value, CandidateSurfaceKind::Contextual) && value != '%') ||
           text::is_multiplicative_operator(value);
}

std::size_t scan_grouped_digits_end(const Utf8Document& document,
                                    std::size_t digits_end,
                                    const std::size_t limit,
                                    const SourceRangeIndex* barriers = nullptr) {
    while (const auto next = next_grouped_triple(document, digits_end, limit)) {
        if (barriers && barriers->overlaps({document.points[*next].offset, 3}))
            break;
        digits_end = *next + 3;
    }
    return digits_end;
}

// A separated sign or operator introduces another field. Postfix syntax
// (currency, hash, slash) can bind across a gap. Non-numeric tails are
// left to typed admission, including a connector followed by another one.
struct Operand {
    std::size_t end;
    bool grouped = false;
    bool fractional = false;
};

enum class OperandEntry {
    AttachedGroup, // The first operand must establish a structural group.
    Continuation,
    Rejected, // The expression is already opaque, including any operand sign.
};

std::optional<Operand> next_operand(const Utf8Document& document,
                                    const std::size_t boundary,
                                    const SourceRangeIndex* barriers,
                                    const OperandEntry entry) {
    const auto& points = document.points;
    if (boundary >= points.size())
        return std::nullopt;
    auto connector = boundary;
    if (entry != OperandEntry::AttachedGroup)
        while (connector < points.size() && text::is_group_space(points[connector].value))
            ++connector;
    if (connector >= points.size() || !operand_connector(points[connector].value))
        return std::nullopt;
    const auto link = points[connector].value;
    auto next = connector + 1;
    if (entry != OperandEntry::AttachedGroup)
        while (next < points.size() && text::is_group_space(points[next].value))
            ++next;
    // A separated operator introduces a new field even when its magnitude
    // starts with a sign. Do not retry that boundary as an untyped tail.
    if (connector != boundary &&
        (text::is_numeric_sign(link) || link == '=' || link == '*' ||
         (entry == OperandEntry::Rejected && text::is_range_connector(link))) &&
        is_numeric_surface_start(document, next))
        return Operand{boundary};
    if (next == points.size() ||
        (!text::is_digit(points[next].value) &&
         !(entry == OperandEntry::Rejected && is_numeric_surface_start(document, next))))
        return std::nullopt;

    const auto prefix = scan_numeric_prefix(document, next);
    const auto integer_end =
        scan_grouped_digits_end(document, prefix.digits_end, points.size(), barriers);
    auto end = integer_end;
    while (has_left_numeric_field(document, end + 1)) {
        const auto finish = scan_numeric_prefix(document, end + 1).digits_end;
        if (barriers) {
            const auto part = document.span_from_codepoints(end, finish);
            if (barriers->overlaps({part.byte_begin, part.byte_end - part.byte_begin}))
                break;
        }
        end = finish;
    }
    return Operand{end, integer_end > prefix.digits_end, end > integer_end};
}

} // namespace

NumericSurfaceRange scan_operand_suffix(const Utf8Document& document, std::size_t end) {
    while (end < document.points.size() && text::is_group_space(document.points[end].value))
        ++end;
    return scan_lexical_suffix(document, end);
}

namespace {

std::size_t
operand_end(const Utf8Document& document, const Operand& operand, SurfaceClassifier classify) {
    if (!operand.grouped || !operand.fractional || !classify)
        return operand.end;
    const auto suffix = scan_operand_suffix(document, operand.end);
    if (suffix.end == suffix.continuation_begin)
        return operand.end;
    const auto span = document.span_from_codepoints(suffix.continuation_begin, suffix.end);
    const auto word = document.bytes.substr(span.byte_begin, span.byte_end - span.byte_begin);
    bool known = false;
    bool valid = false;
    classify(word, document, suffix.continuation_begin, known, valid);
    return known ? suffix.end : operand.end;
}

// Paths from successive wide fields can converge. Keep the final grouped
// operand's position as well as the end: a later start must not inherit a
// group that lies entirely to its left.
struct ChainExtent {
    std::size_t end;
    std::size_t last_group = 0;
};

// Structural admission starts on an attached group. A decimal prepass
// already owns its first field; it also observes source barriers and can
// complete a language-owned suffix before technical shielding.
struct DecimalChains {
    DecimalChains(const SourceRangeIndex& excluded, SurfaceClassifier classifier)
        : barriers(excluded), classify(classifier) {}

    const SourceRangeIndex& barriers;
    SurfaceClassifier classify;
    std::optional<AdmissionCursor> cursor;
    std::unordered_map<std::size_t, ChainExtent> ends;
    std::vector<std::size_t> path;
};

ChainExtent scan_operand_chain(const Utf8Document& document,
                               const std::size_t start,
                               OperandEntry entry,
                               DecimalChains* decimals = nullptr) {
    const auto* barriers = decimals ? &decimals->barriers : nullptr;
    ChainExtent chain{start};
    if (start == 0 ||
        (entry != OperandEntry::Rejected && !text::is_digit(document.points[start - 1].value)))
        return chain;
    auto& end = chain.end;
    const auto blocked = [&](std::size_t next) {
        if (!barriers)
            return false;
        const auto span = document.span_from_codepoints(end, next);
        return barriers->overlaps({span.byte_begin, span.byte_end - span.byte_begin});
    };
    if (decimals)
        decimals->path.clear();
    while (end < document.points.size()) {
        if (decimals) {
            const auto prior = decimals->ends.find(end);
            if (prior != decimals->ends.end()) {
                chain.last_group = std::max(chain.last_group, prior->second.last_group);
                end = prior->second.end;
                break;
            }
            decimals->path.push_back(end);
        }
        const auto operand =
            entry == OperandEntry::Rejected || text::is_digit(document.points[end - 1].value)
                ? next_operand(document, end, barriers, entry)
                : std::nullopt;
        if (operand) {
            if (operand->end <= end ||
                (entry == OperandEntry::AttachedGroup && !operand->grouped) ||
                blocked(operand->end))
                break;
            if (entry == OperandEntry::AttachedGroup)
                entry = OperandEntry::Continuation;
            if (operand->grouped)
                chain.last_group = operand->end;
            const auto finish =
                decimals ? operand_end(document, *operand, decimals->classify) : operand->end;
            end = finish > operand->end && blocked(finish) ? operand->end : finish;
            continue;
        }
        if (!decimals)
            break;
        if (!decimals->cursor)
            decimals->cursor.emplace(document);
        const auto admitted =
            scan_admission(document, end, CandidateSurfaceKind::Contextual, &*decimals->cursor).end;
        if (admitted <= end || blocked(admitted))
            break;
        end = admitted;
    }
    if (decimals)
        for (const auto point : decimals->path)
            decimals->ends.emplace(
                point, ChainExtent{end, chain.last_group > point ? chain.last_group : 0});
    return chain;
}

std::size_t decimal_continuation(const Utf8Document& document,
                                 std::size_t end,
                                 const SourceRangeIndex* fields,
                                 const SourceRangeIndex& barriers) {
    const auto& points = document.points;
    const auto fraction_end = end;
    // Only the first triple can start a field of its own. A unit on the
    // last triple of an ambiguous group cannot authorize a partial reading,
    // and a completed right-hand fraction is not itself a grouping head.
    while (const auto next = next_grouped_triple(document, end, points.size())) {
        const auto after = *next + 3;
        const SourceRange triple{points[*next].offset, 3};
        if (barriers.overlaps(triple) ||
            (end == fraction_end &&
             ((fields && fields->overlaps(triple)) || numeric_field_follows(document, after) ||
              percent_end(document.bytes, triple.offset + triple.length))))
            break;
        end = after;
    }
    if (end == fraction_end)
        return end;
    while (end < points.size() &&
           (text::is_letter(points[end].value) || text::is_combining_mark(points[end].value)))
        ++end;
    if (end < points.size() && points[end].value == '.')
        ++end;
    return end;
}

} // namespace

std::size_t attached_group_end(const Utf8Document& document, const std::size_t boundary) {
    return scan_operand_chain(document, boundary, OperandEntry::AttachedGroup).end;
}

std::size_t rejected_operand_end(const Utf8Document& document, const std::size_t boundary) {
    return scan_operand_chain(document, boundary, OperandEntry::Rejected).end;
}

std::size_t attached_multiplicative_end(const Utf8Document& document, const std::size_t boundary) {
    if (boundary >= document.points.size() ||
        !text::is_multiplicative_operator(document.points[boundary].value))
        return boundary;
    return rejected_operand_end(document, boundary);
}

DecimalGroupIndex::DecimalGroupIndex(const Utf8Document& input,
                                     const SourceRangeIndex& admitted,
                                     const SourceRangeIndex& barriers,
                                     SurfaceClassifier classify) {
    // A separator without an attached digit is punctuation, not a fractional field.
    std::size_t digits = 0;
    DecimalChains chains(barriers, classify);
    for (auto point = std::size_t{0}; point < input.points.size(); ++point) {
        const auto value = input.points[point].value;
        if (text::is_digit(value)) {
            ++digits;
            continue;
        }
        if (digits && text::is_field_separator(value)) {
            auto end = point + 1;
            while (end < input.points.size() && text::is_digit(input.points[end].value))
                ++end;
            const auto width = end - point - 1;
            if (width && (digits > 3 || width > 3)) {
                const auto& points = input.points;
                // A suffix on the final triple cannot validate an overwide fraction.
                const bool attached =
                    numeric_field_follows(input, end) && text::is_numeric_sign(points[end].value);
                const auto chain =
                    attached ? scan_operand_chain(input, end, OperandEntry::Continuation, &chains)
                             : ChainExtent{decimal_continuation(
                                   input, end, width <= 3 ? &admitted : nullptr, barriers)};
                const auto tail = chain.end;
                SourceRange compound{};
                if (tail > end) {
                    // A refusal also owns an attached sign and currency prefix.
                    const auto start = scan_currency_prefix_begin(
                        input, numeric_sign_begin(input, point - digits));
                    const auto span = input.span_from_codepoints(start, tail);
                    compound = {span.byte_begin, span.byte_end - span.byte_begin};
                    if (chain.last_group && !barriers.overlaps(compound))
                        connected.push_back(compound);
                    while (end < points.size() && text::is_group_space(points[end].value))
                        ++end;
                }
                fields.push_back({points[point + 1].offset,
                                  input.span_from_codepoints(0, end).byte_end,
                                  compound});
            }
        }
        digits = 0;
    }
}

const DecimalGroupIndex::Field* DecimalGroupIndex::find(const std::size_t byte_offset) const {
    const auto field = std::lower_bound(
        fields.begin(), fields.end(), byte_offset, [](const Field& range, std::size_t offset) {
            return range.end < offset;
        });
    return field != fields.end() && field->begin <= byte_offset ? &*field : nullptr;
}

bool DecimalGroupIndex::contains(const std::size_t byte_offset) const {
    return find(byte_offset) != nullptr;
}

std::optional<SourceRange> DecimalGroupIndex::compound(const NumericLiteral& decimal) const {
    if (!decimal.decimal())
        return std::nullopt;
    const auto* field = find(decimal.end);
    if (!field || !field->compound.length)
        return std::nullopt;
    return field->compound;
}

std::size_t DecimalGroupIndex::continuation_end(const std::size_t decimal_end) const {
    const auto* field = find(decimal_end);
    return field && field->compound.length ? field->compound.offset + field->compound.length
                                           : decimal_end;
}

NumericLeftBoundary numeric_left_boundary(const Utf8Document& document, std::size_t begin) {
    if (begin == 0)
        return NumericLeftBoundary::Independent;
    const auto previous = document.points[begin - 1].value;
    if (text::is_letter(previous) || previous == '_' || text::is_field_separator(previous))
        return NumericLeftBoundary::Embedded;
    if (text::is_lexical_numeric_boundary(previous) ||
        is_continuation_connector(previous, CandidateSurfaceKind::Contextual))
        return NumericLeftBoundary::Connected;
    return NumericLeftBoundary::Independent;
}

bool has_opaque_left_numeric_connector(const Utf8Document& document, const std::size_t begin) {
    if (numeric_left_boundary(document, begin) != NumericLeftBoundary::Connected)
        return false;
    const auto previous = document.points[begin - 1].value;
    return !text::is_numeric_separator(previous) && !text::is_currency_symbol(previous) &&
           !text::is_lexical_numeric_boundary(previous);
}

bool has_left_numeric_field(const Utf8Document& document, const std::size_t begin) {
    return begin < document.points.size() &&
           has_left_numeric_field(document.bytes, document.points[begin].offset);
}

std::size_t attached_field_begin(const Utf8Document& document,
                                 std::size_t begin,
                                 const SourceRangeIndex* owners) {
    const auto& points = document.points;
    const auto start_of_digits = [&](std::size_t end) {
        while (end && text::is_digit(points[end - 1].value))
            --end;
        return end;
    };
    while (begin) {
        if (has_left_numeric_field(document, begin)) {
            begin = start_of_digits(begin - 1);
            continue;
        }
        if (operand_connector(points[begin - 1].value)) {
            auto left = begin - 1;
            if (owners && left && text::is_currency_symbol(points[left].value) &&
                owners->overlaps({points[left - 1].offset, 1}))
                break;
            // A percent belongs to the left operand, not to the start
            // of a new field after the immediately attached infix.
            if (left && points[left - 1].value == '%')
                --left;
            if (left && text::is_digit(points[left - 1].value)) {
                begin = start_of_digits(left);
                continue;
            }
        }
        // Inverse of the forward exact-triple step. A preceding
        // fractional or clock field cannot head the group.
        if (!text::is_group_space(points[begin - 1].value))
            break;
        auto left = begin;
        while (left && text::is_group_space(points[left - 1].value))
            --left;
        if (next_grouped_triple(document, left, points.size()) != begin)
            break;
        const auto first = start_of_digits(left);
        if (first == left || left - first > 3 || has_left_numeric_field(document, first))
            break;
        begin = first;
    }
    return numeric_sign_begin(document, begin);
}

std::size_t numeric_sign_begin(const Utf8Document& document, const std::size_t digits_begin) {
    return digits_begin && digits_begin < document.points.size() &&
                   text::is_digit(document.points[digits_begin].value) &&
                   text::is_numeric_sign(document.points[digits_begin - 1].value)
               ? digits_begin - 1
               : digits_begin;
}

AdmissionResult scan_admission(const Utf8Document& document, SourceSpan match) {
    const auto& points = document.points;
    const auto end = match.codepoint_end;
    auto first = match.codepoint_begin;
    while (first < end && !text::is_digit(points[first].value))
        ++first;
    AdmissionResult result{CandidateSurfaceKind::Numeric, first, end, end};
    if (first == end)
        return result;

    // Only a lexical edge or a separator between digits proves a fragment.
    // Bare punctuation can still border a complete token in shielded text.
    if (numeric_left_boundary(document, first) != NumericLeftBoundary::Independent) {
        const auto previous = points[first - 1].value;
        result.fragment = text::is_lexical_numeric_boundary(previous) ||
                          (first > 1 && text::is_digit(points[first - 2].value) &&
                           numeric_field_follows(document, first - 1)) ||
                          (previous == '-' && first > 1 &&
                           text::is_lexical_numeric_boundary(points[first - 2].value));
    }
    // A consumed unit or delimiter terminates the digit run itself.
    if (end < points.size() && ((text::is_digit(points[end - 1].value) &&
                                 text::is_lexical_numeric_boundary(points[end].value)) ||
                                numeric_field_follows(document, end)))
        result.fragment = true;
    return result;
}

std::size_t scan_protected_connector_end(const Utf8Document& document, std::size_t point) {
    while (point < document.points.size() && document.points[point].value < 0x80 &&
           is_spaced_connector(document.points[point].value, CandidateSurfaceKind::Contextual))
        ++point;
    return document.span_from_codepoints(0, point).byte_end;
}

namespace {

CandidateSurface scan_candidate_surface_impl(const Utf8Document& document,
                                             std::size_t begin,
                                             CandidateSurfaceKind kind,
                                             NumericScanCursor* cursor) {
    CandidateSurface candidate;
    candidate.kind = kind;
    candidate.begin = begin;
    candidate.numeric = scan_numeric_surface_impl(document, begin, kind, cursor);
    candidate.core_end = candidate.numeric.end;
    candidate.end = candidate.numeric.continuation_end;
    if (!candidate.valid())
        return candidate;

    const auto combining_probe =
        std::max(candidate.end,
                 scan_candidate_continuation_impl(document, candidate.numeric.end, kind, cursor));
    if (cursor) {
        candidate.has_combining = cursor->has_combining(candidate.numeric.end, combining_probe);
    } else {
        candidate.has_combining = std::any_of(
            document.points.begin() + static_cast<std::ptrdiff_t>(candidate.numeric.end),
            document.points.begin() + static_cast<std::ptrdiff_t>(combining_probe),
            [](const Utf8CodePoint& point) { return text::is_combining_mark(point.value); });
    }
    // Scientific and encoded numeric surfaces may continue through a
    // connector and another numeric token.  Compute that continuation once
    // here so technical and malformed admission share the same boundary.
    if (candidate.numeric.exponent != ExponentState::None &&
        kind != CandidateSurfaceKind::SignedColon)
        candidate.end = scan_numeric_continuation_points(document, candidate.end, false, cursor);
    return candidate;
}

} // namespace

CandidateSurface scan_candidate_surface(const Utf8Document& document,
                                        std::size_t begin,
                                        CandidateSurfaceKind kind,
                                        NumericScanCursor* cursor) {
    if (cursor)
        cursor->check(document, kind);
    return scan_candidate_surface_impl(document, begin, kind, cursor);
}

std::size_t scan_candidate_continuation(const Utf8Document& document,
                                        std::size_t begin,
                                        CandidateSurfaceKind kind,
                                        NumericScanCursor* cursor) {
    if (cursor)
        cursor->check(document, kind);
    return scan_candidate_continuation_impl(document, begin, kind, cursor);
}

namespace {

std::size_t scan_candidate_continuation_impl(const Utf8Document& document,
                                             std::size_t begin,
                                             CandidateSurfaceKind kind,
                                             NumericScanCursor* memo) {
    const auto& points = document.points;
    auto end = begin;
    const auto lexical = [&](std::size_t point) {
        return text::is_lexical_numeric_boundary(points[point].value);
    };
    std::vector<std::size_t> pending;
    while (end < points.size()) {
        // Technical punctuation at the initial position can have no lexical
        // stem. Do not reuse the endpoint cached after consuming a stem there.
        const bool cacheable =
            kind != CandidateSurfaceKind::Technical || lexical(end) || end > begin ||
            (begin > 0 &&
             (text::is_letter(points[begin - 1].value) || points[begin - 1].value == '_'));
        if (memo && cacheable) {
            const auto cached = memo->continuations[end];
            if (cached != NumericScanCursor::uncomputed) {
                end = cached;
                break;
            }
            pending.push_back(end);
        }
        while (end < points.size() && lexical(end)) {
            if (memo)
                pending.push_back(end);
            ++end;
        }
        if (end >= points.size())
            break;
        const auto value = points[end].value;
        const bool connector = is_continuation_connector(value, kind);
        if (!connector || is_phrase_dash(document, end, kind))
            break;
        const bool punctuation_connector = text::is_field_separator(value);
        const bool technical_word_stem =
            kind == CandidateSurfaceKind::Technical &&
            (end > begin || (begin > 0 && (text::is_letter(points[begin - 1].value) ||
                                           points[begin - 1].value == '_')));
        if (punctuation_connector &&
            (end + 1 >= points.size() || text::is_horizontal_space(points[end + 1].value)) &&
            !(kind == CandidateSurfaceKind::Technical && technical_word_stem))
            break;
        const bool has_lexical_stem = end > begin || (begin > 0 && lexical(begin - 1));
        if (end + 1 >= points.size()) {
            if (kind == CandidateSurfaceKind::Technical && has_lexical_stem)
                ++end;
            break;
        }
        const auto connector_point = end;
        if (kind == CandidateSurfaceKind::SignedColon && text::is_currency_symbol(value)) {
            // A joined currency infix owns a whole operand. The generic
            // connector fallback below only knows about one more run.
            const auto amount_end = rejected_operand_end(document, connector_point);
            if (amount_end > connector_point) {
                end = amount_end;
                continue;
            }
        }
        ++end;
        // A typed candidate may continue through a connector followed by
        // horizontal space (for example `2024% 4` or `kg# foo`).  Keep the
        // whitespace inside the admitted source span; it is part of the
        // unsupported surface and must not be normalized independently.
        if (points[connector_point].value == '%')
            while (end < points.size() && text::is_horizontal_space(points[end].value))
                ++end;
        const auto continuation_begin = end;
        while (end < points.size() && lexical(end))
            ++end;
        // Once a compound connector has been admitted, a numeric token after
        // horizontal space remains part of the same unsupported surface.  Do
        // this in the shared scanner so typed language paths do not split
        // forms such as `$1,234%123 456` into a protected head and a rewritten
        // tail.  A plain space without a connector is intentionally handled
        // by scan_spaced_numeric_continuation and remains an independent
        // token (`$1 2`).
        const bool compound_connector =
            kind != CandidateSurfaceKind::Date && (value == '/' || value == '#' || value == '$' ||
                                                   value == '%' || value == '=' || value == '*');
        if (compound_connector && end < points.size() &&
            text::is_horizontal_space(points[end].value)) {
            auto spaced_numeric = end;
            while (spaced_numeric < points.size() &&
                   text::is_horizontal_space(points[spaced_numeric].value))
                ++spaced_numeric;
            if (spaced_numeric < points.size() && text::is_digit(points[spaced_numeric].value)) {
                const auto tail = scan_numeric_surface_impl(document, spaced_numeric, kind);
                if (tail.valid())
                    end = tail.continuation_end;
            }
        }
        if (end == continuation_begin && kind == CandidateSurfaceKind::Technical &&
            has_lexical_stem) {
            // Technical tails may use a connector followed by horizontal
            // space and another numeric token (for example `RTX- 4090`).
            // Treat that as one unsupported surface, but only when the
            // numeric continuation is actually present.
            auto numeric_begin = end;
            while (numeric_begin < points.size() &&
                   text::is_horizontal_space(points[numeric_begin].value))
                ++numeric_begin;
            if (numeric_begin < points.size() && text::is_digit(points[numeric_begin].value)) {
                end = numeric_begin;
                while (end < points.size() && lexical(end))
                    ++end;
            } else if (numeric_begin > continuation_begin) {
                // Horizontal space ends a lexical continuation.  Keep the
                // connector attached to the malformed technical token while
                // leaving the following word as an independent token.
                end = continuation_begin;
                break;
            }
        }
        if (end == continuation_begin) {
            if (kind != CandidateSurfaceKind::Numeric && end < points.size() &&
                is_continuation_connector(points[end].value, kind) &&
                !separate_currency_field(document, end, kind))
                continue;
            end = connector_point;
            break;
        }
    }
    if (memo)
        for (const auto point : pending)
            memo->continuations[point] = end;
    return end;
}

} // namespace

NumericSurfaceRange scan_lexical_suffix(const Utf8Document& document,
                                        const std::size_t begin,
                                        NumericScanCursor* cursor) {
    if (cursor)
        cursor->check(document);
    NumericSurfaceRange result{begin, begin, begin};
    // Whitespace and lexical runs are disjoint, so a non-empty run's first
    // codepoint identifies its grammar even when queries are interleaved.
    auto* const ends = cursor ? &cursor->lexical_ends : nullptr;
    result.continuation_begin = scan_run(document, begin, ends, text::is_horizontal_space);
    result.end = scan_run(document, result.continuation_begin, ends, [](std::uint32_t value) {
        return text::is_letter(value) || text::is_combining_mark(value);
    });
    return result;
}

std::size_t scan_currency_prefix_begin(const Utf8Document& document,
                                       const std::size_t numeric_begin,
                                       const CurrencyPrefixSpace spacing) {
    const auto& points = document.points;
    if (numeric_begin > points.size())
        return numeric_begin;

    const auto space =
        spacing == CurrencyPrefixSpace::Group ? text::is_group_space : text::is_horizontal_space;
    auto probe = numeric_begin;
    while (probe > 0 && space(points[probe - 1].value))
        --probe;
    if (probe > 0 && text::is_numeric_sign(points[probe - 1].value)) {
        --probe;
        while (probe > 0 && space(points[probe - 1].value))
            --probe;
    }
    if (probe == 0 || !text::is_currency_symbol(points[probe - 1].value))
        return numeric_begin;

    auto prefix = probe - 1;
    auto sign = prefix;
    while (sign > 0 && space(points[sign - 1].value))
        --sign;
    // Across a field gap a sign attached to an exponent is not a
    // unary sign of the currency. A joined compound stays indivisible.
    if (sign > 0 && text::is_numeric_sign(points[sign - 1].value) &&
        !(sign < prefix && sign >= 2 && exponent_marker_at(document, sign - 2)))
        prefix = sign - 1;
    return prefix;
}

std::optional<std::size_t> scan_signed_colon_prefix(const Utf8Document& document,
                                                    const std::size_t numeric_begin,
                                                    SignedColonOwnerCursor* cursor) {
    if (numeric_begin >= document.points.size())
        return std::nullopt;
    const auto prefix = scan_currency_prefix_begin(document, numeric_begin);
    if (prefix == 0 || document.points[prefix - 1].value != ':')
        return std::nullopt;
    if (scan_numeric_prefix(document, numeric_begin).sign == NumericSign::None &&
        scan_numeric_prefix(document, prefix).sign == NumericSign::None)
        return std::nullopt;
    // A complete numeric-led surface keeps its colon. Lexical owners such as
    // id2 remain lexical even though their final codepoint happens to be a digit.
    SignedColonOwnerCursor local;
    auto& owner = cursor ? *cursor : local;
    if (owner.point > prefix - 1)
        owner = {};
    while (owner.point < prefix - 1) {
        const auto value = document.points[owner.point++].value;
        if (!text::is_lexical_numeric_boundary(value) && !text::is_numeric_separator(value))
            owner.owner_begin = owner.point;
    }
    if (!owner.classified_owner || *owner.classified_owner != owner.owner_begin) {
        owner.classified_owner = owner.owner_begin;
        owner.numeric_owner = scan_numeric_prefix(document, owner.owner_begin).valid();
    }
    if (owner.numeric_owner)
        return std::nullopt;
    return prefix;
}

namespace {

std::size_t scan_currency_numeric_end(const Utf8Document& document,
                                      std::size_t numeric_begin,
                                      const std::size_t limit,
                                      const bool retain_combining = false) {
    const auto& points = document.points;
    if (numeric_begin < limit && text::is_numeric_sign(points[numeric_begin].value))
        ++numeric_begin;
    const auto digits_begin = numeric_begin;
    while (numeric_begin < limit && text::is_digit(points[numeric_begin].value))
        ++numeric_begin;
    if (numeric_begin == digits_begin)
        return digits_begin;
    for (;;) {
        // A combining mark can invalidate the reading without ending a
        // rejected decimal, e.g. `250́,50 руб.`.
        while (retain_combining && numeric_begin < limit &&
               text::is_combining_mark(points[numeric_begin].value))
            ++numeric_begin;
        if (numeric_begin + 1 >= limit ||
            (points[numeric_begin].value != ',' && points[numeric_begin].value != '.') ||
            !text::is_digit(points[numeric_begin + 1].value))
            break;
        ++numeric_begin;
        while (numeric_begin < limit && text::is_digit(points[numeric_begin].value))
            ++numeric_begin;
    }
    return numeric_begin;
}

std::optional<std::size_t> grouped_number_start(const Utf8Document& document,
                                                const std::size_t begin,
                                                const std::size_t segment_begin,
                                                const NumericSign sign) {
    if (begin == segment_begin ||
        numeric_left_boundary(document, begin) == NumericLeftBoundary::Independent)
        return begin;
    const auto& points = document.points;
    const auto previous = points[begin - 1].value;
    // Only a connecting prefix that establishes this group's own left
    // boundary belongs to its extent. Never reclaim a neighbouring
    // field's postfix when the digits already start independently.
    if (text::is_currency_symbol(previous)) {
        if (begin == segment_begin + 1 ||
            numeric_left_boundary(document, begin - 1) == NumericLeftBoundary::Independent)
            return begin - 1;
        return std::nullopt;
    }
    // A signed grouped operand immediately after a numeric slash belongs to
    // the same unsupported surface (`2 000/−4 001 руб.`). Admit its full
    // extent before mixed-language formatting can see only the final group.
    if (previous == '/') {
        auto left = begin - 1;
        while (left > segment_begin && text::is_horizontal_space(points[left - 1].value))
            --left;
        if (left == segment_begin || text::is_digit(points[left - 1].value))
            return begin;
        return std::nullopt;
    }
    // At a lexical separator a sign belongs to the group. After a digit
    // the same punctuation can belong to a decimal, version or clock.
    if (!text::is_field_separator(previous))
        return std::nullopt;
    if (begin - segment_begin == 1)
        return begin;
    const auto left = points[begin - 2].value;
    if (text::is_numeric_separator(left))
        return std::nullopt;
    // A second sign after comma or colon is not part of an unsigned
    // fractional or clock field. Retain the signed group as an extent
    // even when a number or a currency symbol precedes the separator.
    if (sign != NumericSign::None && (previous == ',' || previous == ':')) {
        auto left_begin = begin - 1;
        // A decimal/clock field immediately before this separator is still
        // part of a numeric compound, not the number in a label like №2.
        // Each inspected digit run precedes at most one such separator.
        while (left_begin > segment_begin && text::is_digit(points[left_begin - 1].value))
            --left_begin;
        if (left_begin > segment_begin + 1 &&
            text::is_supported_numeric_separator(points[left_begin - 1].value) &&
            text::is_digit(points[left_begin - 2].value))
            return std::nullopt;
        return begin;
    }
    if (text::is_digit(left) || text::is_currency_symbol(left))
        return std::nullopt;
    return begin;
}

std::size_t scan_grouped_component(const Utf8Document& document,
                                   const std::size_t digits_end,
                                   const std::size_t limit,
                                   const bool retain_combining = false) {
    if (digits_end > limit)
        return digits_end;
    const auto grouped = scan_grouped_digits_end(document, digits_end, limit);
    // Include a malformed decimal tail on the last triple, which can
    // contain the only anchor that caused the entire group to be rejected.
    return grouped == digits_end
               ? grouped
               : scan_currency_numeric_end(document, grouped - 3, limit, retain_combining);
}

std::size_t scan_grouped_range_tail(const Utf8Document& document,
                                    const std::size_t group_end,
                                    const std::size_t limit) {
    const auto& points = document.points;
    auto connector = group_end;
    while (connector < limit && text::is_group_space(points[connector].value))
        ++connector;
    if (connector == limit)
        return group_end;
    const auto value = points[connector].value;
    if (value != '-' && !text::is_range_connector(value))
        return group_end;
    auto next = connector + 1;
    while (next < limit && text::is_group_space(points[next].value))
        ++next;
    // A minus attached only to the number on its right can be that
    // number's own sign, rather than a range connector.
    if (connector != group_end && next == connector + 1 && (value == '-' || value == 0x2212))
        return group_end;
    if (next == limit)
        return group_end;
    const auto numeric = scan_numeric_prefix(document, next);
    if (!numeric.valid() || numeric.digits_end - numeric.digits_begin > 3)
        return group_end;
    const auto finish = scan_grouped_component(document, numeric.digits_end, limit);
    return finish > numeric.digits_end ? finish : group_end;
}

void append_grouped_ranges(const Utf8Document& document,
                           const std::size_t begin,
                           const std::size_t limit,
                           std::vector<SourceRange>& groups,
                           SourceRangeIndex* malformed,
                           const SourceRangeIndex& fields) {
    for (auto point = begin; point < limit;) {
        if (!is_numeric_surface_start(document, point)) {
            ++point;
            continue;
        }
        const auto start = point;
        const auto numeric = scan_numeric_prefix(document, point);
        point = numeric.digits_end;
        const auto group_begin = grouped_number_start(document, start, begin, numeric.sign);
        if (!group_begin)
            continue;
        // A barrier ending at the integer of a decimal makes its comma
        // look like a segment prefix. Do not group its fraction with a
        // neighboring field that already owns its own decimal.
        if (start - begin <= 1 && fraction_before_typed_decimal(document, numeric, &fields))
            continue;
        const auto grouped = scan_grouped_component(document, point, limit);
        if (grouped == point)
            continue;
        point = grouped;
        const bool overwide = numeric.digits_end - numeric.digits_begin > 3;
        // Record complete grouped operands as one surface when connected
        // by a dash. No language interpretation is implied for the range.
        if (!overwide) {
            for (auto end = scan_grouped_range_tail(document, point, limit); end > point;
                 end = scan_grouped_range_tail(document, point, limit))
                point = end;
        }
        const auto span = document.span_from_codepoints(*group_begin, point);
        groups.push_back({span.byte_begin, span.byte_end - span.byte_begin});
        if (overwide && malformed)
            malformed->insert(groups.back());
    }
}

} // namespace

std::size_t scan_currency_numeric_end(const Utf8Document& document, std::size_t numeric_begin) {
    return scan_currency_numeric_end(document, numeric_begin, document.points.size());
}

std::size_t scan_grouped_digits_end(const Utf8Document& document, const NumericSurface& numeric) {
    return has_left_numeric_field(document, numeric.digits_begin)
               ? numeric.digits_end
               : scan_grouped_digits_end(document, numeric.digits_end, document.points.size());
}

std::vector<SourceRange> scan_grouped_numeric_ranges(const Utf8Document& document,
                                                     const SourceRangeIndex& barriers,
                                                     SourceRangeIndex* malformed,
                                                     const SourceRangeIndex& fields) {
    std::vector<SourceRange> groups;
    const auto& points = document.points;
    std::size_t point = 0;
    for (const auto& barrier : barriers) {
        const auto begin = point;
        while (point < points.size() && points[point].offset < barrier.offset)
            ++point;
        append_grouped_ranges(document, begin, point, groups, malformed, fields);
        while (point < points.size() && points[point].offset < barrier.offset + barrier.length)
            ++point;
    }
    append_grouped_ranges(document, point, points.size(), groups, malformed, fields);
    return groups;
}

std::optional<NumericSurfaceRange> scan_signed_colon_grouped_remainder(
    const Utf8Document& document, const CandidateSurface& candidate, const std::size_t owned_end) {
    const auto& points = document.points;
    if (owned_end == 0 || owned_end >= points.size() ||
        !text::is_group_space(points[owned_end].value) ||
        !text::is_digit(points[owned_end - 1].value))
        return std::nullopt;
    const auto& numeric = candidate.numeric;
    const bool overwide_head =
        owned_end == numeric.digits_end && numeric.digits_end - numeric.digits_begin > 3;
    if (!overwide_head) {
        auto head = owned_end;
        // The lookbehind is local to the already admitted operand. Do not
        // reinterpret a decimal, a clock field or a slash-tail as a head.
        while (head > candidate.begin && text::is_digit(points[head - 1].value))
            --head;
        while (head > candidate.begin && text::is_group_space(points[head - 1].value))
            --head;
        if (head == candidate.begin ||
            (points[head - 1].value != '-' && !text::is_range_connector(points[head - 1].value)))
            return std::nullopt;
    }
    const auto grouped = scan_grouped_component(document, owned_end, points.size(), true);
    if (grouped == owned_end)
        return std::nullopt;
    auto begin = owned_end;
    while (text::is_group_space(points[begin].value))
        ++begin;
    const auto lexical = scan_lexical_suffix(document, grouped);
    auto core_end = grouped;
    if (lexical.end > lexical.continuation_begin)
        core_end = lexical.end;
    else if (lexical.continuation_begin < points.size() &&
             text::is_currency_symbol(points[lexical.continuation_begin].value) &&
             (lexical.continuation_begin + 1 == points.size() ||
              !text::is_digit(points[lexical.continuation_begin + 1].value)))
        core_end = lexical.continuation_begin + 1;
    // A signed amount after a lexical/currency suffix and a list
    // separator is a fresh operand. Keep the suffix (including an
    // abbreviation dot) rather than admitting only the next head.
    auto separator = core_end;
    if (core_end > grouped && separator < points.size() && points[separator].value == '.')
        ++separator;
    if (core_end > grouped && separator + 1 < points.size() &&
        (points[separator].value == ',' || points[separator].value == ':')) {
        const auto next = scan_numeric_prefix(document, separator + 1);
        if (next.valid() && next.sign != NumericSign::None)
            return NumericSurfaceRange{begin, grouped, separator};
    }
    const auto kind = CandidateSurfaceKind::SignedColon;
    auto end = scan_admission(document, core_end, kind).end;
    // A dot before a real continuation is part of the rejected suffix;
    // a sentence-final dot or one before an ordinary word is not.
    if (separator > core_end) {
        const auto continued = scan_admission(document, separator, kind).end;
        if (continued > separator)
            end = std::max(end, continued);
    }
    return NumericSurfaceRange{begin, grouped, end};
}

namespace {

std::size_t scan_spaced_numeric_continuation_impl(const Utf8Document& document,
                                                  std::size_t begin,
                                                  CandidateSurfaceKind kind,
                                                  AdmissionCursor* memo) {
    const auto& points = document.points;
    auto connector = begin;
    const auto connector_start = connector;
    while (connector < points.size() && text::is_horizontal_space(points[connector].value))
        ++connector;
    if (connector >= points.size())
        return begin;

    const auto value = points[connector].value;
    if (!is_spaced_connector(value, kind))
        return begin;
    if (is_phrase_dash(document, connector, kind))
        return begin;
    if (kind == CandidateSurfaceKind::Currency && value == '$' &&
        has_dollar_prefix(document, begin))
        return begin;

    auto numeric_begin = connector + 1;
    const auto numeric_start = numeric_begin;
    if (separate_currency_field(document, connector, kind))
        return begin;
    while (numeric_begin < points.size() && text::is_horizontal_space(points[numeric_begin].value))
        ++numeric_begin;
    if (kind == CandidateSurfaceKind::Date && numeric_begin != numeric_start && value != '%')
        return begin;
    if (connector == connector_start && numeric_begin == numeric_start)
        return begin;
    if (numeric_begin >= points.size())
        return begin;
    // A combining mark immediately after a connector is part of the same
    // unsupported compound. If a numeric token follows it, consume that token
    // atomically; otherwise retain the connector and mark as the boundary.
    auto combining_end = numeric_begin;
    while (combining_end < points.size() && text::is_combining_mark(points[combining_end].value))
        ++combining_end;
    if (combining_end > numeric_begin) {
        if (combining_end < points.size() && text::is_digit(points[combining_end].value)) {
            const auto tail = scan_numeric_surface_impl(document, combining_end, kind);
            return tail.valid() ? tail.continuation_end : combining_end;
        }
        return combining_end;
    }
    const auto numeric = scan_numeric_surface_impl(document, numeric_begin, kind);
    if (numeric.valid())
        return numeric.continuation_end;
    if (kind != CandidateSurfaceKind::Numeric) {
        const auto lexical = scan_candidate_continuation_impl(document, connector, kind, memo);
        if (lexical > connector)
            return lexical;
    }
    return begin;
}

} // namespace

std::size_t scan_spaced_numeric_continuation(const Utf8Document& document,
                                             std::size_t begin,
                                             CandidateSurfaceKind kind) {
    return scan_spaced_numeric_continuation_impl(document, begin, kind, nullptr);
}

namespace {

AdmissionResult scan_typed_admission(const Utf8Document& document,
                                     const std::size_t begin,
                                     const CandidateSurfaceKind kind,
                                     AdmissionCursor* memo) {
    auto end = begin;
    AdmissionResult result{kind, begin, begin, begin, AdmissionOutcome::None};
    const bool dollar_prefixed_currency =
        kind == CandidateSurfaceKind::Currency && has_dollar_prefix(document, begin);
    // A dollar prefix affects the stop rule at *later* spaced dollar signs.
    // Such calls can reuse attached scans but not an unprefixed admission tail.
    auto* const trail = dollar_prefixed_currency ? nullptr : memo;
    for (;;) {
        if (trail && trail->reuse_tail(result, AdmissionCursor::Grammar::LanguageCore))
            return result;
        if (kind != CandidateSurfaceKind::Date && end < document.points.size() &&
            text::is_horizontal_space(document.points[end].value)) {
            auto connector = end;
            while (connector < document.points.size() &&
                   text::is_horizontal_space(document.points[connector].value))
                ++connector;
            if (connector >= document.points.size() ||
                !is_spaced_connector(document.points[connector].value, kind))
                break;
            if (dollar_prefixed_currency && document.points[connector].value == '$')
                break;
            // A spaced sign/range connector introduces a new signed token
            // (`1 kg -2 kg`), unlike a compound postfix such as `kg #3`.
            // Keep the two supported measurements independent.
            if (document.points[connector].value == '+' ||
                document.points[connector].value == '-' ||
                text::is_range_connector(document.points[connector].value))
                break;
        }
        const auto start = end;
        const auto attached = scan_candidate_continuation_impl(document, end, kind, memo);
        const auto spaced = scan_spaced_numeric_continuation_impl(document, end, kind, memo);
        const auto next = std::max(attached, spaced);
        const auto step = classify_admission_step(document, end, attached, spaced, 0);
        if (!record_admission_step(result, end, next, step))
            break;
        if (trail)
            trail->path.emplace_back(start, step);
    }
    if (trail)
        trail->finish_tail(end);
    return result;
}

AdmissionResult scan_admission_impl(const Utf8Document& document,
                                    const CandidateSurface& candidate,
                                    CandidateSurfaceKind kind,
                                    AdmissionCursor* memo) {
    if (!candidate.valid())
        return {kind, candidate.begin, candidate.begin, candidate.begin, AdmissionOutcome::None};

    auto end = candidate.end;
    AdmissionResult result{
        kind, candidate.begin, candidate.end, candidate.end, AdmissionOutcome::None};
    if (kind == CandidateSurfaceKind::SignedColon) {
        // Preserve a grouped numeric core such as `+2 002` before admitting
        // lexical or punctuation continuations. Combining marks do not end
        // grouping; a lexical suffix does, leaving the next number independent.
        const auto can_group_after = [&](const NumericSurface& numeric) {
            return std::all_of(
                document.points.begin() + static_cast<std::ptrdiff_t>(numeric.end),
                document.points.begin() + static_cast<std::ptrdiff_t>(numeric.continuation_end),
                [](const Utf8CodePoint& point) { return text::is_combining_mark(point.value); });
        };
        if (can_group_after(candidate.numeric) &&
            candidate.numeric.digits_end - candidate.numeric.digits_begin <= 3) {
            bool grouped_seen = false;
            for (;;) {
                auto grouped_begin = end;
                while (grouped_begin < document.points.size() &&
                       text::is_group_space(document.points[grouped_begin].value))
                    ++grouped_begin;
                if (grouped_begin == end)
                    break;
                const auto grouped = scan_numeric_surface_impl(document, grouped_begin, kind);
                const auto grouped_count = grouped.digits_end - grouped.digits_begin;
                if (!grouped.valid() || grouped.sign != NumericSign::None ||
                    (grouped_count < 3 && !grouped_seen))
                    break;
                grouped_seen = true;
                record_admission_step(
                    result, end, grouped.continuation_end, AdmissionOutcome::Compound);
                if (!can_group_after(grouped))
                    break;
            }
        }
    }
    if (candidate.numeric.malformed_combining) {
        auto suffix = end;
        while (suffix < document.points.size() &&
               text::is_horizontal_space(document.points[suffix].value))
            ++suffix;
        if (suffix < document.points.size() &&
            is_spaced_connector(document.points[suffix].value, kind) &&
            !is_phrase_dash(document, suffix, kind)) {
            const auto outcome =
                suffix == end ? AdmissionOutcome::Attached : AdmissionOutcome::Spaced;
            record_admission_step(result, end, suffix + 1, outcome);
        }
    }
    for (;;) {
        const auto start = end;
        if (memo && memo->reuse_tail(result, AdmissionCursor::Grammar::Candidate))
            return result;
        if (kind == CandidateSurfaceKind::SignedColon) {
            // Decimal/time continuations are admitted before a lexical noun
            // (for example `-2.5 задачи`). The numeric surface scanner stops
            // at the intervening space, so attach only that immediate lexical
            // suffix here; punctuation followed by a new phrase remains a
            // boundary.
            const bool already_has_lexical_suffix =
                end > candidate.begin && (text::is_letter(document.points[end - 1].value) ||
                                          text::is_combining_mark(document.points[end - 1].value));
            if (!already_has_lexical_suffix) {
                const auto lexical = scan_lexical_suffix(document, end);
                if (lexical.end > lexical.continuation_begin)
                    record_admission_step(result, end, lexical.end, AdmissionOutcome::Attached);
            }
        }
        const auto attached = scan_candidate_continuation_impl(document, end, kind, memo);
        const auto spaced = scan_spaced_numeric_continuation_impl(document, end, kind, memo);
        const auto punctuated = scan_punctuated_continuation(document, end, kind, memo);
        auto next = std::max({attached, spaced, punctuated});
        auto step = classify_admission_step(document, end, attached, spaced, punctuated);
        if (kind == CandidateSurfaceKind::SignedColon) {
            auto connector = end;
            while (connector < document.points.size() &&
                   text::is_horizontal_space(document.points[connector].value))
                ++connector;
            if (connector + 1 == document.points.size() &&
                is_spaced_connector(document.points[connector].value, kind)) {
                next = std::max(next, connector + 1);
                step = connector == end ? AdmissionOutcome::Attached : AdmissionOutcome::Spaced;
            }
        }
        if (end > candidate.begin) {
            const auto previous = document.points[end - 1].value;
            if (is_spaced_connector(previous, kind)) {
                const auto previous_attached =
                    scan_candidate_continuation_impl(document, end - 1, kind, memo);
                const auto previous_spaced =
                    scan_spaced_numeric_continuation_impl(document, end - 1, kind, memo);
                const auto previous_next = std::max(previous_attached, previous_spaced);
                if (previous_next > next) {
                    next = previous_next;
                    step = AdmissionOutcome::Attached;
                }
            }
        }
        if (kind == CandidateSurfaceKind::Percent) {
            auto numeric_begin = next > end ? next : end;
            while (numeric_begin < document.points.size() &&
                   text::is_horizontal_space(document.points[numeric_begin].value))
                ++numeric_begin;
            if (numeric_begin < document.points.size() &&
                text::is_digit(document.points[numeric_begin].value)) {
                const auto tail = scan_numeric_surface(document, numeric_begin);
                if (tail.valid() && tail.continuation_end > next) {
                    next = std::max(next, tail.continuation_end);
                    step = numeric_begin == end ? AdmissionOutcome::Attached
                                                : AdmissionOutcome::Spaced;
                }
            }
        }
        if (!record_admission_step(result, end, next, step))
            break;
        if (memo)
            memo->path.emplace_back(
                start, step == AdmissionOutcome::None ? AdmissionOutcome::Compound : step);
    }
    if (memo)
        memo->finish_tail(end);
    return result;
}

} // namespace

AdmissionResult scan_admission(const Utf8Document& document,
                               const std::size_t begin,
                               const CandidateSurfaceKind kind,
                               AdmissionCursor* cursor) {
    if (cursor)
        cursor->check(document, kind);
    return scan_typed_admission(document, begin, kind, cursor);
}

AdmissionResult scan_admission(const Utf8Document& document,
                               const CandidateSurface& candidate,
                               CandidateSurfaceKind kind,
                               AdmissionCursor* cursor) {
    if (cursor)
        cursor->check(document, kind);
    return scan_admission_impl(document, candidate, kind, cursor);
}

AdmissionResult scan_admission(const Utf8Document& document,
                               SourceSpan core,
                               CandidateSurfaceKind kind,
                               AdmissionCursor* cursor) {
    const auto& points = document.points;
    auto begin = core.codepoint_begin;
    const auto end = core.codepoint_end;
    const bool prefixed = begin < end && kind == CandidateSurfaceKind::Currency &&
                          text::is_currency_symbol(points[begin].value);
    // A currency prefix followed by another field separator is not yet a full core.
    if (prefixed && end < points.size() && text::is_field_separator(points[end].value))
        return {kind, begin, end, end, AdmissionOutcome::None, true};
    if (begin > 0 && (prefixed || kind == CandidateSurfaceKind::Date)) {
        const auto sign = points[begin - 1].value;
        if (text::is_numeric_sign(sign) || (prefixed && text::is_range_connector(sign)))
            --begin;
    }
    auto result = scan_admission(document, end, kind, cursor);
    // A contextual core with an attached prefix is a boundary rejection.
    // Its leading operator belongs to the same diagnostic as its tail.
    if (begin > 0 && kind == CandidateSurfaceKind::Contextual) {
        const auto previous = points[begin - 1].value;
        result.fragment = !mixed_quantity_left_boundary(previous);
        if (previous == '/' || previous == '+' || previous == '-' ||
            text::is_range_connector(previous))
            --begin;
    }
    result.begin = begin;
    return result;
}

const NumericSurfaceIndex::Entry* NumericSurfaceIndex::containing(std::size_t point) const {
    const auto found = std::lower_bound(
        ranges.begin(), ranges.end(), point, [](const Entry& range, std::size_t value) {
            return range.end <= value;
        });
    return found != ranges.end() && found->surface_begin < point ? &*found : nullptr;
}

bool NumericSurfaceIndex::contains(std::size_t point) const {
    return containing(point) != nullptr;
}

bool NumericSurfaceIndex::overlaps(std::size_t begin, std::size_t end) const {
    const auto found = std::lower_bound(
        ranges.begin(), ranges.end(), begin, [](const Entry& range, std::size_t value) {
            return range.end <= value;
        });
    return found != ranges.end() && found->surface_begin < end && begin < found->end;
}

namespace {

bool is_independent_cardinal_candidate_impl(const Utf8Document& document,
                                            const CandidateSurface& candidate,
                                            AdmissionCursor* memo) {
    const auto& numeric = candidate.numeric;
    if (!candidate.valid() || numeric.exponent != ExponentState::None ||
        numeric.malformed_combining || numeric.sign == NumericSign::Plus ||
        numeric.sign == NumericSign::UnicodeMinus)
        return false;
    const auto lexical = scan_lexical_suffix(document, numeric.end);
    if (lexical.continuation_begin == numeric.end || lexical.end == lexical.continuation_begin)
        return false;
    const auto& points = document.points;
    if (numeric_left_boundary(document, candidate.begin) != NumericLeftBoundary::Independent)
        return false;
    auto tail = lexical.end;
    while (tail < points.size() && text::is_horizontal_space(points[tail].value))
        ++tail;
    // A bare compound connector is not an independent cardinal+noun ending.
    if (tail < points.size() &&
        is_spaced_connector(points[tail].value, CandidateSurfaceKind::Contextual)) {
        auto next = tail + 1;
        while (next < points.size() && text::is_horizontal_space(points[next].value))
            ++next;
        const bool spaced = next > tail + 1;
        while (next < points.size() && text::is_opening_delimiter(points[next].value)) {
            ++next;
            while (next < points.size() && text::is_horizontal_space(points[next].value))
                ++next;
        }
        // Opening quotes/brackets may introduce the lexical phrase after a spaced dash.
        const bool dash_punctuation =
            tail > lexical.end && (points[tail].value == 0x2013 || points[tail].value == 0x2014) &&
            spaced && next < points.size() && text::is_letter(points[next].value);
        if (!dash_punctuation)
            return false;
    }
    // Reject a local connector before walking its potentially document-long continuation.
    const auto admission =
        scan_admission_impl(document, candidate, CandidateSurfaceKind::Contextual, memo);
    if (admission.extended() && admission.outcome != AdmissionOutcome::Punctuated)
        return false;
    // A three-digit component after a standalone 1-3 digit head and horizontal whitespace
    // belongs to the earlier grouped surface, not a new cardinal owner.
    if (numeric.sign == NumericSign::None && numeric.digits_end - numeric.digits_begin == 3) {
        auto previous_end = candidate.begin;
        while (previous_end > 0 && text::is_horizontal_space(points[previous_end - 1].value))
            --previous_end;
        if (previous_end < candidate.begin) {
            auto previous_begin = previous_end;
            // Four digits suffice to rule out a 1-3 digit grouping head.
            while (previous_begin > 0 && previous_end - previous_begin < 4 &&
                   text::is_digit(points[previous_begin - 1].value))
                --previous_begin;
            const auto digits = previous_end - previous_begin;
            if (digits >= 1 && digits <= 3 &&
                (previous_begin == 0 ||
                 !text::is_lexical_numeric_boundary(points[previous_begin - 1].value)))
                return false;
        }
    }
    return true;
}

} // namespace

bool is_independent_cardinal_candidate(const Utf8Document& document,
                                       const CandidateSurface& candidate) {
    return is_independent_cardinal_candidate_impl(document, candidate, nullptr);
}

bool CardinalSourceIndex::contains(const SourceRange source) const {
    const auto found =
        std::lower_bound(ranges.begin(),
                         ranges.end(),
                         source,
                         [](const SourceRange& range, const SourceRange& value) {
                             return range.offset < value.offset ||
                                    (range.offset == value.offset && range.length < value.length);
                         });
    return found != ranges.end() && found->offset == source.offset &&
           found->length == source.length;
}

CardinalSourceIndex build_cardinal_source_index(const MappedText& text) {
    CardinalSourceIndex index;
    const Utf8Document document(text.text);
    if (!document.valid)
        return index;
    AdmissionCursor memo(document);
    for (std::size_t point = 0; point < document.points.size(); ++point) {
        if (!is_numeric_surface_start(document, point))
            continue;
        const auto candidate =
            scan_candidate_surface_impl(document, point, CandidateSurfaceKind::Contextual, &memo);
        if (!candidate.valid())
            continue;
        if (is_independent_cardinal_candidate_impl(document, candidate, &memo)) {
            const auto core = document.span_from_codepoints(point, candidate.numeric.end);
            index.ranges.push_back(text.source_range(core.byte_begin, core.byte_end));
        }
        point = std::max(point, candidate.end - 1);
    }
    std::sort(index.ranges.begin(),
              index.ranges.end(),
              [](const SourceRange& left, const SourceRange& right) {
                  return left.offset < right.offset ||
                         (left.offset == right.offset && left.length < right.length);
              });
    index.ranges.erase(std::unique(index.ranges.begin(),
                                   index.ranges.end(),
                                   [](const SourceRange& left, const SourceRange& right) {
                                       return left.offset == right.offset &&
                                              left.length == right.length;
                                   }),
                       index.ranges.end());
    return index;
}

NumericSurfaceIndex build_numeric_surface_index(const Utf8Document& document) {
    NumericSurfaceIndex index;
    const auto& points = document.points;
    std::optional<NumericScanCursor> cursor;
    for (std::size_t point = 0; point < points.size(); ++point) {
        if (!is_numeric_surface_start(document, point))
            continue;
        const auto numeric = scan_numeric_surface(document, point);
        if (!numeric.valid() || numeric.exponent == ExponentState::None) {
            point = std::max(point, numeric.end == 0 ? point : numeric.end - 1);
            continue;
        }
        if (!cursor)
            cursor.emplace(document);
        const auto candidate =
            scan_candidate_surface(document, point, CandidateSurfaceKind::Technical, &*cursor);
        index.ranges.push_back({point, numeric.end, candidate.end});
        point = std::max(point, candidate.end - 1);
    }
    return index;
}

namespace {

std::size_t
scan_numeric_tokens(const Utf8Document& document, std::size_t start, bool consume_lexical_suffix) {
    const auto& points = document.points;
    // Opaque tokens can include punctuation (e.g. parenthesized digits).
    // A clause boundary cannot link another token or extend the current one.
    const auto connector = [](std::uint32_t value) {
        return text::is_ascii_punctuation(value) && !text::is_clause_separator(value);
    };
    std::size_t continuation_end = start;
    while (continuation_end < points.size()) {
        auto token_begin = continuation_end;
        while (token_begin < points.size() && text::is_horizontal_space(points[token_begin].value))
            ++token_begin;
        if (token_begin >= points.size())
            break;
        auto token_end = token_begin;
        while (token_end < points.size()) {
            if (connector(points[token_end].value)) {
                ++token_end;
            } else if (text::is_range_connector(points[token_end].value)) {
                auto after_connector = token_end + 1;
                while (after_connector < points.size() &&
                       text::is_horizontal_space(points[after_connector].value))
                    ++after_connector;
                if (after_connector >= points.size() ||
                    !text::is_digit(points[after_connector].value))
                    break;
                token_end = after_connector;
                continue;
            } else {
                break;
            }
            while (token_end < points.size() && text::is_horizontal_space(points[token_end].value))
                ++token_end;
        }
        if (token_end >= points.size() || !text::is_digit(points[token_end].value))
            break;
        while (token_end < points.size()) {
            if (text::is_digit(points[token_end].value) || connector(points[token_end].value)) {
                ++token_end;
                continue;
            }
            if (text::is_range_connector(points[token_end].value)) {
                auto after_connector = token_end + 1;
                while (after_connector < points.size() &&
                       text::is_horizontal_space(points[after_connector].value))
                    ++after_connector;
                if (after_connector >= points.size() ||
                    !text::is_digit(points[after_connector].value))
                    break;
                token_end = after_connector;
                continue;
            }
            if (consume_lexical_suffix && (text::is_letter(points[token_end].value) ||
                                           text::is_combining_mark(points[token_end].value))) {
                ++token_end;
                continue;
            }
            break;
        }
        continuation_end = token_end;
    }
    return continuation_end;
}

} // namespace

std::size_t scan_numeric_continuation_points(const Utf8Document& document,
                                             std::size_t start,
                                             bool consume_lexical_suffix,
                                             NumericScanCursor* cursor) {
    if (!cursor)
        return scan_numeric_tokens(document, start, consume_lexical_suffix);
    cursor->check(document);
    auto& ends = consume_lexical_suffix ? cursor->numeric_lexical_ends : cursor->numeric_ends;
    return scan_endpoint(document, start, &ends, [&](std::size_t begin) {
        return scan_numeric_tokens(document, begin, consume_lexical_suffix);
    });
}

} // namespace tts_front::detail
