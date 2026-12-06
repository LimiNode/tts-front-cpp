#include "tts_front/core/edit_script.hpp"
#include "tts_front/core/numeric_scanner.hpp"
#include "tts_front/core/text/codepoint_classification.hpp"
#include "tts_front/core/utf8_document.hpp"
#include "tts_front/language/russian.hpp"
#include "tts_front/language/russian/patterns.hpp"

#include <algorithm>
#include <array>
#include <regex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tts_front::detail::russian {
namespace {

std::size_t decimal_number_end(const Utf8Document& document, const NumericSurface& numeric) {
    auto end = numeric.digits_end;
    if (end < document.points.size() &&
        (document.points[end].value == '.' || document.points[end].value == ',')) {
        const auto fraction = end + 1;
        if (fraction < document.points.size() && text::is_digit(document.points[fraction].value)) {
            end = fraction + 1;
            while (end < document.points.size() && text::is_digit(document.points[end].value))
                ++end;
        }
    }
    return end;
}

void classify_surface(std::string_view unit,
                      const Utf8Document& document,
                      const std::size_t unit_begin,
                      bool& known_stem,
                      bool& valid_surface) {
    const auto starts_with = [unit](std::string_view prefix) {
        return unit.size() >= prefix.size() && unit.compare(0, prefix.size(), prefix) == 0;
    };
    static constexpr std::array<std::string_view, 30> surfaces = {
        "руб",       "руб.",       "рубль",      "рубля",       "рублей",     "кг",
        "kg",        "килограмм",  "килограмма", "килограммов", "км",         "километр",
        "километра", "километров", "см",         "сантиметр",   "сантиметра", "сантиметров",
        "мм",        "миллиметр",  "миллиметра", "миллиметров", "ГБ",         "МБ",
        "м",         "метр",       "метра",      "метров",      "GB",         "MB"};
    const auto has_combining_suffix = [unit, &document, unit_begin](const std::size_t byte_offset) {
        if (unit_begin >= document.points.size())
            return false;
        const auto absolute_offset = document.points[unit_begin].offset + byte_offset;
        auto point = codepoint_index_at_or_after(document, absolute_offset);
        if (point >= document.points.size() || document.points[point].offset != absolute_offset ||
            !text::is_combining_mark(document.points[point].value))
            return false;
        // A mark after a known unit stem is malformed only when it terminates
        // the surface or continues into a non-Cyrillic tail.  In a decomposed
        // ordinary word (`руб́ежей`, `метр́ов`) the next Cyrillic letter proves
        // that the prefix is lexical rather than a unit/currency surface.
        while (point < document.points.size() &&
               text::is_combining_mark(document.points[point].value))
            ++point;
        return point == document.points.size() || !text::is_cyrillic(document.points[point].value);
    };
    for (const auto surface : surfaces) {
        if (unit == surface) {
            valid_surface = true;
            known_stem = true;
        } else if (starts_with(surface)) {
            // Attached technical tails are ASCII (`kgfoo`, `руб.foo`). A
            // Cyrillic continuation belongs to an ordinary Russian word such
            // as `рубежей`, not to the unit/currency catalog.
            const auto continuation = static_cast<unsigned char>(unit[surface.size()]);
            const auto combining_tail = has_combining_suffix(surface.size());
            if (surface != "м" || combining_tail)
                known_stem = known_stem || continuation < 0x80 || combining_tail;
        }
    }
}

CandidateValidity classify_candidate(std::string_view candidate,
                                     const CandidateStructure& structure) {
    if (structure.has_dotted_decimal && structure.has_percent)
        return {CandidateValidityState::Malformed, CandidateSurfaceClass::DottedPercentage};
    if (structure.separators != 2)
        return {CandidateValidityState::NotApplicable, CandidateSurfaceClass::Unknown};
    const auto first_dot = candidate.find('.');
    const auto second_dot = candidate.find('.', first_dot + 1);
    if (first_dot == std::string_view::npos || second_dot == std::string_view::npos ||
        candidate.find('.', second_dot + 1) != std::string_view::npos)
        return {CandidateValidityState::NotApplicable, CandidateSurfaceClass::Unknown};

    long long day = 0, month = 0, year = 0;
    const auto day_token = candidate.substr(0, first_dot);
    const auto month_token = candidate.substr(first_dot + 1, second_dot - first_dot - 1);
    const auto year_token = candidate.substr(second_dot + 1);
    const bool valid =
        try_parse_long(day_token, day) && try_parse_long(month_token, month) &&
        try_parse_long(year_token, year) && day_token.size() <= 2 && month_token.size() <= 2 &&
        year_token.size() == 4 &&
        valid_date(static_cast<int>(day), static_cast<int>(month), static_cast<int>(year)) &&
        !structure.attached_lexical_suffix;
    return valid ? CandidateValidity{CandidateValidityState::Supported,
                                     CandidateSurfaceClass::DottedDate}
                 : CandidateValidity{CandidateValidityState::NotApplicable,
                                     CandidateSurfaceClass::Unknown};
}

} // namespace

std::optional<SourceRange> scan_combining_suffix(const Utf8Document& document,
                                                 const std::size_t begin) {
    const auto surface = scan_candidate_surface(document, begin, CandidateSurfaceKind::Contextual);
    if (!surface.valid())
        return std::nullopt;

    const auto numeric_end = scan_candidate_continuation(
        document, surface.numeric.end, CandidateSurfaceKind::Contextual);
    const auto suffix = scan_lexical_suffix(document, numeric_end);
    const auto numeric_combining =
        std::any_of(document.points.begin() + static_cast<std::ptrdiff_t>(surface.numeric.end),
                    document.points.begin() + static_cast<std::ptrdiff_t>(numeric_end),
                    [](const auto& point) { return text::is_combining_mark(point.value); });
    const auto suffix_combining = std::find_if(
        document.points.begin() + static_cast<std::ptrdiff_t>(suffix.continuation_begin),
        document.points.begin() + static_cast<std::ptrdiff_t>(suffix.end),
        [](const auto& point) { return text::is_combining_mark(point.value); });
    if (!numeric_combining &&
        (suffix.end <= suffix.continuation_begin ||
         suffix_combining == document.points.begin() + static_cast<std::ptrdiff_t>(suffix.end)))
        return std::nullopt;

    auto after_mark =
        suffix_combining == document.points.begin() + static_cast<std::ptrdiff_t>(suffix.end)
            ? suffix.continuation_begin
            : static_cast<std::size_t>(suffix_combining - document.points.begin());
    if (!numeric_combining) {
        while (after_mark < suffix.end &&
               text::is_combining_mark(document.points[after_mark].value))
            ++after_mark;
        if (after_mark != suffix.end && text::is_cyrillic(document.points[after_mark].value))
            return std::nullopt;
    }

    auto suffix_end =
        numeric_combining && suffix.end <= suffix.continuation_begin ? numeric_end : suffix.end;
    bool known_stem = numeric_combining && suffix.end <= suffix.continuation_begin;
    bool valid_surface = false;
    std::string_view unit;
    if (!known_stem) {
        const auto unit_end =
            document.points[suffix.end - 1].offset + document.points[suffix.end - 1].length;
        unit = document.bytes.substr(document.points[suffix.continuation_begin].offset,
                                     unit_end - document.points[suffix.continuation_begin].offset);
        classify_surface(unit, document, suffix.continuation_begin, known_stem, valid_surface);
    }
    if (!known_stem || (valid_surface && !numeric_combining))
        return std::nullopt;

    if (unit.size() >= std::string_view("руб").size() &&
        unit.compare(0, std::string_view("руб").size(), "руб") == 0 &&
        suffix_end < document.points.size() && document.points[suffix_end].value == '.')
        ++suffix_end;

    auto admitted = surface;
    admitted.end = suffix_end;
    const auto full_end = scan_admission(document, admitted, CandidateSurfaceKind::Contextual).end;
    const auto range_begin = document.points[begin].offset;
    const auto range_end =
        document.points[full_end - 1].offset + document.points[full_end - 1].length;
    return SourceRange{range_begin, range_end - range_begin};
}

MappedText protect_combining_suffix_candidates(MappedText text,
                                               WarningSink& warnings,
                                               std::vector<ProtectedSpan>& protected_spans) {
    const Utf8Document document(text.text);
    if (!document.valid)
        return text;

    std::vector<SourceEdit> edits;
    for (std::size_t point = 0; point < document.points.size(); ++point) {
        if (!is_numeric_surface_start(document, point))
            continue;

        const auto range = scan_combining_suffix(document, point);
        const auto candidate =
            scan_candidate_surface(document, point, CandidateSurfaceKind::Contextual);
        const auto numeric_end = candidate.valid()
                                     ? scan_candidate_continuation(document,
                                                                   candidate.numeric.end,
                                                                   CandidateSurfaceKind::Contextual)
                                     : point;
        auto admission_candidate = candidate;
        admission_candidate.end = std::max(admission_candidate.end, numeric_end);
        const auto admission_end =
            admission_candidate.valid()
                ? scan_admission(document, admission_candidate, CandidateSurfaceKind::Contextual)
                      .end
                : point;
        const auto numeric_combining =
            candidate.valid() &&
            std::any_of(document.points.begin() +
                            static_cast<std::ptrdiff_t>(candidate.numeric.end),
                        document.points.begin() + static_cast<std::ptrdiff_t>(numeric_end),
                        [](const auto& value) { return text::is_combining_mark(value.value); });
        if (!range && (!numeric_combining || admission_end <= candidate.end))
            continue;

        const auto candidate_range =
            range ? *range
                  : SourceRange{document.points[point].offset,
                                document.span_from_codepoints(point, admission_end).byte_end -
                                    document.points[point].offset};
        if (overlaps_preserved_range(
                text, candidate_range.offset, candidate_range.offset + candidate_range.length))
            continue;

        const auto span = document.span_from_bytes(candidate_range.offset,
                                                   candidate_range.offset + candidate_range.length);
        add_protected_candidate(
            text,
            NumericCandidate{span, NumericCandidateKind::Grouped, true, false, false},
            warnings,
            protected_spans,
            edits);
        point =
            codepoint_index_at_or_after(document, candidate_range.offset + candidate_range.length);
    }
    return apply_source_edits(text, std::move(edits));
}

GenitiveSurfaceAdmission classify_genitive_surface(const std::string_view text,
                                                   const std::size_t begin,
                                                   const bool malformed_combining) {
    const auto end_at = [text, begin](const std::regex& pattern) {
        if (begin >= text.size())
            return std::size_t{0};
        std::cmatch match;
        const auto* first = text.data() + begin;
        const auto* last = text.data() + text.size();
        return std::regex_search(
                   first, last, match, pattern, std::regex_constants::match_continuous)
                   ? begin + static_cast<std::size_t>(match.length())
                   : std::size_t{0};
    };
    std::string compact;
    std::vector<std::size_t> original_end;
    std::size_t projection_limit = 0;
    bool projection_ready = false;
    const auto project_without_combining = [&] {
        if (projection_ready || !malformed_combining || begin >= text.size())
            return;
        projection_ready = true;
        // Admission patterns inspect only the immediate suffix. Build one
        // bounded projection and reuse it for all language-owned patterns.
        projection_limit = std::min(text.size(), begin + std::size_t{256});
        const Utf8Document document(text.substr(begin, projection_limit - begin));
        if (!document.valid)
            return;
        original_end.assign(1, begin);
        for (const auto& point : document.points) {
            const auto absolute_end = begin + point.offset + point.length;
            if (text::is_combining_mark(point.value)) {
                original_end.back() = absolute_end;
                continue;
            }
            const auto bytes = text.substr(begin + point.offset, point.length);
            compact.append(bytes);
            for (std::size_t index = 0; index < bytes.size(); ++index)
                original_end.push_back(absolute_end);
        }
    };
    const auto end_at_projected = [&](const std::regex& pattern) {
        project_without_combining();
        if (compact.empty())
            return std::size_t{0};
        std::cmatch match;
        if (!std::regex_search(
                compact.c_str(), match, pattern, std::regex_constants::match_continuous))
            return std::size_t{0};
        const auto compact_end = static_cast<std::size_t>(match.length());
        return compact_end < original_end.size() ? original_end[compact_end] : projection_limit;
    };
    const auto classify_end = [&](const std::regex& pattern) {
        const auto direct = end_at(pattern);
        return malformed_combining ? std::max(direct, end_at_projected(pattern)) : direct;
    };
    const auto& russian_patterns = patterns();
    const auto percent_end = classify_end(russian_patterns.admission_percent);
    const Utf8Document source_document(text);
    const auto typed_end = [&](const bool currency) {
        if (!source_document.valid)
            return std::size_t{0};
        const auto point = codepoint_index_at_or_after(source_document, begin);
        const auto direct_point = currency ? scan_admission_currency_at(source_document, point)
                                           : scan_admission_measurement_at(source_document, point);
        auto direct = direct_point == 0
                          ? std::size_t{0}
                          : source_document.span_from_codepoints(0, direct_point).byte_end;
        if (!malformed_combining)
            return direct;
        project_without_combining();
        if (compact.empty())
            return direct;
        const Utf8Document projected(compact);
        const auto projected_point = currency ? scan_admission_currency_at(projected, 0)
                                              : scan_admission_measurement_at(projected, 0);
        if (projected_point == 0)
            return direct;
        const auto compact_end = projected.span_from_codepoints(0, projected_point).byte_end;
        const auto projected_end =
            compact_end < original_end.size() ? original_end[compact_end] : projection_limit;
        return std::max(direct, projected_end);
    };
    const auto measurement_end = typed_end(false);
    const auto currency_end = typed_end(true);
    const auto special_end = std::max({percent_end, measurement_end, currency_end});
    return {special_end,
            percent_end != 0 && percent_end == special_end ? CandidateSurfaceKind::Percent
                                                           : CandidateSurfaceKind::Contextual};
}

const AdmissionRules& admission_rules() {
    static const AdmissionRules rules{&classify_surface, &classify_candidate};
    return rules;
}

std::vector<SourceRange> scan_unsupported_currency(const Utf8Document& document) {
    std::vector<SourceRange> ranges;
    if (!document.valid)
        return ranges;
    const auto skip_space = [&](std::size_t point) {
        while (point < document.points.size() &&
               text::is_horizontal_space(document.points[point].value))
            ++point;
        return point;
    };
    const auto match_literal = [&](std::size_t point, std::string_view literal) {
        if (point >= document.points.size() ||
            document.bytes.compare(document.points[point].offset, literal.size(), literal) != 0)
            return std::size_t{0};
        return codepoint_index_at_or_after(document,
                                           document.points[point].offset + literal.size());
    };
    const auto ruble_word_end = [&](std::size_t point) {
        for (const auto word : {std::string_view{"рублей"},
                                std::string_view{"рубля"},
                                std::string_view{"рубль"},
                                std::string_view{"руб"}}) {
            const auto end = match_literal(point, word);
            if (end == 0)
                continue;
            auto dots = end;
            while (dots < document.points.size() && document.points[dots].value == '.' &&
                   dots < end + 3)
                ++dots;
            return dots;
        }
        return std::size_t{0};
    };
    const auto grouped_number_end = [&](const NumericSurface& numeric) {
        auto end = numeric.digits_begin;
        std::size_t digits = 0;
        while (end < document.points.size() && text::is_digit(document.points[end].value) &&
               digits < 3) {
            ++end;
            ++digits;
        }
        bool grouped = false;
        while (digits > 0 && digits <= 3 && end < document.points.size() &&
               text::is_horizontal_space(document.points[end].value)) {
            auto next = end + 1;
            const auto group_begin = next;
            for (std::size_t count = 0; count != 3 && next < document.points.size() &&
                                        text::is_digit(document.points[next].value);
                 ++count)
                ++next;
            if (next - group_begin != 3)
                break;
            grouped = true;
            end = next;
            digits = 3;
        }
        if (!grouped || end >= document.points.size() || document.points[end].value != ',')
            return std::pair<std::size_t, bool>{end, false};
        ++end;
        const auto fraction = end;
        while (end < document.points.size() && text::is_digit(document.points[end].value))
            ++end;
        return std::pair<std::size_t, bool>{end, end > fraction};
    };
    for (std::size_t point = 0; point < document.points.size(); ++point) {
        if (!is_numeric_surface_start(document, point))
            continue;
        const auto numeric = scan_numeric_surface(document, point);
        if (!numeric.valid())
            continue;
        const auto simple_end = decimal_number_end(document, numeric);
        const auto grouped_scan = grouped_number_end(numeric);
        const auto grouped_end = grouped_scan.first;
        const auto grouped_valid = grouped_scan.second;
        std::size_t core_end = 0;
        const auto simple_fraction_digits =
            simple_end > numeric.digits_end && document.points[numeric.digits_end].value == ','
                ? simple_end - numeric.digits_end - 1
                : 0;
        auto suffix = skip_space(simple_end);
        auto ruble_end = suffix < document.points.size() ? ruble_word_end(suffix) : 0;
        const bool signed_unsupported = numeric.sign == NumericSign::Plus ||
                                        numeric.sign == NumericSign::UnicodeMinus ||
                                        simple_fraction_digits >= 3;
        if (ruble_end != 0 && (signed_unsupported || grouped_valid))
            core_end = ruble_end;
        else if (grouped_valid) {
            suffix = skip_space(grouped_end);
            ruble_end = suffix < document.points.size() ? ruble_word_end(suffix) : 0;
            if (ruble_end != 0)
                core_end = ruble_end;
        }
        if (core_end == 0) {
            const auto symbol_begin = skip_space(simple_end);
            const auto symbol_end = match_literal(symbol_begin, "₽");
            if (symbol_end != 0)
                core_end = symbol_end;
            else if (grouped_valid) {
                const auto grouped_symbol_begin = skip_space(grouped_end);
                core_end = match_literal(grouped_symbol_begin, "₽");
            }
        }
        if (core_end == 0) {
            point = std::max(simple_end, grouped_end) - 1;
            continue;
        }
        const auto continuation_begin = codepoint_index_at_or_after(
            document, document.span_from_codepoints(0, core_end).byte_end);
        const auto continuation_end =
            scan_admission(document, continuation_begin, CandidateSurfaceKind::Currency).end;
        const auto finish_point = std::max(continuation_begin, continuation_end);
        const auto finish = document.span_from_codepoints(0, finish_point).byte_end;
        const auto begin = document.points[point].offset;
        ranges.push_back({begin, finish - begin});
        point = finish_point - 1;
    }

    std::sort(ranges.begin(), ranges.end(), [](const SourceRange& left, const SourceRange& right) {
        return left.offset < right.offset ||
               (left.offset == right.offset && left.length > right.length);
    });
    std::vector<SourceRange> merged;
    for (const auto& range : ranges) {
        if (!merged.empty() && range.offset < merged.back().offset + merged.back().length) {
            const auto end =
                std::max(merged.back().offset + merged.back().length, range.offset + range.length);
            merged.back().length = end - merged.back().offset;
        } else {
            merged.push_back(range);
        }
    }
    return merged;
}

namespace {

bool admission_space(const std::uint32_t value) {
    return value == ' ' || value == '\t' || value == '\n' || value == '\r' || value == '\f' ||
           value == '\v';
}

std::size_t skip_admission_space(const Utf8Document& document, std::size_t point) {
    while (point < document.points.size() && admission_space(document.points[point].value))
        ++point;
    return point;
}

std::size_t
literal_end(const Utf8Document& document, const std::size_t point, const std::string_view literal) {
    if (point >= document.points.size() ||
        document.bytes.compare(document.points[point].offset, literal.size(), literal) != 0)
        return 0;
    return codepoint_index_at_or_after(document, document.points[point].offset + literal.size());
}

bool combining_cyrillic_tail(const Utf8Document& document, const std::size_t end) {
    auto after = end;
    while (after < document.points.size() && text::is_combining_mark(document.points[after].value))
        ++after;
    return after > end && after < document.points.size() &&
           text::is_cyrillic(document.points[after].value);
}

constexpr std::array<std::string_view, 22> kAdmissionMeasurementUnits = {
    "километров", "километра", "километр", "км",          "килограммов",
    "килограмма", "килограмм", "кг",       "kg",          "сантиметров",
    "сантиметра", "сантиметр", "см",       "миллиметров", "миллиметра",
    "миллиметр",  "мм",        "ГБ",       "МБ",          "GB",
    "MB",         "м"};

std::size_t admission_measurement_end(const Utf8Document& document, const std::size_t point) {
    if (!document.valid || point >= document.points.size() ||
        !is_numeric_surface_start(document, point))
        return 0;
    const auto numeric = scan_numeric_surface(document, point);
    if (!numeric.valid() || numeric.sign == NumericSign::Plus ||
        numeric.sign == NumericSign::UnicodeMinus)
        return 0;
    const auto suffix = skip_admission_space(document, decimal_number_end(document, numeric));
    for (const auto unit : kAdmissionMeasurementUnits) {
        const auto end = literal_end(document, suffix, unit);
        if (end == 0)
            continue;
        if (unit == "м" && end < document.points.size() &&
            (text::is_cyrillic(document.points[end].value) ||
             text::is_latin(document.points[end].value) ||
             text::is_digit(document.points[end].value) || document.points[end].value == '_'))
            continue;
        if (unit == "м") {
            auto after = end;
            while (after < document.points.size() &&
                   text::is_combining_mark(document.points[after].value))
                ++after;
            if (after > end && after < document.points.size() &&
                text::is_cyrillic(document.points[after].value))
                continue;
        }
        return end;
    }
    return 0;
}

std::size_t admission_currency_end(const Utf8Document& document, const std::size_t point) {
    if (!document.valid || point >= document.points.size() ||
        !is_numeric_surface_start(document, point))
        return 0;
    const auto numeric = scan_numeric_surface(document, point);
    if (!numeric.valid() || numeric.sign == NumericSign::Plus ||
        numeric.sign == NumericSign::UnicodeMinus)
        return 0;
    const auto suffix = skip_admission_space(document, decimal_number_end(document, numeric));
    for (const auto word : {std::string_view{"рублей"},
                            std::string_view{"рубля"},
                            std::string_view{"рубль"},
                            std::string_view{"руб"}}) {
        const auto end = literal_end(document, suffix, word);
        if (end == 0)
            continue;
        for (std::size_t dots = 3; dots > 0; --dots) {
            if (end + dots > document.points.size())
                continue;
            bool all_dots = true;
            for (std::size_t index = 0; index != dots; ++index)
                all_dots = all_dots && document.points[end + index].value == '.';
            if (!all_dots)
                continue;
            const auto candidate = end + dots;
            if (candidate == document.points.size() ||
                (!text::is_cyrillic(document.points[candidate].value) &&
                 !text::is_latin(document.points[candidate].value) &&
                 !text::is_digit(document.points[candidate].value) &&
                 document.points[candidate].value != '_'))
                return (candidate < document.points.size() &&
                        text::is_combining_mark(document.points[candidate].value))
                           ? 0
                           : candidate;
        }
        if (end == document.points.size() ||
            (!text::is_cyrillic(document.points[end].value) &&
             !text::is_latin(document.points[end].value) &&
             !text::is_digit(document.points[end].value) && document.points[end].value != '_'))
            return (end < document.points.size() &&
                    text::is_combining_mark(document.points[end].value))
                       ? 0
                       : end;
        return 0;
    }
    return 0;
}

} // namespace

std::size_t scan_admission_measurement_at(const Utf8Document& document, const std::size_t point) {
    return admission_measurement_end(document, point);
}

std::size_t scan_admission_currency_at(const Utf8Document& document, const std::size_t point) {
    return admission_currency_end(document, point);
}

std::vector<SourceRange> scan_admission_measurements(const Utf8Document& document) {
    std::vector<SourceRange> ranges;
    if (!document.valid)
        return ranges;
    for (std::size_t point = 0; point < document.points.size(); ++point) {
        if (!is_numeric_surface_start(document, point))
            continue;
        const auto end = admission_measurement_end(document, point);
        if (end == 0)
            continue;
        if (combining_cyrillic_tail(document, end))
            continue;
        const auto begin_point =
            point == 1 && (document.points[0].value == '+' || document.points[0].value == 0x2212)
                ? std::size_t{0}
                : point;
        const auto begin = document.points[begin_point].offset;
        const auto finish = document.span_from_codepoints(0, end).byte_end;
        ranges.push_back({begin, finish - begin});
        point = end - 1;
    }
    return ranges;
}

std::vector<SourceRange> scan_admission_currencies(const Utf8Document& document) {
    std::vector<SourceRange> ranges;
    if (!document.valid)
        return ranges;
    for (std::size_t point = 0; point < document.points.size(); ++point) {
        if (!is_numeric_surface_start(document, point))
            continue;
        const auto end = admission_currency_end(document, point);
        if (end == 0)
            continue;
        if (end < document.points.size() && text::is_combining_mark(document.points[end].value))
            continue;
        const auto begin = document.points[point].offset;
        const auto finish = document.span_from_codepoints(0, end).byte_end;
        ranges.push_back({begin, finish - begin});
        point = end - 1;
    }
    return ranges;
}

} // namespace tts_front::detail::russian
