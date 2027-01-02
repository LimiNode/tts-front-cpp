#include "tts_front/core/edit_script.hpp"
#include "tts_front/core/numeric_scanner.hpp"
#include "tts_front/core/text/codepoint_classification.hpp"
#include "tts_front/core/utf8.hpp"
#include "tts_front/core/utf8_document.hpp"
#include "tts_front/normalization.hpp"
#include "tts_front/technical/admission.hpp"
#include "tts_front/technical/patterns.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <regex>
#include <string>
#include <string_view>
#include <vector>

namespace tts_front::detail {
namespace {

bool overlaps(const std::vector<SourceRange>& ranges,
              std::size_t begin,
              std::size_t end,
              std::size_t& cursor) {
    while (cursor < ranges.size() && ranges[cursor].offset + ranges[cursor].length <= begin)
        ++cursor;
    return cursor < ranges.size() && ranges[cursor].offset < end;
}

bool is_local_segment_boundary(std::uint32_t value) {
    return value == '\n' || value == '\r' || text::is_ascii_punctuation(value);
}

struct CandidateRangeIndex {
    std::vector<SourceRange> ranges;

    bool overlaps(std::size_t begin, std::size_t end, std::size_t& cursor) const {
        while (cursor < ranges.size() && ranges[cursor].offset + ranges[cursor].length <= begin)
            ++cursor;
        return cursor < ranges.size() && ranges[cursor].offset < end;
    }
};

CandidateRangeIndex typed_candidate_ranges(const MixedLanguageRules& dominant,
                                           const MixedLanguageRules& foreign,
                                           std::string_view text) {
    CandidateRangeIndex index;
    const std::array<std::vector<MixedCandidateMatch>, 2> matches = {dominant.scan_candidates(text),
                                                                     foreign.scan_candidates(text)};
    std::array<std::size_t, 2> cursors{};
    const auto append = [&](SourceRange range) {
        if (range.length == 0)
            return;
        if (!index.ranges.empty() &&
            range.offset <= index.ranges.back().offset + index.ranges.back().length) {
            const auto end = std::max(index.ranges.back().offset + index.ranges.back().length,
                                      range.offset + range.length);
            index.ranges.back().length = end - index.ranges.back().offset;
        } else {
            index.ranges.push_back(range);
        }
    };
    for (;;) {
        std::size_t selected = matches.size();
        for (std::size_t stream = 0; stream < matches.size(); ++stream) {
            if (cursors[stream] == matches[stream].size())
                continue;
            if (selected == matches.size() ||
                matches[stream][cursors[stream]].begin < matches[selected][cursors[selected]].begin)
                selected = stream;
        }
        if (selected == matches.size())
            break;
        const auto& match = matches[selected][cursors[selected]++];
        append(SourceRange{match.begin, match.end - match.begin});
    }
    return index;
}

void collect_local_number_candidates(const MappedText& input,
                                     const MixedLanguageRules& dominant,
                                     const MixedLanguageRules& foreign,
                                     Language dominant_language,
                                     const TechnicalRangeIndex& technical_index,
                                     TypedCandidates& candidates) {
    const auto& document = candidates.document;
    const auto typed_ranges = typed_candidate_ranges(dominant, foreign, input.text);
    const auto formatter_for = [&](bool cyrillic) {
        if (dominant_language == Language::Russian)
            return cyrillic ? dominant.number_formatter : foreign.number_formatter;
        return cyrillic ? foreign.number_formatter : dominant.number_formatter;
    };
    std::size_t technical_cursor = 0;
    std::size_t typed_cursor = 0;
    std::size_t group_cursor = 0;
    AdmissionCursor cursor(document);
    for (std::size_t point = 0; point < document.points.size(); ++point) {
        if (!is_numeric_surface_start(document, point))
            continue;
        const auto boundary = numeric_left_boundary(document, point);
        if (boundary == NumericLeftBoundary::Embedded)
            continue;
        const auto candidate =
            scan_candidate_surface(document, point, CandidateSurfaceKind::Contextual, &cursor);
        if (!candidate.valid() || candidate.numeric.exponent != ExponentState::None ||
            candidate.numeric.end != candidate.numeric.digits_end)
            continue;
        const auto begin = document.points[point].offset;
        const auto core_end = document.span_from_codepoints(0, candidate.numeric.end).byte_end;
        // The signed core is one source edit; its first digit is not a second candidate.
        point = candidate.numeric.end - 1;
        // A typed match at either edge owns the whole magnitude. Check
        // that field before proposing local agreement for the last triple.
        const auto field = overlaps(candidates.groups, begin, core_end, group_cursor)
                               ? candidates.groups[group_cursor]
                               : SourceRange{begin, core_end - begin};
        if (overlaps(technical_index.ranges, begin, core_end, technical_cursor) ||
            typed_ranges.overlaps(field.offset, field.offset + field.length, typed_cursor) ||
            overlaps_preserved_range(input, begin, core_end) ||
            candidates.rejected.overlaps({begin, core_end - begin}))
            continue;
        auto word_begin = candidate.numeric.end;
        while (word_begin < document.points.size() &&
               text::is_horizontal_space(document.points[word_begin].value))
            ++word_begin;
        if (word_begin >= document.points.size() ||
            !text::is_letter(document.points[word_begin].value))
            continue;
        bool has_cyrillic = false;
        bool has_latin = false;
        auto word_end = word_begin;
        while (word_end < document.points.size() &&
               (text::is_letter(document.points[word_end].value) ||
                text::is_combining_mark(document.points[word_end].value))) {
            has_cyrillic = has_cyrillic || text::is_cyrillic(document.points[word_end].value);
            has_latin = has_latin || text::is_latin(document.points[word_end].value);
            ++word_end;
        }
        if (has_cyrillic == has_latin)
            continue;
        const auto word_begin_byte = document.points[word_begin].offset;
        const auto word_end_byte = document.span_from_codepoints(0, word_end).byte_end;
        if (overlaps(technical_index.ranges, word_begin_byte, word_end_byte, technical_cursor))
            continue;
        const auto word = input.text.substr(word_begin_byte, word_end_byte - word_begin_byte);
        if (technical::has_known_identifier_prefix(word))
            continue;
        const auto formatter = formatter_for(has_cyrillic);
        if (formatter == nullptr)
            continue;
        const auto admission =
            scan_admission(document, word_end, CandidateSurfaceKind::Contextual, &cursor);
        if (admission.extended()) {
            const auto finish = document.span_from_codepoints(0, admission.end).byte_end;
            candidates.reject_mixed({begin, finish - begin}, MixedRejection::Candidate);
            continue;
        }
        // A connected number can expose an unsupported continuation above.
        // Leave its reading to the owner of the enclosing numeric surface.
        if (boundary != NumericLeftBoundary::Independent)
            continue;
        const auto token = input.text.substr(begin, core_end - begin);
        // Currency ownership belongs to the typed path, not noun agreement.
        const auto noun =
            is_independent_cardinal_candidate(document, candidate) &&
                    scan_currency_prefix_begin(document, candidate.begin) == candidate.begin
                ? std::string_view(word)
                : std::string_view{};
        const auto replacement = formatter(token, noun, input, begin);
        if (replacement && *replacement != input.text.substr(begin, core_end - begin))
            candidates.replacements.push_back({begin, core_end, *replacement});
    }
}

// Reconcile both sides of a grouped surface. A typed rejection that
// intersects it owns the whole group. Otherwise defer competing partial
// edits to the structural pass, which owns the suffix and diagnostic.
void reconcile_mixed_groups(TypedCandidates& candidates,
                            const TechnicalRangeIndex& technical,
                            const bool use_typed_boundaries) {
    auto& edits = candidates.replacements;
    if (edits.empty() && candidates.rejected.begin() == candidates.rejected.end())
        return;
    const auto& document = candidates.document;
    NumericScanCursor numeric(document);
    AdmissionCursor contextual(document);
    SourceRangeIndex fields;
    if (use_typed_boundaries) {
        fields = candidates.rejected;
        for (const auto& range : candidates.typed_cores)
            fields.insert(range);
    }
    std::vector<SourceRange> groups;
    std::size_t technical_cursor = 0;
    for (std::size_t start = 0; start < document.points.size();) {
        const auto begin = document.points[start].offset;
        if (!is_numeric_surface_start(document, start) ||
            candidates.grouping_barriers.overlaps({begin, 1})) {
            ++start;
            continue;
        }
        const auto surface = scan_numeric_structure(
            document, start, numeric, contextual, use_typed_boundaries ? &fields : nullptr);
        if (!surface) {
            ++start;
            continue;
        }
        start = surface->end_index;
        if (!surface->grouped_seen && !surface->phone)
            continue;
        const auto span = document.span_from_codepoints(surface->prefix_begin, start);
        const SourceRange range{span.byte_begin, span.byte_end - span.byte_begin};
        if (candidates.grouping_barriers.overlaps(range))
            continue;
        // A connected operand is indivisible even if a typed pass already
        // claimed its head. For a plain group only recover an exposed head:
        // structural lookahead must not bridge two independent owners.
        if (surface->grouped_seen &&
            (surface->grouped_operand || !candidates.rejected.overlaps({begin, 1})) &&
            candidates.rejected.overlaps(range))
            candidates.rejected.insert(range);
        // A lexical identifier (e.g. #12) may be a reachable continuation,
        // but cannot itself head an independent grouped reading.
        if (overlaps(technical.ranges, begin, begin + 1, technical_cursor))
            continue;
        if (surface->phone || surface->malformed_compound || surface->nonbreaking_grouped ||
            surface->malformed_grouped)
            groups.push_back(range);
    }
    std::size_t cursor = 0;
    edits.erase(std::remove_if(edits.begin(),
                               edits.end(),
                               [&](const SourceEdit& edit) {
                                   if (!overlaps(groups, edit.begin, edit.end, cursor))
                                       return false;
                                   const auto& group = groups[cursor];
                                   return group.offset < edit.begin ||
                                          edit.end < group.offset + group.length;
                               }),
                edits.end());
}

void collect_candidates(const MappedText& input,
                        TypedCandidates& candidates,
                        const MixedLanguageRules& rules,
                        const TechnicalRangeIndex& technical_index) {
    const auto& document = candidates.document;
    const auto& groups = candidates.groups;
    std::size_t technical_cursor = 0;
    std::size_t group_cursor = 0;
    for (const auto& match : rules.scan_candidates(input.text)) {
        // A foreign formatter must accept the whole grouped token, not
        // just its final triple. Otherwise leave it to the rejection path.
        auto begin = match.begin;
        const auto finish = match.end;
        const bool grouped = overlaps(groups, begin, finish, group_cursor);
        if (grouped)
            begin = std::min(begin, groups[group_cursor].offset);
        const bool technical_overlap =
            overlaps(technical_index.ranges, begin, finish, technical_cursor);
        const bool candidate_inside_technical =
            technical_overlap && technical_index.ranges[technical_cursor].offset <= begin;
        if (candidate_inside_technical || overlaps_preserved_range(input, begin, finish) ||
            candidates.rejected.overlaps({begin, finish - begin}))
            continue;
        // A prefix-only match cannot speak the head of a magnitude.
        // Leave the entire field to the structural and decimal owners.
        if (grouped && finish < groups[group_cursor].offset + groups[group_cursor].length)
            continue;
        // A recognized mixed-language core is not independently formatable
        // when the shared admission scanner sees an attached/spaced tail.
        // The malformed pass has already proposed the complete range;
        // leave this core byte-identical instead of rewriting its head.
        const auto continuation_begin = codepoint_index_at_or_after(document, finish);
        if (!scan_admission(document, continuation_begin, CandidateSurfaceKind::Contextual)
                 .complete())
            continue;
        if (candidates.decimals.contains(begin)) {
            candidates.reject_mixed({begin, finish - begin}, MixedRejection::Unparsed);
            continue;
        }
        const auto replacement =
            rules.formatter(document.bytes.substr(begin, finish - begin), input, begin);
        if (!replacement) {
            candidates.reject_mixed({begin, finish - begin}, MixedRejection::Unparsed);
            continue;
        }
        if (*replacement != input.text.substr(begin, finish - begin))
            candidates.replacements.push_back({begin, finish, *replacement});
    }
}

void collect_malformed_candidates(const MappedText& input,
                                  TypedCandidates& candidates,
                                  const MixedLanguageRules& rules,
                                  const TechnicalRangeIndex& technical_index,
                                  std::vector<SourceRange>& technical_tails) {
    const auto& document = candidates.document;
    std::size_t technical_cursor = 0;
    AdmissionCursor cursor(document);
    for (const auto& match : rules.scan_malformed(document, candidates.prior_owners)) {
        auto begin = match.begin;
        const auto finish = match.end;
        const bool technical_overlap =
            overlaps(technical_index.ranges, begin, finish, technical_cursor);
        const bool candidate_inside_technical =
            technical_overlap && technical_index.ranges[technical_cursor].offset <= begin;
        if (overlaps_preserved_range(input, begin, finish))
            continue;
        const auto core = document.span_from_bytes(begin, finish);
        const auto admission =
            scan_admission(document, core, CandidateSurfaceKind::Contextual, &cursor);
        const auto span = document.span_from_codepoints(admission.begin, admission.end);
        if (admission.complete() && span.byte_end == finish &&
            !cursor.has_combining(core.codepoint_begin, admission.end) &&
            rules.formatter(match.value, input, begin))
            continue;
        const SourceRange range{span.byte_begin, span.byte_end - span.byte_begin};
        if (candidate_inside_technical)
            technical_tails.push_back(range);
        else {
            // Retain the first language's reason for identical anchors.
            candidates.reject_mixed(range,
                                    admission.fragment ? MixedRejection::Boundary
                                                       : MixedRejection::Candidate,
                                    match.complete_refusal);
        }
    }
}

} // namespace

TechnicalRangeIndex build_technical_range_index(const Utf8Document& document) {
    TechnicalRangeIndex index;
    index.ranges = technical::scan_protected_ranges(document, &index.admission_barriers);
    return index;
}

LocalLanguageOwnerIndex
build_local_language_owner_index(const Utf8Document& document,
                                 const TechnicalRangeIndex& technical_index) {
    LocalLanguageOwnerIndex index;
    if (!document.valid)
        return index;

    index.segment_starts.push_back(0);
    std::size_t technical_cursor = 0;
    std::size_t segment = 0;
    std::size_t run_begin = 0;
    std::size_t run_end = 0;
    bool run_has_cyrillic = false;
    bool run_has_latin = false;

    const auto finish_run = [&] {
        if (run_begin == run_end)
            return;
        std::optional<Language> language;
        if (run_has_cyrillic != run_has_latin)
            language = run_has_cyrillic ? Language::Russian : Language::English;
        if (language)
            index.runs.push_back({run_begin, run_end, segment, language});
        run_begin = 0;
        run_end = 0;
        run_has_cyrillic = false;
        run_has_latin = false;
    };

    for (const auto& point : document.points) {
        while (technical_cursor < technical_index.ranges.size() &&
               technical_index.ranges[technical_cursor].offset +
                       technical_index.ranges[technical_cursor].length <=
                   point.offset)
            ++technical_cursor;
        const bool protected_point =
            technical_cursor < technical_index.ranges.size() &&
            technical_index.ranges[technical_cursor].offset <= point.offset;
        if (protected_point) {
            finish_run();
            continue;
        }
        if (is_local_segment_boundary(point.value)) {
            finish_run();
            ++segment;
            index.segment_starts.push_back(point.offset + point.length);
            continue;
        }
        if (!text::is_letter(point.value) && !text::is_combining_mark(point.value)) {
            finish_run();
            continue;
        }
        if (run_begin == run_end)
            run_begin = point.offset;
        run_end = point.offset + point.length;
        run_has_cyrillic = run_has_cyrillic || text::is_cyrillic(point.value);
        run_has_latin = run_has_latin || text::is_latin(point.value);
    }
    finish_run();
    return index;
}

Language detect_mixed_language(const Utf8Document& document,
                               bool& has_cyrillic,
                               bool& has_latin,
                               const TechnicalRangeIndex& technical_index) {
    std::size_t cyrillic_count = 0;
    std::size_t latin_count = 0;
    std::size_t cursor = 0;
    for (const auto& point : document.points) {
        while (cursor < technical_index.ranges.size() &&
               technical_index.ranges[cursor].offset + technical_index.ranges[cursor].length <=
                   point.offset)
            ++cursor;
        if (cursor < technical_index.ranges.size() &&
            technical_index.ranges[cursor].offset <= point.offset)
            continue;
        cyrillic_count += text::is_cyrillic(point.value) ? 1 : 0;
        latin_count += text::is_latin(point.value) ? 1 : 0;
    }
    has_cyrillic = cyrillic_count != 0;
    has_latin = latin_count != 0;
    if (has_cyrillic && has_latin && cyrillic_count >= latin_count)
        return Language::Russian;
    return has_cyrillic && !has_latin ? Language::Russian : Language::English;
}

std::optional<Language> detect_local_language(std::size_t begin,
                                              std::size_t end,
                                              const LocalLanguageOwnerIndex& owner_index) {
    if (owner_index.runs.empty() || owner_index.segment_starts.empty())
        return std::nullopt;
    const auto segment_it = std::upper_bound(
        owner_index.segment_starts.begin(), owner_index.segment_starts.end(), begin);
    const auto segment =
        static_cast<std::size_t>(std::distance(owner_index.segment_starts.begin(), segment_it) - 1);
    const auto first_right =
        std::lower_bound(owner_index.runs.begin(),
                         owner_index.runs.end(),
                         end,
                         [](const auto& run, std::size_t value) { return run.begin < value; });
    const auto first_at_begin =
        std::lower_bound(owner_index.runs.begin(),
                         owner_index.runs.end(),
                         begin,
                         [](const auto& run, std::size_t value) { return run.begin < value; });

    const LocalLanguageRun* left = nullptr;
    if (first_at_begin != owner_index.runs.begin()) {
        const auto& candidate = *std::prev(first_at_begin);
        if (candidate.end <= begin && candidate.segment == segment)
            left = &candidate;
    }
    const LocalLanguageRun* right = nullptr;
    if (first_right != owner_index.runs.end() && first_right->segment == segment)
        right = &*first_right;

    if (!left && !right)
        return std::nullopt;
    if (!left)
        return right->language;
    if (!right)
        return left->language;
    const auto left_distance = begin - left->end;
    const auto right_distance = right->begin - end;
    if (left_distance < right_distance)
        return left->language;
    if (right_distance < left_distance)
        return right->language;
    // Equal-distance ties retain the left owner for compatibility with the
    // previous segment rule; only the distance ordering is changed.
    return left->language;
}

void collect_mixed_rejections(const MappedText& text,
                              TypedCandidates& candidates,
                              const MixedLanguageRules& dominant,
                              const MixedLanguageRules& foreign,
                              const TechnicalRangeIndex& technical_index) {
    std::vector<SourceRange> technical_tails;
    collect_malformed_candidates(text, candidates, dominant, technical_index, technical_tails);
    collect_malformed_candidates(text, candidates, foreign, technical_index, technical_tails);
    candidates.rejected.extend_overlaps(technical_tails);
}

void collect_mixed_replacements(const MappedText& text,
                                TypedCandidates& candidates,
                                const MixedLanguageRules& dominant,
                                const MixedLanguageRules& foreign,
                                Language dominant_language,
                                bool enable_local_ownership,
                                const TechnicalRangeIndex& technical_index) {
    candidates.rejected.extend_overlaps(candidates.groups);
    if (enable_local_ownership)
        collect_local_number_candidates(
            text, dominant, foreign, dominant_language, technical_index, candidates);
    collect_candidates(text, candidates, foreign, technical_index);
    std::sort(candidates.replacements.begin(),
              candidates.replacements.end(),
              [](const SourceEdit& a, const SourceEdit& b) { return a.begin < b.begin; });
    reconcile_mixed_groups(candidates, technical_index, dominant_language == Language::Russian);
}

} // namespace tts_front::detail
