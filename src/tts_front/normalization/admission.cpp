#include "tts_front/core/edit_script.hpp"
#include "tts_front/core/numeric_scanner.hpp"
#include "tts_front/core/utf8_document.hpp"
#include "tts_front/normalization.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tts_front::detail {

namespace {
// Non-overlapping source edits are sorted by both begin and end. Include
// a proposal starting before this field if its right edge is still inside.
auto first_edit(const std::vector<SourceEdit>& edits, std::size_t begin) {
    return std::upper_bound(
        edits.begin(), edits.end(), begin, [](std::size_t offset, const SourceEdit& edit) {
            return offset < edit.end;
        });
}
} // namespace

TypedCandidates::TypedCandidates(Utf8Document input,
                                 SourceRangeIndex prior,
                                 const std::vector<SourceRange>& technical)
    : document(std::move(input)), prior_owners(prior), signed_colon_ranges(std::move(prior)) {
    for (const auto& range : technical)
        prior_owners.insert(range);
}

void TypedCandidates::build_groups(const std::vector<SourceRange>& technical_barriers,
                                   SurfaceClassifier classify) {
    for (const auto& range : signed_colon_ranges)
        grouping_barriers.insert(range);
    for (const auto& range : technical_barriers)
        grouping_barriers.insert(range);
    // A complete typed core starts a separate field even if the mixed
    // formatter must leave it literal. Rejections still veto edits in apply().
    decimals = DecimalGroupIndex(document, typed_cores, grouping_barriers, classify);
    auto fields = typed_cores;
    for (const auto& range : rejected)
        fields.insert(range);
    SourceRangeIndex malformed_groups;
    groups = scan_grouped_numeric_ranges(document, grouping_barriers, &malformed_groups, fields);
    // A language matcher may only see the last triple and its unit. Supply
    // the whole field to subsequent boundary queries, without widening the
    // formatter's permission or changing the range of an isolated rejection.
    for (const auto& core : typed_cores)
        if (malformed_groups.overlaps(core))
            rejected.insert(core);
    typed_cores.extend_overlaps(groups);
    // Drop speculative lookahead into an earlier field, but never let it
    // erase a confirmed refusal to its right. These retain their original
    // bounds independently of any merged proposals in rejected.
    rejected.discard_overlaps(signed_colon_ranges);
    for (const auto& range : complete_refusals)
        rejected.insert(range);
}

void TypedCandidates::reject_complete(SourceRange range) {
    rejected.insert(range);
    complete_refusals.insert(range);
}

void TypedCandidates::reject_mixed(SourceRange range,
                                   MixedRejection reason,
                                   bool complete_refusal) {
    mixed_reasons.emplace(range.offset, reason);
    if (complete_refusal)
        reject_complete(range);
    else
        rejected.insert(range);
}

void TypedCandidates::reject_marked(SourceRange range) {
    if (signed_colon_ranges.overlaps(range))
        return;
    if (rejected.overlaps(range)) {
        // A complete typed refusal can be the suffix of a single marked
        // compound. Preserve the earlier anchor without extending the
        // confirmed endpoint or absorbing a second, independent field.
        const auto suffix = complete_refusals.first_overlap(range);
        if (!suffix || suffix->offset <= range.offset ||
            suffix->offset + suffix->length != range.offset + range.length)
            return;
    }
    marked.insert(range);
    rejected.insert(range);
}

bool TypedCandidates::has_proposed_edit(SourceRange range) const {
    const auto edit = first_edit(replacements, range.offset);
    return edit != replacements.end() && edit->begin < range.offset + range.length;
}

void TypedCandidates::reject_local(SourceRange range, const char* message) {
    if (signed_colon_ranges.overlaps(range))
        return;
    if (!rejected.overlaps(range)) {
        const auto edit = first_edit(replacements, range.offset);
        if (edit != replacements.end() && edit->begin == range.offset &&
            edit->end >= range.offset + range.length)
            return;
        local_reasons.emplace(range.offset, message);
    }
    rejected.insert(range);
}

void TypedCandidates::apply(MappedText& text,
                            WarningSink& warnings,
                            ProtectedSpans& protected_spans) {
    // Reserve complete connected magnitudes before any technical or
    // mixed replacement can expose a shorter fragment of the same chain.
    for (const auto& range : decimals.connected_groups())
        rejected.insert(range);
    rejected.extend_overlaps(groups);
    // Partial overlaps join whole fields, never subtract a byte prefix
    // from a magnitude. The separated-field decision has already been
    // made by the scanner. Reconcile before accepting even one edit.
    for (const auto& owner : signed_colon_ranges)
        if (complete_refusals.overlaps(owner))
            rejected.insert(owner);
    auto colon = signed_colon_ranges.begin();
    std::vector<SourceEdit> edits;
    std::vector<SourceRange> marked_sources;
    std::vector<std::pair<SourceRange, const char*>> local;
    for (const auto& range : rejected) {
        const auto end = range.offset + range.length;
        if (overlaps_preserved_range(text, range.offset, end)) {
            if (!complete_refusals.overlaps(range))
                continue;
            while (colon != signed_colon_ranges.end() && colon->offset < range.offset)
                ++colon;
            while (colon != signed_colon_ranges.end() && colon->offset < end) {
                if (colon->offset != range.offset || colon->length != range.length)
                    warnings.replace_warning(
                        WarningCode::UnresolvedNumber,
                        text.source_range(colon->offset, colon->offset + colon->length),
                        unsupported_numeric_message,
                        text.source_range(range.offset, end));
                ++colon;
            }
            continue;
        }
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
            if (complete_refusals.overlaps(range))
                edits.push_back(
                    {range.offset,
                     end,
                     protected_spans.add(text.text, text.text.substr(range.offset, range.length))});
            continue;
        }
        const auto reason = local_reasons.find(range.offset);
        if (reason != local_reasons.end()) {
            local.emplace_back(text.source_range(range.offset, end), reason->second);
            continue;
        }
        const auto source = text.source_range(range.offset, end);
        if (marked.overlaps(range))
            marked_sources.push_back(source);
        else
            warnings.add(WarningCode::UnresolvedNumber, unsupported_numeric_message, source);
        edits.push_back(
            {range.offset,
             end,
             protected_spans.add(text.text, text.text.substr(range.offset, range.length))});
    }
    // Keep language diagnostics after typed diagnostics, but reserve all
    // their source bytes before accepting any edit.
    for (const auto& source : marked_sources)
        warnings.add(WarningCode::UnresolvedNumber, unsupported_numeric_message, source);
    for (const auto& entry : local)
        warnings.add(WarningCode::UnresolvedNumber, entry.second, entry.first);
    const auto accept = [&](SourceEdit& replacement) {
        if (!rejected.overlaps({replacement.begin, replacement.end - replacement.begin}) &&
            !overlaps_preserved_range(text, replacement.begin, replacement.end)) {
            edits.push_back(protected_spans.protect_reading(text, std::move(replacement)));
        }
    };
    for (auto& reading : contextual_readings) {
        const auto mixed = first_edit(replacements, reading.anchor);
        const SourceRange context{reading.anchor, reading.edit.end - reading.anchor};
        if ((mixed == replacements.end() || mixed->begin >= reading.edit.end) &&
            !rejected.overlaps(context) &&
            !overlaps_preserved_range(text, reading.anchor, reading.edit.end))
            accept(reading.edit);
    }
    for (auto& replacement : replacements)
        accept(replacement);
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
