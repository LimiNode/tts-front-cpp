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

std::optional<SourceRange> known_combining_suffix(const Utf8Document& document,
                                                  const CandidateSurface& surface,
                                                  const std::size_t numeric_end,
                                                  const bool numeric_combining,
                                                  NumericScanCursor* cursor) {
    const auto suffix = scan_lexical_suffix(document, numeric_end, cursor);
    auto suffix_combining = document.points.begin() + static_cast<std::ptrdiff_t>(suffix.end);
    if (cursor) {
        const auto mark = std::lower_bound(
            cursor->combining.begin(), cursor->combining.end(), suffix.continuation_begin);
        if (mark != cursor->combining.end() && *mark < suffix.end)
            suffix_combining = document.points.begin() + static_cast<std::ptrdiff_t>(*mark);
    } else {
        suffix_combining = std::find_if(
            document.points.begin() + static_cast<std::ptrdiff_t>(suffix.continuation_begin),
            suffix_combining,
            [](const auto& point) { return text::is_combining_mark(point.value); });
    }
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
    const auto range_begin = document.points[surface.begin].offset;
    const auto range_end =
        document.points[full_end - 1].offset + document.points[full_end - 1].length;
    return SourceRange{range_begin, range_end - range_begin};
}

} // namespace

std::optional<SourceRange> scan_combining_suffix(const Utf8Document& document,
                                                 const CandidateSurface& surface,
                                                 const bool include_numeric_continuations,
                                                 NumericScanCursor* cursor) {
    if (!surface.valid())
        return std::nullopt;
    const auto numeric_end = scan_candidate_continuation(
        document, surface.numeric.end, CandidateSurfaceKind::Contextual, cursor);
    const auto numeric_combining =
        cursor ? cursor->has_combining(surface.numeric.end, numeric_end)
               : std::any_of(
                     document.points.begin() + static_cast<std::ptrdiff_t>(surface.numeric.end),
                     document.points.begin() + static_cast<std::ptrdiff_t>(numeric_end),
                     [](const auto& point) { return text::is_combining_mark(point.value); });
    const auto range =
        known_combining_suffix(document, surface, numeric_end, numeric_combining, cursor);
    if (range || !include_numeric_continuations || !numeric_combining)
        return range;

    // The full RU prepass also preserves a marked numeric continuation
    // without a recognized unit. Mixed and genitive discovery do not.
    auto extended = surface;
    extended.end = std::max(extended.end, numeric_end);
    const auto end = scan_admission(document, extended, CandidateSurfaceKind::Contextual).end;
    if (end <= surface.end)
        return std::nullopt;
    const auto span = document.span_from_codepoints(surface.begin, end);
    return SourceRange{span.byte_begin, span.byte_end - span.byte_begin};
}

MappedText protect_combining_suffix_candidates(MappedText text,
                                               WarningSink& warnings,
                                               std::vector<ProtectedSpan>& protected_spans) {
    const Utf8Document document(text.text);
    if (!document.valid)
        return text;

    std::vector<SourceEdit> edits;
    NumericScanCursor cursor(document);
    for (std::size_t point = 0; point < document.points.size(); ++point) {
        if (!is_numeric_surface_start(document, point))
            continue;

        const auto candidate =
            scan_candidate_surface(document, point, CandidateSurfaceKind::Contextual, &cursor);
        const auto range = scan_combining_suffix(document, candidate, true, &cursor);
        if (!range)
            continue;

        const auto candidate_range = *range;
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

GenitiveSurfaceAdmission classify_genitive_surface(const Utf8Document& document,
                                                   const std::size_t point,
                                                   const bool malformed_combining) {
    if (!document.valid || point >= document.points.size())
        return {};

    const auto text = document.bytes;
    const auto begin = document.points[point].offset;
    const auto& percent_pattern = patterns().admission_percent;
    const auto percent_length = [&](const std::string_view suffix) {
        std::cmatch match;
        return std::regex_search(suffix.data(),
                                 suffix.data() + suffix.size(),
                                 match,
                                 percent_pattern,
                                 std::regex_constants::match_continuous)
                   ? static_cast<std::size_t>(match.length())
                   : std::size_t{0};
    };
    const auto match_byte_end = [](const Utf8Document& source, const std::size_t end) {
        return end != 0 ? source.span_from_codepoints(0, end).byte_end : 0;
    };
    const auto direct_percent = percent_length(text.substr(begin));
    auto percent_end = direct_percent != 0 ? begin + direct_percent : 0;
    auto measurement_end = match_byte_end(document, scan_admission_measurement_at(document, point));
    auto currency_end = match_byte_end(document, scan_admission_currency_at(document, point));

    if (malformed_combining) {
        // Preserve the bounded projection and its UTF-8 boundary contract.
        const auto limit = begin + std::min(text.size() - begin, std::size_t{256});
        const auto stop = codepoint_index_at_or_after(document, limit);
        if (document.span_from_codepoints(stop, stop).byte_begin == limit) {
            std::string compact;
            std::vector<std::size_t> original_end(1, begin);
            for (auto index = point; index < stop; ++index) {
                const auto& codepoint = document.points[index];
                const auto end = codepoint.offset + codepoint.length;
                if (text::is_combining_mark(codepoint.value)) {
                    original_end.back() = end;
                } else {
                    compact.append(text.substr(codepoint.offset, codepoint.length));
                    original_end.insert(original_end.end(), codepoint.length, end);
                }
            }
            if (!compact.empty()) {
                const Utf8Document projected(compact);
                const auto source_end = [&](const std::size_t byte_end) {
                    return byte_end != 0 ? original_end[byte_end] : 0;
                };
                const auto measurement = scan_admission_measurement_at(projected, 0);
                const auto currency = scan_admission_currency_at(projected, 0);
                percent_end = std::max(percent_end, source_end(percent_length(compact.c_str())));
                measurement_end =
                    std::max(measurement_end, source_end(match_byte_end(projected, measurement)));
                currency_end =
                    std::max(currency_end, source_end(match_byte_end(projected, currency)));
            }
        }
        for (std::size_t dots = 0;
             currency_end < text.size() && text[currency_end] == '.' && dots < 3;
             ++dots)
            ++currency_end;
    }

    const auto special_end = std::max({percent_end, measurement_end, currency_end});
    return {special_end,
            percent_end != 0 && percent_end == special_end ? CandidateSurfaceKind::Percent
                                                           : CandidateSurfaceKind::Contextual};
}

const AdmissionRules& admission_rules() {
    static const AdmissionRules rules{&classify_surface, &classify_candidate};
    return rules;
}

namespace {

std::size_t skip_admission_space(const Utf8Document& document, std::size_t point) {
    while (point < document.points.size()) {
        const auto value = document.points[point].value;
        if (value != ' ' && (value < '\t' || value > '\r'))
            break;
        ++point;
    }
    return point;
}

std::size_t
literal_end(const Utf8Document& document, std::size_t point, const std::string_view literal) {
    if (point >= document.points.size() ||
        document.bytes.compare(document.points[point].offset, literal.size(), literal) != 0)
        return 0;
    const auto byte_end = document.points[point].offset + literal.size();
    do {
        ++point;
    } while (point < document.points.size() && document.points[point].offset < byte_end);
    return point;
}

// The original [А-Яа-яЁёA-Za-z0-9_] lookahead is a char regex: on valid
// UTF-8 its non-ASCII ranges reject first bytes C2 through D1, not Unicode letters.
bool legacy_word_boundary(const Utf8Document& document, const std::size_t point) {
    if (point == document.points.size())
        return true;
    const auto byte = static_cast<unsigned char>(document.bytes[document.points[point].offset]);
    return !text::is_digit(byte) && !(byte >= 'A' && byte <= 'Z') &&
           !(byte >= 'a' && byte <= 'z') && byte != '_' && !(byte >= 0xc2 && byte <= 0xd1);
}

std::size_t measurement_end(const Utf8Document& document, const std::size_t suffix) {
    static constexpr std::string_view units[] = {
        "километров", "километра", "километр", "км",          "килограммов",
        "килограмма", "килограмм", "кг",       "kg",          "сантиметров",
        "сантиметра", "сантиметр", "см",       "миллиметров", "миллиметра",
        "миллиметр",  "мм",        "ГБ",       "МБ",          "GB",
        "MB",         "м"};
    for (const auto unit : units) {
        const auto end = literal_end(document, suffix, unit);
        if (end != 0 && (unit != "м" || legacy_word_boundary(document, end)))
            return end;
    }
    return 0;
}

std::size_t ruble_word_end(const Utf8Document& document,
                           const std::size_t suffix,
                           const bool require_boundary) {
    for (const std::string_view word : {"рублей", "рубля", "рубль", "руб"}) {
        const auto end = literal_end(document, suffix, word);
        if (end == 0)
            continue;
        auto dotted_end = end;
        while (dotted_end < document.points.size() && dotted_end - end < 3 &&
               document.points[dotted_end].value == '.')
            ++dotted_end;
        if (!require_boundary || legacy_word_boundary(document, dotted_end))
            return dotted_end;
        // If the longest dot suffix failed the lookahead, the last dot
        // itself satisfies it when left outside the match.
        if (dotted_end > end)
            return dotted_end - 1;
    }
    return 0;
}

std::size_t currency_end(const Utf8Document& document, const std::size_t suffix) {
    return ruble_word_end(document, suffix, true);
}

using SuffixMatcher = std::size_t (*)(const Utf8Document&, std::size_t);

bool supported_typed_sign(const NumericSurface& numeric) {
    return numeric.sign == NumericSign::None || numeric.sign == NumericSign::Minus;
}

std::size_t typed_end(const Utf8Document& document,
                      const NumericSurface& numeric,
                      const SuffixMatcher match_suffix) {
    if (!numeric.valid() || !supported_typed_sign(numeric))
        return 0;
    return match_suffix(document,
                        skip_admission_space(document, decimal_number_end(document, numeric)));
}

std::vector<SourceRange> scan_typed_matches(const Utf8Document& document,
                                            const SuffixMatcher match_suffix) {
    std::vector<SourceRange> ranges;
    if (!document.valid)
        return ranges;
    for (std::size_t point = 0; point < document.points.size();) {
        if (!is_numeric_surface_start(document, point)) {
            ++point;
            continue;
        }
        const auto numeric = scan_numeric_prefix(document, point);
        const auto end = typed_end(document, numeric, match_suffix);
        if (end != 0) {
            const auto span = document.span_from_codepoints(point, end);
            ranges.push_back({span.byte_begin, span.byte_end - span.byte_begin});
        }
        // On a miss, the remaining digits in this run have the same suffix.
        // An unsupported sign is not part of this grammar; try its digits.
        point = end != 0 ? end : supported_typed_sign(numeric) ? numeric.digits_end : point + 1;
    }
    return ranges;
}

struct GroupedCurrencyTail {
    std::size_t group_end = 0;
    std::size_t word_end = 0;
    std::size_t symbol_end = 0;

    void advance(const Utf8Document& document, const std::size_t digits_end) {
        if (digits_end < group_end)
            return;
        group_end = digits_end;
        word_end = symbol_end = 0;
        const auto& points = document.points;
        while (group_end + 3 < points.size() &&
               (points[group_end].value == ' ' || points[group_end].value == '\t') &&
               text::is_digit(points[group_end + 1].value) &&
               text::is_digit(points[group_end + 2].value) &&
               text::is_digit(points[group_end + 3].value)) {
            group_end += 4;
        }
        if (group_end == digits_end || group_end + 1 >= points.size() ||
            points[group_end].value != ',' || !text::is_digit(points[group_end + 1].value))
            return;
        const auto fraction = scan_numeric_prefix(document, group_end + 1);
        const auto suffix = skip_admission_space(document, fraction.digits_end);
        word_end = ruble_word_end(document, suffix, false);
        symbol_end = literal_end(document, suffix, "₽");
    }
};

} // namespace

std::size_t scan_admission_measurement_at(const Utf8Document& document, const std::size_t point) {
    return typed_end(document, scan_numeric_prefix(document, point), measurement_end);
}

std::size_t scan_admission_currency_at(const Utf8Document& document, const std::size_t point) {
    return typed_end(document, scan_numeric_prefix(document, point), currency_end);
}

std::vector<SourceRange> scan_admission_measurements(const Utf8Document& document) {
    return scan_typed_matches(document, measurement_end);
}

std::vector<SourceRange> scan_admission_currencies(const Utf8Document& document) {
    return scan_typed_matches(document, currency_end);
}

std::vector<SourceRange> scan_unsupported_currency_cores(const Utf8Document& document) {
    std::vector<SourceRange> ranges;
    if (!document.valid)
        return ranges;
    GroupedCurrencyTail grouped;
    for (std::size_t point = 0; point < document.points.size();) {
        if (!is_numeric_surface_start(document, point)) {
            ++point;
            continue;
        }
        const auto numeric = scan_numeric_prefix(document, point);
        const auto simple_end = decimal_number_end(document, numeric);
        const auto suffix = skip_admission_space(document, simple_end);
        const bool extra_precision = simple_end - numeric.digits_end >= 4 &&
                                     document.points[numeric.digits_end].value == ',';
        const auto simple_word = !supported_typed_sign(numeric) || extra_precision
                                     ? ruble_word_end(document, suffix, false)
                                     : 0;
        const auto simple_symbol = literal_end(document, suffix, "₽");
        // All interior groups share the next separator and suffix, but the
        // final group can still match on its own. Never skip past it on a miss.
        grouped.advance(document, numeric.digits_end);
        auto begin = point;
        const bool first_group_fits = numeric.digits_end - numeric.digits_begin <= 3;
        auto end = simple_word;
        if (!end && first_group_fits)
            end = grouped.word_end;
        if (!end)
            end = first_group_fits && grouped.symbol_end ? grouped.symbol_end : simple_symbol;
        if (!end && !first_group_fits) {
            // The old unanchored grammar may start at the last three digits.
            begin = numeric.digits_end - 3;
            end = grouped.word_end ? grouped.word_end : grouped.symbol_end;
        }
        if (end != 0) {
            const auto span = document.span_from_codepoints(begin, end);
            ranges.push_back({span.byte_begin, span.byte_end - span.byte_begin});
        }
        point = end != 0 ? end : numeric.digits_end;
    }
    return ranges;
}

std::vector<SourceRange> scan_unsupported_currency(const Utf8Document& document) {
    std::vector<SourceRange> ranges;
    const auto cores = scan_unsupported_currency_cores(document);
    if (cores.empty())
        return ranges;
    AdmissionCursor cursor(document);
    for (const auto& core : cores) {
        const auto continuation_begin =
            codepoint_index_at_or_after(document, core.offset + core.length);
        const auto end =
            scan_admission(document, continuation_begin, CandidateSurfaceKind::Currency, &cursor)
                .end;
        const auto finish = document.span_from_codepoints(0, end).byte_end;
        if (!ranges.empty() && core.offset < ranges.back().offset + ranges.back().length)
            ranges.back().length = std::max(ranges.back().offset + ranges.back().length, finish) -
                                   ranges.back().offset;
        else
            ranges.push_back({core.offset, finish - core.offset});
    }
    return ranges;
}

} // namespace tts_front::detail::russian
