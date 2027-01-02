#include "tts_front/core/numeric_scanner.hpp"
#include "tts_front/core/text/codepoint_classification.hpp"
#include "tts_front/core/utf8.hpp"
#include "tts_front/core/utf8_document.hpp"
#include "tts_front/language/russian.hpp"

#include <algorithm>
#include <array>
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
    if (const auto ruble = scan_ruble_suffix(unit, 0)) {
        known_stem = ruble->core_end != 0 || ruble->malformed_end != 0;
        valid_surface = ruble->core_end == unit.size();
        return;
    }
    const auto starts_with = [unit](std::string_view prefix) {
        return unit.size() >= prefix.size() && unit.compare(0, prefix.size(), prefix) == 0;
    };
    static constexpr std::array<std::string_view, 25> surfaces = {
        "кг",         "kg",          "килограмм",   "килограмма", "килограммов",
        "км",         "километр",    "километра",   "километров", "см",
        "сантиметр",  "сантиметра",  "сантиметров", "мм",         "миллиметр",
        "миллиметра", "миллиметров", "ГБ",          "МБ",         "м",
        "метр",       "метра",       "метров",      "GB",         "MB"};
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

GenitiveSurfaceAdmission classify_genitive_surface(const Utf8Document& document,
                                                   const std::size_t point,
                                                   const bool malformed_combining) {
    if (!document.valid || point >= document.points.size())
        return {};

    const auto text = document.bytes;
    const auto begin = document.points[point].offset;
    const auto percentage = [](const Utf8Document& source, std::size_t start) {
        const auto numeric = scan_numeric_prefix(source, start);
        if (!numeric.valid() ||
            (numeric.sign != NumericSign::None && numeric.sign != NumericSign::Minus))
            return std::size_t{0};
        const auto end = decimal_number_end(source, numeric);
        return percent_end(source.bytes, source.span_from_codepoints(start, end).byte_end);
    };
    const auto match_byte_end = [](const Utf8Document& source, const std::size_t end) {
        return end != 0 ? source.span_from_codepoints(0, end).byte_end : 0;
    };
    auto percent_end = percentage(document, point);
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
                percent_end = std::max(percent_end, source_end(percentage(projected, 0)));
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

std::optional<RubleSuffix> scan_ruble_suffix(std::string_view input, std::size_t begin) {
    std::string_view word;
    for (const std::string_view form : {"рублей", "рубля", "рубль", "руб"}) {
        if (input.compare(begin, form.size(), form) == 0) {
            word = form;
            break;
        }
    }
    if (word.empty())
        return std::nullopt;
    const auto word_end = begin + word.size();
    const auto next = codepoint_at(input, word_end);
    auto raw_end = word_end;
    while (raw_end < input.size() && raw_end - word_end < 3 && input[raw_end] == '.')
        ++raw_end;

    RubleSuffix result{raw_end, raw_end, word_end, 0};
    auto tail = word_end;
    // These are numeric operators even though the historical script
    // classifier includes them in its Latin block. The numeric scanner
    // owns their operands, not the lexical suffix's refusal extent.
    if (text::is_multiplicative_operator(next.value))
        return RubleSuffix{raw_end, 0, 0, 0};
    if (text::is_lexical_numeric_boundary(next.value)) {
        auto base = next;
        while (text::is_combining_mark(base.value))
            base = codepoint_at(input, base.offset + base.length);
        // The short spelling is also an ordinary stem: рубеж, рубка.
        if (word == "руб" && text::is_cyrillic(base.value))
            return RubleSuffix{raw_end, 0, 0, 0};
        result.core_end = 0;
        // The existing marked-suffix pass owns a mark attached directly
        // to the unit, but not a mark after a dot or within a longer token.
        result.combining_suffix =
            text::is_combining_mark(next.value) && !text::is_lexical_numeric_boundary(base.value);
    } else if (raw_end > word_end) {
        tail = raw_end;
        while (tail < input.size() && input[tail] == '.')
            ++tail;
        const auto after = codepoint_at(input, tail);
        if (text::is_lexical_numeric_boundary(after.value))
            result.core_end = 0;
        else if (word == "руб" && tail == word_end + 1 &&
                 (text::is_context_space(after.value) || text::is_ascii_punctuation(after.value)))
            result.edit_end = tail;
    }
    if (!result.core_end) {
        for (auto point = codepoint_at(input, tail); text::is_lexical_numeric_boundary(point.value);
             point = codepoint_at(input, tail))
            tail += point.length;
        result.malformed_end = tail;
    }
    return result;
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

std::optional<RubleSuffix> ruble_at(const Utf8Document& document, const std::size_t start) {
    if (start >= document.points.size())
        return std::nullopt;
    return scan_ruble_suffix(document.bytes, document.points[start].offset);
}

enum class TypedSuffix { Measurement, MeasurementWithDottedContextSpace, Currency };

bool supported_typed_sign(const NumericSurface& numeric) {
    return numeric.sign == NumericSign::None || numeric.sign == NumericSign::Minus;
}

std::size_t
typed_end(const Utf8Document& document, const NumericSurface& numeric, const TypedSuffix kind) {
    if (!numeric.valid() || !supported_typed_sign(numeric))
        return 0;
    const auto number_end = decimal_number_end(document, numeric);
    auto suffix = number_end;
    if (kind == TypedSuffix::MeasurementWithDottedContextSpace &&
        !has_left_numeric_field(document, numeric.digits_begin) &&
        number_end > numeric.digits_end && document.points[numeric.digits_end].value == '.') {
        while (suffix < document.points.size() &&
               text::is_context_space(document.points[suffix].value))
            ++suffix;
    } else {
        suffix = skip_admission_space(document, suffix);
    }
    if (kind != TypedSuffix::Currency)
        return measurement_end(document, suffix);
    const auto word = ruble_at(document, suffix);
    return word && word->core_end ? codepoint_index_at_or_after(document, word->core_end) : 0;
}

std::vector<SourceRange> scan_typed_matches(const Utf8Document& document, const TypedSuffix kind) {
    std::vector<SourceRange> ranges;
    if (!document.valid)
        return ranges;
    for (std::size_t point = 0; point < document.points.size();) {
        if (!is_numeric_surface_start(document, point)) {
            ++point;
            continue;
        }
        const auto numeric = scan_numeric_prefix(document, point);
        const auto end = typed_end(document, numeric, kind);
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
    std::optional<RubleSuffix> word;
    std::size_t symbol_end = 0;

    void advance(const Utf8Document& document, const std::size_t digits_end) {
        if (digits_end < group_end)
            return;
        group_end = digits_end;
        word.reset();
        symbol_end = 0;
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
        word = ruble_at(document, suffix);
        symbol_end = literal_end(document, suffix, "₽");
    }
};

} // namespace

std::size_t scan_admission_measurement_at(const Utf8Document& document, const std::size_t point) {
    return typed_end(document, scan_numeric_prefix(document, point), TypedSuffix::Measurement);
}

std::size_t scan_admission_currency_at(const Utf8Document& document, const std::size_t point) {
    return typed_end(document, scan_numeric_prefix(document, point), TypedSuffix::Currency);
}

std::vector<SourceRange> scan_admission_measurements(const Utf8Document& document,
                                                     bool include_dotted_context_space) {
    return scan_typed_matches(document,
                              include_dotted_context_space
                                  ? TypedSuffix::MeasurementWithDottedContextSpace
                                  : TypedSuffix::Measurement);
}

std::vector<SourceRange> scan_admission_currencies(const Utf8Document& document) {
    return scan_typed_matches(document, TypedSuffix::Currency);
}

static std::vector<SourceRange>
unsupported_currency_cores(const Utf8Document& document,
                           const SourceRangeIndex& owners,
                           SourceRangeIndex* complete_refusals,
                           std::optional<NumericSurfaceIndex>& scientific) {
    std::vector<SourceRange> ranges;
    if (!document.valid)
        return ranges;
    GroupedCurrencyTail grouped;
    const NumericSurfaceRange* current_scientific = nullptr;
    std::size_t scientific_core_end = 0;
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
        // All heads in a group share one suffix. Retain the same lexical
        // outcome (not just the last byte) for grouped and plain amounts.
        const bool grouping_head = !has_left_numeric_field(document, point);
        if (grouping_head)
            grouped.advance(document, numeric.digits_end);
        const bool grouped_word = grouping_head && grouped.word.has_value();
        const auto word = grouped_word ? grouped.word : ruble_at(document, suffix);
        const auto malformed = word && !word->combining_suffix ? word->malformed_end : 0;
        auto scientific_start = point;
        auto scientific_tail = std::size_t{0};
        if (malformed) {
            if (!scientific)
                scientific = build_numeric_surface_index(document);
            if (const auto* owner = scientific->containing(point)) {
                if (owner != current_scientific) {
                    current_scientific = owner;
                    scientific_core_end = scan_numeric_surface(document, owner->surface_begin).end;
                }
                if (point < scientific_core_end) {
                    // This is a digit of the exponent, not a local amount.
                    // A dotted numeral can continue beyond its scientific
                    // owner into a separate typed edit. Hand the dot and
                    // its numeric continuation to shared currency admission
                    // from the original exponent's head. Otherwise leave
                    // the attached lexical suffix to its existing owner.
                    if (!text::is_digit(codepoint_at(document.bytes, word->raw_end).value)) {
                        point = numeric.digits_end;
                        continue;
                    }
                    scientific_start =
                        attached_field_begin(document, owner->surface_begin, &owners);
                    scientific_tail = codepoint_index_at_or_after(document, word->raw_end);
                }
            }
        }
        const auto word_end = !word ? 0
                              : (grouped_word || !supported_typed_sign(numeric) || extra_precision)
                                  ? std::max(word->raw_end, word->malformed_end)
                                  : malformed;
        const auto word_finish = word_end ? codepoint_index_at_or_after(document, word_end) : 0;
        const auto simple_symbol = literal_end(document, suffix, "₽");
        const auto grouped_symbol = grouping_head ? grouped.symbol_end : 0;
        auto begin = scientific_start;
        const bool first_group_fits = numeric.digits_end - numeric.digits_begin <= 3;
        auto end = scientific_tail != 0 ? scientific_tail : word_finish;
        bool complete = end != 0 && malformed != 0;
        if (word && !word->core_end) {
            const auto boundary = codepoint_index_at_or_after(document, word->raw_end);
            const auto operand = attached_multiplicative_end(document, boundary);
            if (operand > boundary) {
                end = operand;
                complete = true;
            }
        }
        if (complete && scientific_tail == 0) {
            begin = attached_field_begin(document, numeric.digits_begin, &owners);
            if (end == word_finish && text::is_digit(document.points[end - 1].value))
                end = scan_rejected_group_tail(document, end);
        }
        if (complete && word && malformed) {
            // The lexical run cannot own punctuation in a nested quantity
            // (e.g. the percent or abbreviation dot after a number).
            // Ask the existing typed recognizers for its actual endpoint.
            const auto inner = codepoint_index_at_or_after(document, word->raw_end);
            if (is_numeric_surface_start(document, inner)) {
                const auto nested = classify_genitive_surface(document, inner, false);
                if (nested.end)
                    end = std::max(end, codepoint_index_at_or_after(document, nested.end));
            }
        }
        if (grouped_word && !first_group_fits && !complete)
            begin = numeric.digits_end - 3;
        if (!end)
            end = first_group_fits && grouped_symbol ? grouped_symbol : simple_symbol;
        if (!end && !first_group_fits) {
            // The old unanchored grammar may start at the last three digits.
            begin = numeric.digits_end - 3;
            end = grouped_symbol;
        }
        if (end != 0) {
            if (complete) {
                const auto prefix =
                    scan_currency_prefix_begin(document, begin, CurrencyPrefixSpace::Group);
                if (prefix < begin) {
                    const auto core_byte = document.points[begin].offset;
                    const auto prefix_byte = document.points[prefix].offset;
                    auto possible_head = prefix_byte;
                    // This symbol can already end a preceding currency core. Joining
                    // it must not make an independent refusal part of an earlier owner.
                    if (!ranges.empty()) {
                        const auto& left = ranges.back();
                        const auto left_end = left.offset + left.length;
                        if (left.offset < prefix_byte && prefix_byte < left_end &&
                            left_end <= core_byte)
                            possible_head = left.offset;
                    }
                    if (!owners.overlaps({possible_head, core_byte - possible_head}))
                        begin = prefix;
                }
            }
            const auto span = document.span_from_codepoints(begin, end);
            ranges.push_back({span.byte_begin, span.byte_end - span.byte_begin});
            if (complete && complete_refusals)
                complete_refusals->insert(ranges.back());
        }
        point = end != 0 ? end : numeric.digits_end;
    }
    return ranges;
}

std::vector<SourceRange> scan_unsupported_currency_cores(const Utf8Document& document) {
    std::optional<NumericSurfaceIndex> scientific;
    return unsupported_currency_cores(document, {}, nullptr, scientific);
}

std::vector<SourceRange> scan_unsupported_currency(const Utf8Document& document,
                                                   const SourceRangeIndex& owners,
                                                   SourceRangeIndex* complete_refusals,
                                                   SourceRangeIndex* shields) {
    std::vector<SourceRange> ranges;
    SourceRangeIndex local_refusals;
    auto& complete = complete_refusals ? *complete_refusals : local_refusals;
    std::optional<NumericSurfaceIndex> scientific;
    const auto cores = unsupported_currency_cores(document, owners, &complete, scientific);
    if (cores.empty())
        return ranges;
    AdmissionCursor cursor(document);
    for (auto it = cores.begin(); it != cores.end(); ++it) {
        const auto& core = *it;
        const auto next = it + 1;
        const auto continuation_begin =
            codepoint_index_at_or_after(document, core.offset + core.length);
        // Keep the left anchor opaque when shielding a distinct field on
        // its right. Dropping it would expose part of an identifier to the
        // technical pass once an edit hides the first digit of the amount.
        if (next != cores.end() && owners.overlaps({core.offset, 1}) &&
            !complete.overlaps({core.offset, 1}) && complete.overlaps({next->offset, 1})) {
            auto right = continuation_begin;
            while (right < document.points.size() &&
                   text::is_group_space(document.points[right].value))
                ++right;
            if (right < document.points.size() && document.points[right].offset == next->offset) {
                if (shields && (!scientific || !scientific->contains(codepoint_index_at_or_after(
                                                   document, core.offset))))
                    shields->insert(core);
                continue;
            }
        }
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
