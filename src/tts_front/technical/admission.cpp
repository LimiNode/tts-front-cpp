#include "tts_front/core/edit_script.hpp"
#include "tts_front/core/numeric_scanner.hpp"
#include "tts_front/core/text/codepoint_classification.hpp"
#include "tts_front/core/utf8.hpp"
#include "tts_front/core/utf8_document.hpp"
#include "tts_front/technical.hpp"
#include "tts_front/technical/patterns.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace tts_front::detail::technical {

using CodePoint = Utf8CodePoint;

namespace {

using TechnicalPatternCatalog = std::array<Pattern, 10>;

const TechnicalPatternCatalog& technical_pattern_catalog() {
    static const TechnicalPatternCatalog catalog = {Pattern::Url,
                                                    Pattern::Utf8Email,
                                                    Pattern::Email,
                                                    Pattern::Ipv4,
                                                    Pattern::Version,
                                                    Pattern::Http,
                                                    Pattern::Gpu,
                                                    Pattern::Identifier,
                                                    Pattern::Cpp,
                                                    Pattern::Csharp};
    return catalog;
}

} // namespace

MappedText protect(MappedText text, ProtectedSpans& protected_spans) {
    std::optional<Utf8Document> decoded;
    NumericSurfaceIndex scientific_index;
    for (const auto pattern : technical_pattern_catalog()) {
        const auto ranges = scan_pattern_ranges(text.text, pattern);
        if (ranges.empty())
            continue;
        if (!decoded) {
            decoded.emplace(text.text);
            scientific_index = build_numeric_surface_index(*decoded);
        }
        const auto& document = *decoded;
        MappedText output;
        output.preserved_ranges = text.preserved_ranges;
        std::size_t cursor = 0;
        std::size_t run_cursor = 0;
        for (const auto& range : ranges) {
            const auto begin = range.offset;
            const auto finish = begin + range.length;
            if (pattern == Pattern::Identifier && overlaps_preserved_range(text, begin, finish))
                continue;
            const auto match_point = codepoint_index_at_or_after(document, begin);
            const auto match_end_point = codepoint_index_at_or_after(document, finish);
            const auto value = text.text.substr(begin, range.length);
            const bool generic_identifier = pattern == Pattern::Identifier;
            if (generic_identifier) {
                auto predecessor = match_point;
                while (predecessor > 0 &&
                       text::is_horizontal_space(document.points[predecessor - 1].value))
                    --predecessor;
                if (predecessor > 0 &&
                    text::is_combining_mark(document.points[predecessor - 1].value))
                    continue;
            }
            // A hash suffix immediately following an unsupported dot-decimal
            // percentage belongs to that numeric candidate, not to a
            // standalone C#-style technical token.  Leave it visible for the
            // malformed admission pass so the warning remains atomic.
            if (generic_identifier && begin > 0 && text.text[begin - 1] == '%')
                continue;
            if (generic_identifier && !has_known_identifier_prefix(value) &&
                scientific_index.overlaps(match_point, match_end_point))
                continue;
            const bool scientific_suffix = match_point < document.points.size() && !value.empty() &&
                                           (value.front() == '#' || value.front() == '$') &&
                                           scientific_index.contains(match_point);
            if (scientific_suffix)
                continue;
            // Do not shield an incomplete scientific suffix (`e+x`) that is
            // attached to a numeric candidate.  The language admission pass
            // must see the complete `+1e+x` expression and preserve it
            // atomically instead of leaving only `+1` visible.
            if (pattern == Pattern::Identifier && begin > 0 &&
                (text.text[begin - 1] >= '0' && text.text[begin - 1] <= '9') && !value.empty() &&
                (value.front() == 'e' || value.front() == 'E'))
                continue;
            output.append_copy_with_cursor(text, cursor, begin, run_cursor);
            const auto marker = protected_spans.add(text.text, value);
            output.append_generated(text, begin, finish, marker);
            cursor = finish;
        }
        if (cursor == 0)
            continue;
        output.append_copy_with_cursor(text, cursor, text.text.size(), run_cursor);
        decoded.reset(); // Subsequent patterns run on the new marker text.
        text = std::move(output);
    }
    return text;
}
MappedText restore(MappedText text, const ProtectedSpans& table) {
    const auto& protected_spans = table.entries();
    if (protected_spans.empty() || text.text.empty())
        return text;

    std::unordered_map<std::string, std::string> values;
    values.reserve(protected_spans.size());
    for (const auto& span : protected_spans)
        values.emplace(span.marker, span.value);

    // Expand nested markers in memory first.  Technical shielding can nest a
    // currency/number marker inside an URL marker; resolving that nesting here
    // lets us restore every marker with one source edit sweep.
    std::function<std::string(const std::string&, std::vector<std::string>&)> expand =
        [&](const std::string& value, std::vector<std::string>& stack) {
            std::string result;
            std::size_t cursor = 0;
            while (cursor < value.size()) {
                const auto marker_begin = value.find('\x01', cursor);
                if (marker_begin == std::string::npos) {
                    result.append(value, cursor, std::string::npos);
                    break;
                }
                result.append(value, cursor, marker_begin - cursor);
                const auto marker_end = value.find('\x02', marker_begin + 1);
                if (marker_end == std::string::npos) {
                    result.append(value, marker_begin, std::string::npos);
                    break;
                }
                const std::string marker =
                    value.substr(marker_begin, marker_end - marker_begin + 1);
                const auto found = values.find(marker);
                if (found == values.end() ||
                    std::find(stack.begin(), stack.end(), marker) != stack.end()) {
                    result.append(marker);
                } else {
                    stack.push_back(marker);
                    result += expand(found->second, stack);
                    stack.pop_back();
                }
                cursor = marker_end + 1;
            }
            return result;
        };

    std::unordered_map<std::string, std::string> expanded;
    expanded.reserve(values.size());
    for (const auto& span : protected_spans) {
        std::vector<std::string> stack{span.marker};
        expanded.emplace(span.marker, expand(span.value, stack));
    }

    const MappedText& input = text;
    MappedText output;
    output.preserved_ranges = input.preserved_ranges;
    std::size_t cursor = 0;
    std::size_t copied_until = 0;
    std::size_t run_cursor = 0;
    while (cursor < input.text.size()) {
        if (input.text[cursor] != '\x01') {
            ++cursor;
            continue;
        }
        const auto marker_end = input.text.find('\x02', cursor + 1);
        if (marker_end == std::string::npos)
            break;
        const std::string marker = input.text.substr(cursor, marker_end - cursor + 1);
        const auto found = expanded.find(marker);
        if (found == expanded.end()) {
            cursor = marker_end + 1;
            continue;
        }
        output.append_copy_with_cursor(input, copied_until, cursor, run_cursor);
        output.append_generated(input, cursor, marker_end + 1, found->second);
        copied_until = marker_end + 1;
        cursor = copied_until;
    }
    output.append_copy_with_cursor(input, copied_until, input.text.size(), run_cursor);
    return output;
}

// Technical shielding intentionally runs before the general numeric pass, but
// numeric-leading scientific/encoded candidates must be admitted first.  If
// they are hidden as (for example) `e+3` or `$3`, the generic normalizer can
// rewrite only the leading numeric fragment.
MappedText protect_numeric_candidates(MappedText text,
                                      WarningSink& warnings,
                                      ProtectedSpans& protected_spans,
                                      const SourceRangeIndex* source_fields) {
    // Admit grouped percentage tails attached to a technical identifier before
    // technical shielding hides the identifier itself.  Otherwise a token such
    // as `x$+1,234%` would leave `,234%` visible to the generic normalizer.
    Utf8Document document(text.text);
    const auto percentages = scan_pattern_ranges(text.text, Pattern::NumericPercent);
    if (!percentages.empty()) {
        std::vector<SourceEdit> edits;
        std::size_t cursor = 0;
        const auto fields = text.visible_fields(source_fields);
        const auto scientific_index = build_numeric_surface_index(document);
        const auto starts_separate_owner = [&](const std::size_t offset) {
            const auto boundary = codepoint_index_at_or_after(document, offset);
            const auto next = next_separated_field(document, boundary);
            if (next == boundary || next >= document.points.size())
                return false;
            if (starts_typed_field(document, next, &fields))
                return true;
            if (document.points[next].value != 0x01 || !text.preserved_ranges)
                return false;
            // An earlier numeric refusal may already be represented by a
            // marker. Use its source owner without scanning the marker.
            const auto marker = document.points[next].offset;
            const auto run = text.run_at(marker);
            if (run == text.runs.end() || run->output_begin != marker || run->direct_copy)
                return false;
            const auto owner = text.preserved_ranges->first_overlap({run->source.offset, 1});
            return owner && owner->offset == run->source.offset;
        };
        for (const auto& range : percentages) {
            const auto begin = range.offset;
            if (begin < cursor)
                continue;
            const auto base_finish = begin + range.length;
            if (overlaps_preserved_range(text, begin, base_finish))
                continue;
            const auto base = std::string_view(text.text).substr(begin, range.length);
            const auto base_point = codepoint_index_at_or_after(document, begin);
            const auto base_end_point = codepoint_index_at_or_after(document, base_finish);
            if (scientific_index.overlaps(base_point, base_end_point))
                continue;
            if (begin > 0 && !base.empty() && (base.front() == 'e' || base.front() == 'E') &&
                text::is_digit(static_cast<unsigned char>(text.text[begin - 1])))
                continue;
            const auto is_ascii_digit = [](char value) { return value >= '0' && value <= '9'; };
            const auto unicode_connector_length = [&](std::size_t offset) {
                if (offset + 2 >= text.text.size())
                    return std::size_t{0};
                const auto first = static_cast<unsigned char>(text.text[offset]);
                const auto second = static_cast<unsigned char>(text.text[offset + 1]);
                const auto third = static_cast<unsigned char>(text.text[offset + 2]);
                if (first == 0xe2 && second == 0x80 && third >= 0x90 && third <= 0x95)
                    return std::size_t{3};
                if (first == 0xe2 && second == 0x88 && third == 0x92)
                    return std::size_t{3};
                return std::size_t{0};
            };
            const auto scan_numeric_continuation = [&](std::size_t start) {
                const auto start_index = codepoint_index_at_or_after(document, start);
                const auto end_index =
                    scan_numeric_continuation_points(document, start_index, true);
                return document.span_from_codepoints(start_index, end_index).byte_end;
            };
            std::size_t finish = base_finish;
            bool independent_field = false;
            if (base_finish < text.text.size() &&
                (text.text[base_finish] == ',' || text.text[base_finish] == '%')) {
                auto probe = base_finish;
                bool saw_digit = false;
                const bool lexical_decimal = source_fields && text.text[base_finish] == ',' &&
                                             base.find_first_of("+-") != std::string_view::npos &&
                                             !has_known_identifier_prefix(base);
                while (probe < text.text.size()) {
                    const char value = text.text[probe];
                    const auto unicode_length = unicode_connector_length(probe);
                    if (is_ascii_digit(value)) {
                        ++probe;
                        saw_digit = true;
                    } else if (unicode_length != 0) {
                        auto after_connector = probe + unicode_length;
                        while (after_connector < text.text.size() &&
                               text::is_horizontal_space(text.text[after_connector]))
                            ++after_connector;
                        if (after_connector >= text.text.size() ||
                            !is_ascii_digit(text.text[after_connector]))
                            break;
                        probe += unicode_length;
                    } else if (lexical_decimal && saw_digit &&
                               (value == ';' ||
                                (!text::is_horizontal_space(text.text[probe - 1]) &&
                                 (text::is_horizontal_space(value) || value == '\r' ||
                                  value == '\n' || static_cast<unsigned char>(value) >= 0x80))) &&
                               starts_separate_owner(probe)) {
                        independent_field = true;
                        break;
                    } else if (value != '%' && (text::is_ascii_punctuation(value) ||
                                                text::is_horizontal_space(value))) {
                        ++probe;
                    } else {
                        break;
                    }
                }
                if (probe < text.text.size() && text.text[probe] == '%') {
                    const auto after_percent = probe + 1;
                    const auto continuation_end = scan_numeric_continuation(after_percent);
                    if (continuation_end != after_percent || (base_finish != probe && saw_digit))
                        finish = continuation_end;
                }
                if (finish == base_finish && probe > base_finish && saw_digit)
                    finish = probe;
            }
            if (finish == base_finish) {
                auto connector = base_finish;
                while (connector < text.text.size() &&
                       text::is_horizontal_space(text.text[connector]))
                    ++connector;
                const auto connector_length =
                    connector < text.text.size() &&
                            (text.text[connector] == '/' || text.text[connector] == '=' ||
                             text.text[connector] == '*' || text.text[connector] == '-' ||
                             unicode_connector_length(connector) != 0)
                        ? (unicode_connector_length(connector) != 0
                               ? unicode_connector_length(connector)
                               : std::size_t{1})
                        : std::size_t{0};
                if (connector_length != 0) {
                    auto after_connector = connector + connector_length;
                    while (after_connector < text.text.size() &&
                           text::is_horizontal_space(text.text[after_connector]))
                        ++after_connector;
                    if (after_connector < text.text.size() &&
                        is_ascii_digit(text.text[after_connector]))
                        finish = scan_numeric_continuation(after_connector);
                }
            }
            // The speculative continuation of an identifier cannot take
            // ownership of a previously admitted amount in the next phrase.
            if (finish == base_finish || overlaps_preserved_range(text, base_finish, finish))
                continue;
            std::size_t protected_begin = base_finish;
            if (const auto dollar = base.find('$'); dollar != std::string::npos) {
                protected_begin = begin + dollar;
            } else if (!base.empty() && base.front() == '#') {
                protected_begin = begin;
            } else if (base.rfind("C++", 0) != 0 && base.rfind("V", 0) != 0) {
                if (const auto sign = base.find_first_of("+-"); sign != std::string::npos)
                    protected_begin = begin + sign;
            }
            // Technical regexes can begin immediately after a leading sign
            // (for example the `1e+3` suffix in `+1e+3`).  Extend the source
            // span over that sign so admission remains atomic and warning
            // offsets never expose a partial candidate.
            const auto protected_point = codepoint_index_at_or_after(document, protected_begin);
            if (protected_point > 0) {
                const auto previous = document.points[protected_point - 1].value;
                if (previous == '+' || previous == '-' || previous == 0x2212)
                    protected_begin = document.points[protected_point - 1].offset;
            }
            if (independent_field) {
                warnings.add(WarningCode::UnresolvedNumber,
                             unsupported_numeric_message,
                             text.source_range(protected_begin, finish));
            } else {
                NumericCandidate candidate{document.span_from_bytes(protected_begin, finish),
                                           NumericCandidateKind::Technical};
                add_protected_candidate(text, candidate, warnings, protected_spans, edits);
            }
            cursor = finish;
        }
        if (!edits.empty()) {
            text = apply_source_edits(text, std::move(edits));
            document = Utf8Document(text.text);
        }
    }

    if (!document.valid)
        return text;
    // Earlier admissions are opaque to both starts and extensions. Keep the
    // original codepoint offsets, just as in signed-colon admission.
    for (auto& point : document.points)
        if (overlaps_preserved_range(text, point.offset, point.offset + point.length))
            point.value = 0;
    const auto& points = document.points;
    const auto scientific_index = build_numeric_surface_index(document);

    std::vector<SourceEdit> edits;
    std::size_t grouped_end = 0;
    for (std::size_t index = 0; index < points.size();) {
        if (index > 0 && text::is_digit(points[index].value) &&
            text::is_currency_symbol(points[index - 1].value) && points[index - 1].value != '$') {
            auto currency_begin = index - 1;
            if (currency_begin > 0 && (points[currency_begin - 1].value == '+' ||
                                       points[currency_begin - 1].value == '-' ||
                                       points[currency_begin - 1].value == 0x2212))
                --currency_begin;
            auto numeric_end = index + 1;
            while (numeric_end < points.size() && text::is_digit(points[numeric_end].value))
                ++numeric_end;
            while (numeric_end < points.size() &&
                   (points[numeric_end].value == ',' || points[numeric_end].value == '.') &&
                   numeric_end + 1 < points.size() &&
                   text::is_digit(points[numeric_end + 1].value)) {
                ++numeric_end;
                while (numeric_end < points.size() && text::is_digit(points[numeric_end].value))
                    ++numeric_end;
            }
            NumericCandidate candidate{document.span_from_codepoints(currency_begin, numeric_end),
                                       NumericCandidateKind::Currency};
            add_protected_candidate(text, candidate, warnings, protected_spans, edits);
            index = numeric_end;
            continue;
        }
        if (points[index].value == '$' && index + 1 < points.size() &&
            text::is_digit(points[index + 1].value)) {
            auto currency_begin = index;
            if (currency_begin > 0 && (points[currency_begin - 1].value == '+' ||
                                       points[currency_begin - 1].value == '-' ||
                                       points[currency_begin - 1].value == 0x2212))
                --currency_begin;
            auto numeric_end = index + 1;
            while (numeric_end < points.size() && text::is_digit(points[numeric_end].value))
                ++numeric_end;
            while (numeric_end < points.size() &&
                   (points[numeric_end].value == ',' || points[numeric_end].value == '.') &&
                   numeric_end + 1 < points.size() &&
                   text::is_digit(points[numeric_end + 1].value)) {
                numeric_end += 1;
                while (numeric_end < points.size() && text::is_digit(points[numeric_end].value))
                    ++numeric_end;
            }
            if (numeric_end < points.size() && points[numeric_end].value == '%') {
                const auto protected_end =
                    scan_numeric_continuation_points(document, numeric_end + 1, false);
                NumericCandidate candidate{
                    document.span_from_codepoints(currency_begin, protected_end),
                    NumericCandidateKind::Currency,
                    true,
                    false,
                    true};
                add_protected_candidate(text, candidate, warnings, protected_spans, edits);
                index = protected_end;
                continue;
            }
        }
        const bool starts_number =
            text::is_digit(points[index].value) ||
            ((points[index].value == '-' || points[index].value == '+' ||
              points[index].value == 0x2212) &&
             index + 1 < points.size() && text::is_digit(points[index + 1].value));
        const bool scientific_suffix_start = scientific_index.contains(index);
        if (!starts_number || scientific_suffix_start ||
            (index > 0 && text::is_lexical_numeric_boundary(points[index - 1].value))) {
            ++index;
            continue;
        }

        const auto numeric = scan_numeric_prefix(document, index);
        // Every interior digit run in this forward scan is a complete
        // triple with the same right edge. Reuse just that edge, not any
        // currency/connector decision belonging to an earlier start.
        if (numeric.digits_end > grouped_end)
            grouped_end = scan_grouped_digits_end(document, numeric);
        auto end_index = grouped_end;
        if (end_index < points.size() &&
            (points[end_index].value == '.' || points[end_index].value == ',' ||
             points[end_index].value == ':') &&
            end_index + 1 < points.size() && text::is_digit(points[end_index + 1].value)) {
            ++end_index;
            while (end_index < points.size() && text::is_digit(points[end_index].value))
                ++end_index;
        }

        auto currency_suffix = end_index;
        while (currency_suffix < points.size() &&
               text::is_horizontal_space(points[currency_suffix].value))
            ++currency_suffix;
        if (currency_suffix < points.size() &&
            text::is_currency_symbol(points[currency_suffix].value) &&
            (currency_suffix + 1 >= points.size() ||
             !text::is_digit(points[currency_suffix + 1].value))) {
            const auto suffix_end = currency_suffix + 1;
            const auto currency_end =
                std::max(suffix_end,
                         scan_admission(document, suffix_end, CandidateSurfaceKind::Currency).end);
            NumericCandidate candidate{document.span_from_codepoints(index, currency_end),
                                       NumericCandidateKind::Currency,
                                       true};
            add_protected_candidate(text, candidate, warnings, protected_spans, edits);
            index = currency_end;
            continue;
        }

        const auto currency_begin = scan_currency_prefix_begin(document, index);
        if (currency_begin != index) {
            end_index = scan_currency_numeric_end(document, index);
            const auto currency_end =
                scan_admission(document, end_index, CandidateSurfaceKind::Currency).end;
            if (currency_end > end_index) {
                NumericCandidate candidate{
                    document.span_from_codepoints(currency_begin, currency_end),
                    NumericCandidateKind::Currency,
                    true};
                add_protected_candidate(text, candidate, warnings, protected_spans, edits);
                index = currency_end;
                continue;
            }
        }

        std::size_t suffix_end = end_index;
        bool encoded_suffix = false;
        if (end_index < points.size() &&
            (points[end_index].value == '#' || points[end_index].value == '$')) {
            auto probe = end_index + 1;
            const auto suffix_begin = probe;
            while (probe < points.size() &&
                   (text::is_digit(points[probe].value) || text::is_letter(points[probe].value) ||
                    text::is_combining_mark(points[probe].value) || points[probe].value == '_'))
                ++probe;
            if (probe != suffix_begin) {
                suffix_end = probe;
                encoded_suffix = true;
            }
        }

        const bool terminal_connector =
            !encoded_suffix && end_index < points.size() &&
            (points[end_index].value == '$' || points[end_index].value == '#');
        if (!encoded_suffix && !terminal_connector) {
            ++index;
            continue;
        }
        if (terminal_connector) {
            suffix_end = end_index + 1;
        }

        NumericCandidate candidate{
            document.span_from_codepoints(index, suffix_end), NumericCandidateKind::Numeric, true};
        add_protected_candidate(text, candidate, warnings, protected_spans, edits);
        index = suffix_end;
    }
    return apply_source_edits(text, std::move(edits));
}

std::vector<SourceRange> scan_protected_ranges(const Utf8Document& document,
                                               std::vector<SourceRange>* admission_barriers) {
    std::vector<SourceRange> ranges;
    const auto text = document.bytes;
    const auto numeric_index =
        admission_barriers ? build_numeric_surface_index(document) : NumericSurfaceIndex{};
    SourceRangeIndex specific;
    for (const auto pattern : technical_pattern_catalog()) {
        for (const auto& range : scan_pattern_ranges(text, pattern)) {
            // A generic identifier can cross a precise token boundary
            // (e.g. a version ending before a currency prefix). Keep the
            // precise owner; URL/email ranges themselves remain opaque.
            if (pattern == Pattern::Identifier) {
                if (const auto owner = specific.first_overlap({range.offset, 1})) {
                    const auto end = owner->offset + owner->length;
                    if (end < range.offset + range.length) {
                        const auto point = codepoint_index_at_or_after(document, end);
                        if (text::is_currency_symbol(document.points[point].value) &&
                            is_numeric_surface_start(document, point + 1))
                            continue;
                    }
                }
            } else {
                specific.insert(range);
            }
            ranges.push_back(range);
            if (!admission_barriers)
                continue;
            if (pattern == Pattern::Identifier) {
                const auto value = text.substr(range.offset, range.length);
                const auto begin = codepoint_index_at_or_after(document, range.offset);
                const auto finish =
                    codepoint_index_at_or_after(document, range.offset + range.length);
                // A reachable hash suffix is numeric continuation, not a
                // barrier. Scientific ownership matches technical shielding.
                if (value.front() == '#' ||
                    (!has_known_identifier_prefix(value) && numeric_index.overlaps(begin, finish)))
                    continue;
            }
            admission_barriers->push_back(range);
        }
    }
    const auto merge = [](std::vector<SourceRange> ranges) {
        std::sort(
            ranges.begin(), ranges.end(), [](const SourceRange& left, const SourceRange& right) {
                return left.offset < right.offset ||
                       (left.offset == right.offset && left.length > right.length);
            });
        std::vector<SourceRange> merged;
        for (const auto& range : ranges) {
            if (!merged.empty() && range.offset <= merged.back().offset + merged.back().length) {
                const auto end = std::max(merged.back().offset + merged.back().length,
                                          range.offset + range.length);
                merged.back().length = end - merged.back().offset;
            } else {
                merged.push_back(range);
            }
        }
        return merged;
    };
    if (admission_barriers)
        *admission_barriers = merge(std::move(*admission_barriers));
    return merge(std::move(ranges));
}

} // namespace tts_front::detail::technical
