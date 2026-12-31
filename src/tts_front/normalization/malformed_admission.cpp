#include "tts_front/core/numeric_scanner.hpp"
#include "tts_front/core/text/codepoint_classification.hpp"
#include "tts_front/core/utf8.hpp"
#include "tts_front/core/utf8_document.hpp"
#include "tts_front/normalization.hpp"
#include "tts_front/normalization/admission.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tts_front::detail {

namespace {

struct PreservationFacts {
    bool embedded = false;
    bool attached_lexical_suffix = false;
    bool comma_group_followed_by_word = false;
    bool supported_comma_group = false;
    bool unsupported_numeric_connector = false;
    bool invalid_percent = false;
    bool malformed_comma_group = false;
    bool currency_prefix = false;
    bool invalid_currency_prefix = false;
    bool supported_dotted_date = false;
    bool valid_currency_group_surface = false;
    bool already_preserved = false;
};

bool requires_preservation(const NumericStructure& analysis, const PreservationFacts& facts) {
    const bool malformed_surface =
        analysis.separators >= 2 || facts.embedded || facts.attached_lexical_suffix ||
        (facts.comma_group_followed_by_word && !facts.supported_comma_group) ||
        facts.unsupported_numeric_connector || facts.invalid_percent ||
        facts.malformed_comma_group || analysis.malformed_grouped || analysis.nonbreaking_grouped ||
        analysis.malformed_compound || (facts.currency_prefix && facts.invalid_currency_prefix);
    const bool supported_dotted_date = facts.supported_dotted_date && !facts.embedded;
    const bool supported_comma_group =
        facts.supported_comma_group && !facts.embedded && !facts.attached_lexical_suffix &&
        !(facts.currency_prefix && analysis.has_percent) && !analysis.malformed_compound &&
        facts.valid_currency_group_surface;
    return malformed_surface && !supported_dotted_date && !supported_comma_group &&
           !facts.already_preserved;
}

} // namespace

bool valid_date(int day, int month, int year) {
    if (month < 1 || month > 12 || day < 1)
        return false;
    static const int days[] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int limit = days[month];
    if (month == 2 && (year % 400 == 0 || (year % 4 == 0 && year % 100 != 0)))
        limit = 29;
    return day <= limit;
}

namespace {

std::vector<SourceEdit> numeric_candidate_edits(const MappedText& text,
                                                const Utf8Document& source_document,
                                                WarningSink& warnings,
                                                ProtectedSpans& protected_spans,
                                                const AdmissionRules& rules,
                                                const std::vector<SourceRange>* technical_ranges,
                                                SourceRangeIndex* signed_colon_ranges = nullptr,
                                                const NumericOwnership* ownership = nullptr) {
    if (!source_document.valid)
        return {};
    std::optional<Utf8Document> masked;
    if (technical_ranges && !technical_ranges->empty()) {
        auto& surface = masked.emplace(source_document);
        // Opaque classification barriers keep scanner endpoints outside
        // technical ranges without changing original bytes or source offsets.
        std::size_t point = 0;
        for (const auto& range : *technical_ranges) {
            while (point < surface.points.size() && surface.points[point].offset < range.offset)
                ++point;
            while (point < surface.points.size() &&
                   surface.points[point].offset < range.offset + range.length)
                surface.points[point++].value = 0;
        }
    }
    const auto& document = masked ? *masked : source_document;
    const auto& points = document.points;
    auto fields = ownership ? text.project_visible_ranges(ownership->fields) : SourceRangeIndex{};
    if (ownership && text.preserved_ranges)
        for (const auto& range : text.project_visible_ranges(*text.preserved_ranges))
            fields.insert(range);
    const auto measurements = ownership
                                  ? text.project_visible_ranges(ownership->pending_measurements)
                                  : SourceRangeIndex{};
    std::vector<SourceEdit> edits;
    // Protected spans are emitted as well-formed control-byte markers. Carry
    // one forward state instead of searching backwards through the text for
    // every codepoint; this keeps the candidate admission pass linear.
    bool inside_marker = false;
    SignedColonOwnerCursor colon_owner;
    NumericScanCursor numeric(document);
    AdmissionCursor contextual(document);
    for (std::size_t index = 0; index < points.size();) {
        if (points[index].value == 0x01) {
            inside_marker = true;
            ++index;
            continue;
        }
        if (inside_marker) {
            if (points[index].value == 0x02)
                inside_marker = false;
            ++index;
            continue;
        }
        if (overlaps_preserved_range(text, points[index].offset, points[index].offset + 1)) {
            ++index;
            continue;
        }
        const auto numeric_start = is_numeric_surface_start(document, index);
        if (technical_ranges && !numeric_start) {
            ++index;
            continue;
        }
        const auto signed_colon_prefix =
            numeric_start ? scan_signed_colon_prefix(document, index, &colon_owner) : std::nullopt;
        if (technical_ranges && !signed_colon_prefix) {
            ++index;
            continue;
        }
        const auto begin = points[index].offset;
        // Signed-colon candidates use the shared typed endpoint before the
        // broader malformed-structure analysis. That analysis intentionally
        // admits punctuation for other numeric forms, but would absorb an
        // independent sentence (`-2; 3`, `-2 — текст`) here.
        if (signed_colon_prefix) {
            const auto candidate_surface =
                scan_candidate_surface(document, index, CandidateSurfaceKind::SignedColon);
            const auto full_end =
                scan_admission(document, candidate_surface, CandidateSurfaceKind::SignedColon).end;
            const auto span = document.span_from_codepoints(*signed_colon_prefix, full_end);
            if (signed_colon_ranges)
                signed_colon_ranges->insert({span.byte_begin, span.byte_end - span.byte_begin});
            warnings.add(WarningCode::UnresolvedNumber,
                         "Unsupported signed numeric candidate after colon",
                         text.source_range(span.byte_begin, span.byte_end));
            index = full_end;
            if (technical_ranges) {
                if (const auto tail = scan_signed_colon_grouped_remainder(
                        document, candidate_surface, full_end)) {
                    const auto suffix =
                        document.span_from_codepoints(tail->surface_begin, tail->end);
                    if (!overlaps_preserved_range(text, suffix.byte_begin, suffix.byte_end)) {
                        if (signed_colon_ranges)
                            signed_colon_ranges->insert(
                                {suffix.byte_begin, suffix.byte_end - suffix.byte_begin});
                        warnings.add(WarningCode::UnresolvedNumber,
                                     unsupported_numeric_message,
                                     text.source_range(suffix.byte_begin, suffix.byte_end));
                        index = tail->end;
                    }
                }
            }
            continue;
        }

        auto structure_scan = scan_numeric_structure(
            document, index, numeric, contextual, ownership ? &fields : nullptr);
        if (!structure_scan) {
            ++index;
            continue;
        }
        auto& analysis = *structure_scan;
        const auto candidate_structure_at = [&](const std::size_t end_index) {
            CandidateStructure structure;
            structure.separators = analysis.separators;
            structure.attached_lexical_suffix =
                analysis.separators != 0 && end_index < points.size() &&
                text::is_lexical_numeric_boundary(points[end_index].value);
            structure.has_dotted_decimal = analysis.dotted_decimal;
            structure.has_percent = analysis.has_percent;
            return structure;
        };
        const auto classify_candidate_at = [&](const std::size_t end_index) {
            if (rules.classify_candidate == nullptr)
                return CandidateValidity{};
            const auto byte_end = end_index == 0
                                      ? begin
                                      : points[end_index - 1].offset + points[end_index - 1].length;
            const auto structure = candidate_structure_at(end_index);
            return rules.classify_candidate(text.text.substr(begin, byte_end - begin), structure);
        };
        const auto provisional_validity = analysis.dotted_decimal && analysis.has_percent
                                              ? classify_candidate_at(analysis.end_index)
                                              : CandidateValidity{};
        const bool malformed_dotted_percentage =
            provisional_validity.state == CandidateValidityState::Malformed &&
            provisional_validity.surface == CandidateSurfaceClass::DottedPercentage;
        const auto suffix = scan_numeric_postfix(document, analysis, malformed_dotted_percentage);
        bool known_stem = false;
        bool valid_surface = false;
        if (suffix.byte_begin != suffix.byte_end && rules.classify_surface) {
            const auto unit =
                document.bytes.substr(suffix.byte_begin, suffix.byte_end - suffix.byte_begin);
            rules.classify_surface(
                unit, document, suffix.codepoint_begin, known_stem, valid_surface);
        }
        finish_numeric_structure(
            document, analysis, suffix, known_stem, valid_surface, ownership ? &fields : nullptr);
        auto end = document.span_from_codepoints(index, analysis.end_index).byte_end;
        const auto candidate = document.bytes.substr(begin, end - begin);
        const auto currency_prefix_begin = analysis.prefix_begin;
        const auto currency_symbol = analysis.currency_symbol;
        const bool currency_prefix = currency_prefix_begin != index;
        const bool signed_currency_prefix = analysis.signed_currency;
        const auto currency_probe = currency_prefix ? currency_symbol + 1 : index;
        const auto candidate_structure = candidate_structure_at(analysis.end_index);
        const auto candidate_validity =
            rules.classify_candidate != nullptr
                ? rules.classify_candidate(candidate, candidate_structure)
                : CandidateValidity{};
        const bool supported_comma_group =
            candidate_validity.state == CandidateValidityState::Supported &&
            candidate_validity.surface == CandidateSurfaceClass::CommaGrouped;
        const bool valid_currency_group_surface =
            !currency_prefix ||
            (!signed_currency_prefix && currency_probe == index && points[index].value != '+' &&
             points[index].value != '-' && points[currency_symbol].value == '$');
        const bool malformed_comma_group =
            candidate_validity.state == CandidateValidityState::Malformed &&
            candidate_validity.surface == CandidateSurfaceClass::CommaGrouped;
        const auto digit_count = static_cast<std::size_t>(std::count_if(
            candidate.begin(), candidate.end(), [](unsigned char c) { return text::is_digit(c); }));
        if (digit_count > 9)
            analysis.malformed_compound = true;
        const bool invalid_percent =
            analysis.has_percent &&
            (analysis.percent_attached_to_numeric ||
             (analysis.end_index < points.size() &&
              text::is_lexical_numeric_boundary(points[analysis.end_index].value)));
        const bool comma_group_followed_by_word = [&] {
            const auto comma = candidate.find(',');
            if (comma == std::string::npos || candidate.find('.', comma + 1) != std::string::npos ||
                candidate.find(':', comma + 1) != std::string::npos ||
                candidate.size() - comma - 1 != 3)
                return false;
            auto tail_index = analysis.end_index;
            while (tail_index < points.size() &&
                   (text::is_group_space(points[tail_index].value) ||
                    points[tail_index].value == '\n' || points[tail_index].value == '\r'))
                ++tail_index;
            if (tail_index == points.size())
                return false;
            return protected_spans.word_at(text, points[tail_index]);
        }();
        const bool supported_dotted_date =
            candidate_validity.state == CandidateValidityState::Supported &&
            candidate_validity.surface == CandidateSurfaceClass::DottedDate;
        const auto hyphen_search_start = candidate.size() > 0 && candidate.front() == '-' ? 1 : 0;
        const bool unsupported_numeric_connector =
            analysis.phone || candidate.find('+') != std::string::npos ||
            candidate.find('=') != std::string::npos ||
            candidate.find('-', hyphen_search_start) != std::string::npos ||
            candidate.find('/') != std::string::npos || analysis.has_range_connector ||
            analysis.has_unsupported_numeric_connector;
        const auto protected_begin = currency_prefix ? points[currency_prefix_begin].offset : begin;
        const auto measurement =
            measurements.first_overlap({protected_begin, end - protected_begin});
        if (measurement && measurement->offset + measurement->length > end) {
            end = measurement->offset + measurement->length;
            analysis.end_index = codepoint_index_at_or_after(document, end);
        }
        const bool already_preserved = [&] {
            if (text.preserved_ranges == nullptr)
                return false;
            const auto source = text.source_range(protected_begin, end);
            return text.preserved_ranges->overlaps(source);
        }();
        const bool invalid_currency_prefix =
            analysis.has_percent || currency_probe < index || points[index].value == '+' ||
            points[index].value == '-' || points[currency_symbol].value != '$' ||
            signed_currency_prefix;
        PreservationFacts preservation;
        preservation.embedded = analysis.embedded;
        preservation.attached_lexical_suffix = candidate_structure.attached_lexical_suffix;
        preservation.comma_group_followed_by_word = comma_group_followed_by_word;
        preservation.supported_comma_group = supported_comma_group;
        preservation.unsupported_numeric_connector = unsupported_numeric_connector;
        preservation.invalid_percent = invalid_percent;
        preservation.malformed_comma_group = malformed_comma_group;
        preservation.currency_prefix = currency_prefix;
        preservation.invalid_currency_prefix = invalid_currency_prefix;
        preservation.supported_dotted_date = supported_dotted_date;
        preservation.valid_currency_group_surface = valid_currency_group_surface;
        preservation.already_preserved = already_preserved;
        if (!already_preserved && measurement && measurement->offset == protected_begin &&
            measurement->offset + measurement->length == end) {
            warnings.add(WarningCode::UnresolvedNumber,
                         "Unable to parse Russian measurement",
                         text.source_range(protected_begin, end));
        } else if (requires_preservation(analysis, preservation) ||
                   (!already_preserved && measurement)) {
            NumericCandidate candidate{
                document.span_from_bytes(protected_begin, end),
                currency_prefix ? NumericCandidateKind::Currency
                                : (analysis.malformed_grouped || analysis.malformed_compound
                                       ? NumericCandidateKind::Grouped
                                       : NumericCandidateKind::Numeric),
                true,
                analysis.embedded,
                analysis.has_percent};
            add_protected_candidate(text, candidate, warnings, protected_spans, edits);
        }
        index = analysis.end_index;
    }
    return edits;
}

} // namespace

void protect_signed_colon_candidates(const MappedText& text,
                                     const Utf8Document& document,
                                     WarningSink& warnings,
                                     const std::vector<SourceRange>& technical_ranges,
                                     SourceRangeIndex* admitted_ranges) {
    ProtectedSpans unused;
    // This pass only records warnings and ownership. Its technical mask
    // modifies the copied point values, never the document used for typing.
    numeric_candidate_edits(
        text, document, warnings, unused, {}, &technical_ranges, admitted_ranges);
}

MappedText protect_malformed_numeric_candidates(MappedText text,
                                                WarningSink& warnings,
                                                ProtectedSpans& protected_spans,
                                                const AdmissionRules& rules,
                                                const NumericOwnership* ownership) {
    auto edits = numeric_candidate_edits(text,
                                         Utf8Document(text.text),
                                         warnings,
                                         protected_spans,
                                         rules,
                                         nullptr,
                                         nullptr,
                                         ownership);
    if (edits.empty())
        return text;
    return apply_source_edits(text, std::move(edits));
}

} // namespace tts_front::detail
