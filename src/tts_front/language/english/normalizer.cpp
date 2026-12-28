#include "tts_front/core/numeric_scanner.hpp"
#include "tts_front/core/text/codepoint_classification.hpp"
#include "tts_front/core/utf8_document.hpp"
#include "tts_front/language/english.hpp"
#include "tts_front/language/english/admission.hpp"
#include "tts_front/language/english/numbers.hpp"
#include "tts_front/language/english/patterns.hpp"
#include "tts_front/normalization/normalizer_support.hpp"
#include "tts_front/technical/admission.hpp"

#include <regex>
#include <string>
#include <string_view>

namespace tts_front::detail::english {
namespace {

std::string
number_or_original(const std::string& token, WarningSink& warnings, SourceRange source) {
    long long value = 0;
    if (!try_parse_long(token, value)) {
        warnings.add(WarningCode::UnresolvedNumber, "Unable to parse number", source);
        return token;
    }
    return number_for_token(token, value);
}

template <typename Visitor> void scan_dollars(std::string_view input, Visitor visit) {
    for (auto begin = input.find('$'); begin != input.npos; begin = input.find('$', begin + 1)) {
        const auto digits = begin + 1;
        if (digits < input.size() && text::is_digit(input[digits]))
            visit(*next_numeric_literal(input, digits, "."));
    }
}

MappedText replace_dollars(const MappedText& input, WarningSink& warnings, bool decimal) {
    const Utf8Document document(input.text);
    if (!document.valid)
        return input;
    std::vector<SourceEdit> edits;
    scan_dollars(input.text, [&](NumericLiteral token) {
        if (token.decimal() != decimal)
            return;
        const auto begin = token.begin - 1;
        if (overlaps_preserved_range(input, begin, token.end))
            return;
        auto result = input.text.substr(begin, token.end - begin);
        if (scan_admission(document, document.span_from_bytes(begin, token.end)).complete()) {
            const auto fraction = token.fraction(input.text);
            long long dollars = 0, cents = 0;
            if (!try_parse_long(token.integer(input.text), dollars) ||
                (token.decimal() && (fraction.size() > 2 || !try_parse_long(fraction, cents)))) {
                warnings.add(WarningCode::UnresolvedNumber,
                             "Unable to parse English currency",
                             input.source_range(begin, token.end));
            } else {
                result = number(dollars) + (dollars == 1 ? " dollar" : " dollars");
                if (token.decimal()) {
                    if (fraction.size() == 1)
                        cents *= 10;
                    result += " " + number(cents) + (cents == 1 ? " cent" : " cents");
                }
            }
        }
        edits.push_back({begin, token.end, std::move(result)});
    });
    return apply_source_edits(input, std::move(edits));
}

enum class DelimitedForm { Ordinal, Decimal };

template <typename Formatter>
MappedText
replace_delimited_numbers(const MappedText& input, DelimitedForm form, Formatter format) {
    const bool is_ordinal = form == DelimitedForm::Ordinal;
    const Utf8Document document(input.text);
    if (!document.valid)
        return input;
    std::vector<SourceEdit> edits;
    std::size_t cursor = 0;
    while (const auto token = next_delimited_literal(
               input.text, cursor, is_ordinal ? "" : ".", is_ordinal ? "-" : "$")) {
        cursor = token->end;
        if (is_ordinal) {
            std::smatch suffix;
            if (!std::regex_search(input.text.begin() + cursor,
                                   input.text.end(),
                                   suffix,
                                   patterns().ordinal_ending,
                                   std::regex_constants::match_continuous))
                continue;
            cursor += suffix.length();
        } else if (!token->decimal()) {
            continue;
        }
        const auto match = token->begin == 0 ? 0 : token->begin - 1;
        if (overlaps_preserved_range(input, match, cursor))
            continue;
        const auto admission = scan_admission(document, document.span_from_bytes(match, cursor));
        auto result = admission.complete()
                          ? input.text.substr(match, token->begin - match) + format(*token, cursor)
                          : input.text.substr(match, cursor - match);
        edits.push_back({match, cursor, std::move(result)});
    }
    return apply_source_edits(input, std::move(edits));
}

int month_number(std::string_view month) {
    static constexpr std::string_view names[] = {"January",
                                                 "February",
                                                 "March",
                                                 "April",
                                                 "May",
                                                 "June",
                                                 "July",
                                                 "August",
                                                 "September",
                                                 "October",
                                                 "November",
                                                 "December"};
    for (int index = 0; index < 12; ++index)
        if (names[index] == month)
            return index + 1;
    return 0;
}

bool valid_calendar_date(int month, int day, int year) {
    static constexpr int days[] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12 || day < 1)
        return false;
    int limit = days[month];
    if (month == 2 && (year % 400 == 0 || (year % 4 == 0 && year % 100 != 0)))
        limit = 29;
    return day <= limit;
}

bool supported_year(long long value) {
    return value >= 1000 && value <= 2099;
}

// Approved dates and contextual years have priority over a unit match
// starting at their last digits. Rejected calendar tails participate in
// the same overlap resolution as measurements and mixed candidates.
SourceRangeIndex
collect_calendar_ranges(const MappedText& text, TypedCandidates& candidates, bool admit_calendar) {
    const auto& document = candidates.document;
    SourceRangeIndex accepted;
    const auto admit = [&](std::size_t begin, std::size_t end, bool valid) {
        const SourceRange core{begin, end - begin};
        const auto point = codepoint_index_at_or_after(document, end);
        const auto admission = scan_admission(document, point, CandidateSurfaceKind::Date);
        if (!admit_calendar && admission.extended())
            return;
        // Even a rejected calendar core has a known syntactic boundary.
        // A following independent triple cannot make its year a group head.
        candidates.grouping_barriers.insert(core);
        if (!admit_calendar)
            return;
        if (valid && admission.complete() && !candidates.rejected.overlaps(core)) {
            accepted.insert(core);
            return;
        }
        const auto finish = document.span_from_codepoints(0, admission.end).byte_end;
        candidates.rejected.insert({begin, finish - begin});
    };
    for (std::sregex_iterator it(text.text.begin(), text.text.end(), patterns().date), end;
         it != end;
         ++it) {
        long long day = 0, year_value = 0;
        const auto month = month_number((*it)[1].str());
        const bool valid =
            try_parse_long((*it)[2].str(), day) && try_parse_long((*it)[3].str(), year_value) &&
            valid_calendar_date(month, static_cast<int>(day), static_cast<int>(year_value));
        const auto begin = static_cast<std::size_t>(it->position());
        admit(begin, begin + static_cast<std::size_t>(it->length()), valid);
    }
    // Year ranges have no approved spoken form.
    for (std::sregex_iterator it(text.text.begin(), text.text.end(), patterns().year_range_context),
         end;
         it != end;
         ++it)
        admit(static_cast<std::size_t>(it->position(1)),
              static_cast<std::size_t>(it->position(2) + it->length(2)),
              false);
    for (std::sregex_iterator it(text.text.begin(), text.text.end(), patterns().year_context), end;
         it != end;
         ++it) {
        long long year_value = 0;
        if (try_parse_long((*it)[2].str(), year_value) && supported_year(year_value))
            admit(static_cast<std::size_t>(it->position(2)),
                  static_cast<std::size_t>(it->position(2) + it->length(2)),
                  true);
    }
    return accepted;
}

} // namespace

void collect_calendar_grouping_barriers(const MappedText& text, TypedCandidates& candidates) {
    // Recognition of the year boundary does not select English as the
    // reading language. This path publishes neither edits nor diagnostics.
    collect_calendar_ranges(text, candidates, false);
}

void collect_typed_rejections(const MappedText& text, TypedCandidates& candidates) {
    const auto& document = candidates.document;
    auto& rejected = candidates.rejected;
    const auto calendar = collect_calendar_ranges(text, candidates, true);
    const auto protect = [&](std::size_t begin, std::size_t end, CandidateSurfaceKind kind) {
        if (calendar.overlaps({begin, end - begin}))
            return;
        const auto admission = scan_admission(document, document.span_from_bytes(begin, end), kind);
        if (admission.fragment)
            return;
        const auto span = document.span_from_codepoints(admission.begin, admission.end);
        const SourceRange range{span.byte_begin, span.byte_end - span.byte_begin};
        if (admission.complete())
            candidates.typed_cores.push_back(range);
        else
            rejected.insert(range);
    };
    scan_quantities(text.text, {".", patterns().measurement_suffix}, [&](const Quantity& match) {
        protect(match.number.begin, match.unit_end, CandidateSurfaceKind::Unit);
    });
    scan_dollars(text.text, [&](NumericLiteral token) {
        protect(token.begin - 1, token.end, CandidateSurfaceKind::Currency);
        // Grouped values collapse before formatting but are still visible
        // during admission. The whole surface may outlive its short prefix.
        const auto grouped = grouped_literal_end(text.text, token.begin, DigitGrouping::Comma);
        if (grouped)
            protect(token.begin - 1, grouped, CandidateSurfaceKind::Currency);
    });
}

MappedText normalize(MappedText text, WarningSink& warnings, ProtectedSpans protected_spans) {
    if (std::regex_search(text.text, english::patterns().date)) {
        text = replace_matches(
            text,
            english::patterns().date,
            [&](const std::smatch& match, const MappedText& source) {
                long long day = 0, year_value = 0;
                const auto month = month_number(match[1].str());
                if (!try_parse_long(match[2].str(), day) ||
                    !try_parse_long(match[3].str(), year_value) ||
                    !valid_calendar_date(
                        month, static_cast<int>(day), static_cast<int>(year_value))) {
                    add_warning(warnings,
                                WarningCode::UnresolvedNumber,
                                "Unable to parse English calendar date",
                                source,
                                match);
                    return match.str();
                }
                return match[1].str() + " " + ordinal(day) + ", " + year(year_value);
            });
    }
    if (std::regex_search(text.text, english::patterns().year_context)) {
        text = replace_matches(text,
                               english::patterns().year_context,
                               [&](const std::smatch& match, const MappedText&) {
                                   long long year_value = 0;
                                   if (!try_parse_long(match[2].str(), year_value) ||
                                       !supported_year(year_value))
                                       return match.str();
                                   return match[1].str() + " " + year(year_value);
                               });
    }
    text = technical::protect_numeric_candidates(std::move(text), warnings, protected_spans);
    text = technical::protect(std::move(text), protected_spans);
    text = protect_malformed_numeric_candidates(
        std::move(text), warnings, protected_spans, admission_rules());
    text = collapse_grouped_numbers(text, DigitGrouping::Comma);
    text = collapse_grouped_numbers(text, DigitGrouping::Space);
    // Keep diagnostic order: decimal dollars precede integer dollars.
    text = replace_dollars(text, warnings, true);
    text = replace_dollars(text, warnings, false);
    text = replace_delimited_numbers(
        text, DelimitedForm::Ordinal, [&](NumericLiteral token, std::size_t end) {
            long long value = 0;
            const auto suffix = text.text.substr(token.end, end - token.end);
            if (text.text[token.begin] == '-' || !try_parse_long(token.integer(text.text), value) ||
                suffix != ordinal_suffix(value)) {
                warnings.add(WarningCode::UnresolvedNumber,
                             "Unable to parse English ordinal",
                             text.source_range(token.begin, end));
                return text.text.substr(token.begin, end - token.begin);
            }
            return ordinal(value);
        });
    text = replace_percentages(text, ".", [&](NumericLiteral token, std::size_t end) {
        const auto value = text.text.substr(token.begin, token.integer_end - token.begin);
        long long integer = 0;
        if (!try_parse_long(value, integer)) {
            warnings.add(WarningCode::UnresolvedNumber,
                         "Unable to parse English percent",
                         text.source_range(token.begin, end));
            return text.text.substr(token.begin, end - token.begin);
        }
        auto spoken = number_for_token(value, integer);
        if (token.decimal())
            spoken += " point " + digits(text.text.substr(token.integer_end + 1,
                                                          token.end - token.integer_end - 1));
        return spoken + " percent";
    });
    text = replace_numeric_matches(
        text, english::patterns().time, [&](const std::smatch& match, const MappedText& source) {
            long long h = 0, m = 0;
            if (!try_parse_long(match[1].str(), h) || !try_parse_long(match[2].str(), m) ||
                h > 23 || m > 59) {
                add_warning(warnings,
                            WarningCode::UnresolvedNumber,
                            "Invalid English clock time",
                            source,
                            match);
                return match.str();
            }
            return number(h) + (h == 1 ? " hour " : " hours ") + number(m) +
                   (m == 1 ? " minute" : " minutes");
        });
    text =
        replace_quantities(text, {".", patterns().measurement_suffix}, [&](const Quantity& match) {
            const auto value = match.number.integer(text.text);
            long long n = 0;
            if (!try_parse_long(value, n)) {
                warnings.add(WarningCode::UnresolvedNumber,
                             "Unable to parse English measurement",
                             text.source_range(match.number.begin, match.unit_end));
                return match.original(text.text);
            }
            const auto fraction = match.number.fraction(text.text);
            const auto unit = match.unit(text.text);
            const bool singular = n == 1 || n == -1;
            const auto unit_name = [&](bool singular_form) {
                return unit == "kg" || unit.find("kilogram") == 0
                           ? (singular_form ? "kilogram" : "kilograms")
                       : unit == "km" || unit.find("kilomet") == 0
                           ? (singular_form ? "kilometer" : "kilometers")
                       : unit == "m" || unit == "meter" || unit == "meters" || unit == "metres"
                           ? (singular_form ? "meter" : "meters")
                       : unit == "cm" || unit.find("centimet") == 0
                           ? (singular_form ? "centimeter" : "centimeters")
                       : unit == "mm" || unit.find("millimet") == 0
                           ? (singular_form ? "millimeter" : "millimeters")
                       : unit == "MB" ? (singular_form ? "megabyte" : "megabytes")
                                      : (singular_form ? "gigabyte" : "gigabytes");
            };
            const auto spoken_unit = unit_name(fraction.empty() && singular);
            auto spoken = number_for_token(value, n);
            if (!fraction.empty())
                spoken += " point " + digits(fraction);
            return spoken + " " + spoken_unit + match.delimiter(text.text);
        });
    text = replace_delimited_numbers(
        text, DelimitedForm::Decimal, [&](NumericLiteral token, std::size_t end) {
            const auto value = token.integer(text.text);
            long long integer = 0;
            if (!try_parse_long(value, integer)) {
                warnings.add(WarningCode::UnresolvedNumber,
                             "Unable to parse English decimal",
                             text.source_range(token.begin, end));
                return text.text.substr(token.begin, end - token.begin);
            }
            return number_for_token(value, integer) + " point " + digits(token.fraction(text.text));
        });
    text = replace_generic_numbers(text, [&](const Utf8Document&, SourceRange token) {
        return number_or_original(text.text.substr(token.offset, token.length),
                                  warnings,
                                  text.source_range(token.offset, token.offset + token.length));
    });
    return technical::restore(std::move(text), protected_spans);
}

} // namespace tts_front::detail::english
