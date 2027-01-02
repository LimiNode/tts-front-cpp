#include "tts_front/core/numeric_scanner.hpp"
#include "tts_front/core/text/codepoint_classification.hpp"
#include "tts_front/core/utf8_document.hpp"
#include "tts_front/language/mixed_numeric.hpp"
#include "tts_front/language/russian.hpp"
#include "tts_front/language/russian/admission.hpp"
#include "tts_front/language/russian/formatters.hpp"
#include "tts_front/language/russian/numbers.hpp"
#include "tts_front/language/russian/patterns.hpp"
#include "tts_front/normalization/admission.hpp"

#include <algorithm>
#include <cctype>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tts_front::detail::russian {
namespace {

std::optional<std::size_t>
currency_suffix_end(std::string_view input, std::size_t start, MixedSearch) {
    const auto suffix = scan_ruble_suffix(input, start);
    if (!suffix)
        return std::nullopt;
    // New malformed ruble tails come from the same complete owner used
    // by the Russian prepass; do not emit a second range from a raw run.
    return suffix->core_end;
}

MixedQuantityPattern candidate_pattern() {
    return {",", {}, patterns().mixed_suffix, &currency_suffix_end};
}

MixedQuantityPattern malformed_pattern() {
    return {",", {}, patterns().malformed_suffix, &currency_suffix_end};
}

std::optional<std::string>
format(std::string_view candidate, const MappedText& context, std::size_t begin) {
    const auto amount = next_numeric_literal(candidate, 0, ",");
    if (amount && amount->begin == 0) {
        const auto suffix =
            scan_ruble_suffix(context.text, begin + skip_numeric_space(candidate, amount->end));
        if (suffix) {
            if (suffix->core_end != begin + candidate.size())
                return std::nullopt;
            long long integer = 0;
            const auto digits = amount->integer(candidate);
            const auto fraction = amount->fraction(candidate);
            if (!try_parse_long(digits, integer) || fraction.size() > 2)
                return std::nullopt;
            return ruble_amount(digits, integer, fraction, price_case(context, begin)) +
                   std::string(candidate.substr(suffix->edit_end - begin));
        }
    }
    const auto match = parse_mixed_quantity(candidate, candidate_pattern());
    if (!match)
        return std::nullopt;
    const auto& token = match->number;
    const auto number_text = token.integer(candidate);
    const auto fraction = token.fraction(candidate);
    long long integer = 0;
    if (!try_parse_long(number_text, integer) || fraction.size() > 2)
        return std::nullopt;
    const auto unit = measurement_unit(match->unit, integer, token.decimal());
    if (!token.decimal())
        return number_for_token(number_text, integer) + " " + unit;
    const auto prefix = integer == 0 && number_text.front() == '-' ? "минус " : "";
    return std::string(prefix) + decimal(integer, fraction) + " " + unit;
}

std::optional<std::string> format_number(std::string_view candidate,
                                         std::string_view noun,
                                         const MappedText& context,
                                         std::size_t begin) {
    if (const auto agreed = bounded_noun_number(candidate, noun, context, begin))
        return agreed;
    long long value = 0;
    if (!try_parse_long(candidate, value))
        return std::nullopt;
    return number_for_token(candidate, value);
}

std::vector<MixedCandidateMatch> scan_candidate_matches(std::string_view text) {
    return scan_mixed_quantities(text, candidate_pattern(), MixedSearch::Candidate);
}

std::vector<MixedCandidateMatch> scan_malformed_matches(const Utf8Document& document,
                                                        const SourceRangeIndex& owners) {
    const auto text = document.bytes;
    auto matches = scan_mixed_quantities(text, malformed_pattern(), MixedSearch::Malformed);
    AdmissionCursor cursor(document);
    for (auto& match : matches) {
        const auto begin = match.begin;
        auto& match_end = match.end;
        if (document.valid) {
            const auto point = codepoint_index_at_or_after(document, begin);
            const auto surface =
                scan_candidate_surface(document, point, CandidateSurfaceKind::Contextual, &cursor);
            if (surface.valid()) {
                const auto classified_end =
                    classify_genitive_surface(document, point, surface.has_combining).end;
                const auto continuation_begin = codepoint_index_at_or_after(document, match_end);
                const auto continuation_end =
                    scan_admission(
                        document, continuation_begin, CandidateSurfaceKind::Contextual, &cursor)
                        .end;
                if (continuation_end > continuation_begin)
                    match_end = std::max(match_end, classified_end);
            }
        }
        match.value = text.substr(begin, match_end - begin);
    }
    SourceRangeIndex complete_refusals;
    const auto currency = scan_unsupported_currency(document, owners, &complete_refusals);
    // A lexical proposal starting inside an opaque operand (for example
    // the final triple followed by a unit) is not another anchor. Merging
    // it first would expand a complete rejection before format validation.
    matches.erase(std::remove_if(matches.begin(),
                                 matches.end(),
                                 [&](const auto& match) {
                                     const auto owner =
                                         complete_refusals.first_overlap({match.begin, 1});
                                     return owner && owner->offset < match.begin;
                                 }),
                  matches.end());
    for (const auto& range : currency) {
        matches.push_back({range.offset,
                           range.offset + range.length,
                           text.substr(range.offset, range.length),
                           complete_refusals.overlaps(range)});
    }
    // The lexical matcher above cannot see combining marks. Scan every full
    // numeric start once so signs and dot/comma decimals receive the same
    // short-unit boundary as integer candidates.
    if (document.valid) {
        for (std::size_t point = 0; point < document.points.size(); ++point) {
            if (!is_numeric_surface_start(document, point))
                continue;
            const auto candidate =
                scan_candidate_surface(document, point, CandidateSurfaceKind::Contextual, &cursor);
            const auto range = scan_combining_suffix(document, candidate, false, &cursor);
            if (!range)
                continue;
            const auto range_end = range->offset + range->length;
            matches.push_back(
                {range->offset, range_end, text.substr(range->offset, range->length)});
        }
    }
    const auto supported = scan_candidate_matches(text);
    const auto terminal_dots = [&](const MixedCandidateMatch& malformed) {
        const auto candidate =
            std::lower_bound(supported.begin(),
                             supported.end(),
                             malformed.begin,
                             [](const MixedCandidateMatch& match, std::size_t begin) {
                                 return match.begin < begin;
                             });
        if (candidate == supported.end() || candidate->begin != malformed.begin ||
            candidate->end >= malformed.end)
            return false;
        const auto extra = text.substr(candidate->end, malformed.end - candidate->end);
        if (!std::all_of(extra.begin(), extra.end(), [](char c) { return c == '.'; }))
            return false;
        if (malformed.end == text.size())
            return true;
        const auto next = static_cast<unsigned char>(text[malformed.end]);
        return std::isspace(next) != 0 || std::ispunct(next) != 0;
    };
    matches.erase(std::remove_if(matches.begin(), matches.end(), terminal_dots), matches.end());
    // Lexical and typed scans may discover the same malformed surface from
    // different anchors (for example the currency tail and the full
    // combining-unit candidate).  Canonicalize overlaps before admission so
    // only the widest atomic span reaches the mixed pipeline.
    std::sort(matches.begin(), matches.end(), [](const auto& left, const auto& right) {
        if (left.begin != right.begin)
            return left.begin < right.begin;
        return left.end > right.end;
    });
    std::vector<MixedCandidateMatch> merged;
    for (const auto& match : matches) {
        if (!merged.empty() && match.begin < merged.back().end) {
            merged.back().complete_refusal =
                merged.back().complete_refusal || match.complete_refusal;
            merged.back().end = std::max(merged.back().end, match.end);
            merged.back().value =
                text.substr(merged.back().begin, merged.back().end - merged.back().begin);
        } else {
            merged.push_back(match);
        }
    }
    return merged;
}

} // namespace

const MixedLanguageRules& mixed_language_rules() {
    static const MixedLanguageRules rules{
        &scan_candidate_matches, &scan_malformed_matches, &format, &format_number};
    return rules;
}

} // namespace tts_front::detail::russian
