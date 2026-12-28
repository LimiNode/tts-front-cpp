#include "tts_front/core/edit_script.hpp"
#include "tts_front/core/numeric_scanner.hpp"
#include "tts_front/core/utf8_document.hpp"
#include "tts_front/normalization.hpp"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tts_front::detail {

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
