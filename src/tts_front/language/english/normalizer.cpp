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
    MatchDocument pass(input);
    std::vector<SourceEdit> edits;
    scan_dollars(input.text, [&](NumericLiteral token) {
        if (token.decimal() != decimal)
            return;
        const auto begin = token.begin - 1;
        if (overlaps_preserved_range(input, begin, token.end))
            return;
        const auto& document = pass.get();
        if (!document.valid)
            return;
        auto result = input.text.substr(begin, token.end - begin);
        if (scan_admission(document, document.span_from_bytes(begin, token.end)).complete()) {
            if (const auto spoken =
                    dollar_amount(token.integer(input.text), token.fraction(input.text)))
                result = *spoken;
            else
                warnings.add(WarningCode::UnresolvedNumber,
                             "Unable to parse English currency",
                             input.source_range(begin, token.end));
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
    MatchDocument pass(input);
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
        const auto& document = pass.get();
        if (!document.valid)
            return input;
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

enum class CalendarForm { Date, Year, Range };

struct CalendarFields {
    std::size_t begin;
    std::size_t prefix_end;
    std::size_t first;
    std::size_t year;
    std::size_t end;
};

// Match only a fixed lexical anchor. Required whitespace and digit fields
// retain their byte extents without putting a run on the regex stack.
std::vector<CalendarFields> calendar_fields(const std::string& input, CalendarForm form) {
    const auto& pattern = form == CalendarForm::Date   ? patterns().month
                          : form == CalendarForm::Year ? patterns().year_governor
                                                       : patterns().range_governor;
    std::vector<CalendarFields> matches;
    for (std::sregex_iterator it(input.begin(), input.end(), pattern), end; it != end; ++it) {
        const auto begin = static_cast<std::size_t>(it->position());
        const auto prefix_end = begin + it->length();
        const auto first = skip_numeric_space(input, prefix_end);
        if (first == prefix_end)
            continue;
        auto year = first;
        if (form == CalendarForm::Date) {
            const auto comma = scan_digits_end(input, first);
            if (comma == first || comma - first > 2 || comma == input.size() || input[comma] != ',')
                continue;
            year = skip_numeric_space(input, comma + 1);
            if (year == comma + 1)
                continue;
        } else if (form == CalendarForm::Range) {
            const auto last = scan_digits_end(input, first);
            if (last - first != 4)
                continue;
            const auto to = skip_numeric_space(input, last);
            if (to == last || to + 2 > input.size() || (input[to] != 't' && input[to] != 'T') ||
                (input[to + 1] != 'o' && input[to + 1] != 'O'))
                continue;
            year = skip_numeric_space(input, to + 2);
            if (year == to + 2)
                continue;
        }
        const auto finish = scan_digits_end(input, year);
        if (finish - year == 4)
            matches.push_back({begin, prefix_end, first, year, finish});
    }
    return matches;
}

bool parse_date(const std::string& input,
                const CalendarFields& date,
                long long& day,
                long long& year_value) {
    const auto month = month_number(input.substr(date.begin, date.prefix_end - date.begin));
    const auto comma = scan_digits_end(input, date.first);
    return try_parse_long(input.substr(date.first, comma - date.first), day) &&
           try_parse_long(input.substr(date.year, 4), year_value) &&
           valid_calendar_date(month, static_cast<int>(day), static_cast<int>(year_value));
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
    for (const auto& date : calendar_fields(text.text, CalendarForm::Date)) {
        long long day = 0, year_value = 0;
        admit(date.begin, date.end, parse_date(text.text, date, day, year_value));
    }
    // Year ranges have no approved spoken form.
    for (const auto& range : calendar_fields(text.text, CalendarForm::Range))
        admit(range.first, range.end, false);
    for (const auto& match : calendar_fields(text.text, CalendarForm::Year)) {
        long long year_value = 0;
        if (try_parse_long(text.text.substr(match.year, 4), year_value) &&
            supported_year(year_value))
            admit(match.year, match.end, true);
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
    for (auto form : {CalendarForm::Date, CalendarForm::Year}) {
        std::vector<SourceEdit> edits;
        for (const auto& match : calendar_fields(text.text, form)) {
            if (overlaps_preserved_range(text, match.begin, match.end))
                continue;
            const auto prefix = text.text.substr(match.begin, match.prefix_end - match.begin);
            auto spoken = text.text.substr(match.begin, match.end - match.begin);
            long long year_value = 0;
            if (form == CalendarForm::Date) {
                long long day = 0;
                if (parse_date(text.text, match, day, year_value))
                    spoken = prefix + " " + ordinal(day) + ", " + year(year_value);
                else
                    warnings.add(WarningCode::UnresolvedNumber,
                                 "Unable to parse English calendar date",
                                 text.source_range(match.begin, match.end));
            } else if (try_parse_long(text.text.substr(match.year, 4), year_value) &&
                       supported_year(year_value)) {
                spoken = prefix + " " + year(year_value);
            }
            edits.push_back({match.begin, match.end, std::move(spoken)});
        }
        if (!edits.empty())
            text = apply_source_edits(text, std::move(edits));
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
            spoken += " point " + digits(token.fraction(text.text));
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
            return measurement(value, n, match.number.fraction(text.text), match.unit(text.text)) +
                   match.delimiter(text.text);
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
