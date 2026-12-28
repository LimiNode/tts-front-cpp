#include "tts_front/core/edit_script.hpp"
#include "tts_front/core/numeric_scanner.hpp"
#include "tts_front/core/text/codepoint_classification.hpp"
#include "tts_front/core/utf8.hpp"
#include "tts_front/core/utf8_document.hpp"
#include "tts_front/normalization.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <regex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tts_front::detail {

using CodePoint = Utf8CodePoint;

TypedCandidates::TypedCandidates(std::string_view input, SourceRangeIndex prior)
    : document(input), signed_colon_ranges(std::move(prior)) {}

void TypedCandidates::build_groups(const std::vector<SourceRange>& technical_barriers) {
    for (const auto& range : signed_colon_ranges)
        grouping_barriers.insert(range);
    for (const auto& range : technical_barriers)
        grouping_barriers.insert(range);
    SourceRangeIndex malformed_groups;
    groups = scan_grouped_numeric_ranges(document, grouping_barriers, &malformed_groups);
    for (const auto& core : typed_cores)
        if (malformed_groups.overlaps(core))
            rejected.insert(core);
    // An objection already displaced by an earlier owner cannot absorb
    // a separate rejection through a newly discovered grouping extent.
    rejected.discard_overlaps(signed_colon_ranges);
}

void TypedCandidates::reject_mixed(SourceRange range, MixedRejection reason) {
    mixed_reasons.emplace(range.offset, reason);
    rejected.insert(range);
}

void TypedCandidates::apply(MappedText& text,
                            WarningSink& warnings,
                            std::vector<ProtectedSpan>& protected_spans) {
    rejected.extend_overlaps(groups);
    std::vector<SourceEdit> edits;
    for (const auto& range : rejected) {
        const auto end = range.offset + range.length;
        if (overlaps_preserved_range(text, range.offset, end))
            continue;
        const auto mixed = mixed_reasons.lower_bound(range.offset);
        if (mixed != mixed_reasons.end() && mixed->first < end) {
            // A boundary or parse failure only describes the original
            // anchor, not a larger candidate recovered to its left.
            const auto reason =
                mixed->first == range.offset ? mixed->second : MixedRejection::Candidate;
            const auto message = reason == MixedRejection::Boundary
                                     ? "Unsupported mixed-language numeric boundary"
                                 : reason == MixedRejection::Unparsed
                                     ? "Unable to parse mixed-language candidate"
                                     : "Unsupported mixed-language numeric candidate";
            warnings.add(
                WarningCode::UnresolvedNumber, message, text.source_range(range.offset, end));
            continue;
        }
        const auto span = document.span_from_bytes(range.offset, end);
        add_protected_candidate(text,
                                NumericCandidate{span, NumericCandidateKind::Numeric, true},
                                warnings,
                                protected_spans,
                                edits);
    }
    for (auto& replacement : replacements)
        if (!rejected.overlaps({replacement.begin, replacement.end - replacement.begin}) &&
            !overlaps_preserved_range(text, replacement.begin, replacement.end))
            edits.push_back(std::move(replacement));
    if (!edits.empty())
        text = apply_source_edits(text, std::move(edits));
}

bool numeric_match_has_valid_boundaries(const std::vector<CodePoint>& points,
                                        std::size_t begin,
                                        std::size_t end) {
    const auto first = std::lower_bound(
        points.begin(), points.end(), begin, [](const CodePoint& point, std::size_t offset) {
            return point.offset < offset;
        });
    const auto after = std::lower_bound(
        points.begin(), points.end(), end, [](const CodePoint& point, std::size_t offset) {
            return point.offset < offset;
        });
    auto first_digit = after;
    for (auto point = first; point != after; ++point) {
        if (text::is_digit(point->value)) {
            first_digit = point;
            break;
        }
    }
    if (first_digit == after)
        return true;

    auto last_digit = first_digit;
    for (auto point = first_digit; point != after; ++point) {
        if (text::is_digit(point->value))
            last_digit = point;
    }
    const auto first_index = static_cast<std::size_t>(first_digit - points.begin());
    const auto next_index = static_cast<std::size_t>(after - points.begin());
    const CodePoint* previous = first_index == 0 ? nullptr : &points[first_index - 1];
    const CodePoint* before_previous = first_index < 2 ? nullptr : &points[first_index - 2];
    const CodePoint* next = next_index == points.size() ? nullptr : &points[next_index];
    const CodePoint* after_next =
        next_index + 1 >= points.size() ? nullptr : &points[next_index + 1];

    if (previous && text::is_lexical_numeric_boundary(previous->value))
        return false;
    if (previous && text::is_numeric_separator(previous->value) && before_previous &&
        text::is_digit(before_previous->value))
        return false;
    if (previous && previous->value == '-' && before_previous &&
        text::is_lexical_numeric_boundary(before_previous->value))
        return false;
    bool suffix_consumed = false;
    for (auto point = last_digit + 1; point != after; ++point) {
        if (!text::is_digit(point->value)) {
            suffix_consumed = true;
            break;
        }
    }
    if (next && text::is_lexical_numeric_boundary(next->value) && !suffix_consumed)
        return false;
    if (next && text::is_numeric_separator(next->value) && after_next &&
        text::is_digit(after_next->value))
        return false;
    return true;
}

bool try_parse_long(std::string_view token, long long& value) {
    try {
        std::size_t consumed = 0;
        value = std::stoll(std::string(token), &consumed);
        return consumed == token.size() && value >= -999999999 && value <= 999999999;
    } catch (...) {
        return false;
    }
}
} // namespace tts_front::detail
