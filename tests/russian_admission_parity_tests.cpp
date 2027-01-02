#include "tts_front/core/numeric_scanner.hpp"
#include "tts_front/core/utf8_document.hpp"
#include "tts_front/language/russian/admission.hpp"

#include <algorithm>
#include <iostream>
#include <regex>
#include <string>
#include <string_view>
#include <vector>

namespace {

using tts_front::detail::AdmissionCursor;
using tts_front::detail::CandidateSurfaceKind;
using tts_front::detail::SourceRange;
using tts_front::detail::Utf8Document;
using namespace tts_front::detail::russian;

// Exact byte regexes from af3bbc480901b7ac1ace943c0a5b1ba654235ddc.
const std::regex measurement{
    R"((-?\d+(?:[.,][0-9]+)?)\s*(километров|километра|километр|км|килограммов|килограмма|килограмм|кг|kg|сантиметров|сантиметра|сантиметр|см|миллиметров|миллиметра|миллиметр|мм|ГБ|МБ|GB|MB|м(?![А-Яа-яЁёA-Za-z0-9_])))"};
const std::regex currency{
    R"((-?\d+(?:[.,][0-9]+)?)\s*(рублей|рубля|рубль|руб)(?:\.{1,3})?(?![А-Яа-яЁёA-Za-z0-9_]))"};
const std::regex unsupported_currency{
    R"((?:(?:(?:\+|−)\d+(?:[.,][0-9]+)?|-?\d+,[0-9]{3,}|(?:\+|-|−)?\d{1,3}(?:[ \t]\d{3})+,[0-9]+)\s*(?:рублей|рубля|рубль|руб)(?:\.{1,3})?|(?:\+|-|−)?(?:\d{1,3}(?:[ \t]\d{3})+,[0-9]+|[0-9]+(?:[.,][0-9]+)?)\s*₽))"};
const std::regex percent{R"(-?\d+(?:[.,][0-9]+)?\s*%)"};

std::vector<SourceRange> reference_ranges(const std::string& input, const std::regex& pattern) {
    std::vector<SourceRange> ranges;
    for (std::sregex_iterator it(input.begin(), input.end(), pattern), end; it != end; ++it)
        ranges.push_back(
            {static_cast<std::size_t>(it->position()), static_cast<std::size_t>(it->length())});
    return ranges;
}

std::size_t
reference_end(const std::string_view input, const std::size_t offset, const std::regex& pattern) {
    std::cmatch match;
    return std::regex_search(input.data() + offset,
                             input.data() + input.size(),
                             match,
                             pattern,
                             std::regex_constants::match_continuous)
               ? offset + static_cast<std::size_t>(match.length())
               : 0;
}

std::vector<SourceRange> expand_reference_currency(const Utf8Document& document,
                                                   const std::vector<SourceRange>& raw) {
    using tts_front::detail::codepoint_index_at_or_after;
    using tts_front::detail::scan_admission;
    std::vector<SourceRange> ranges;
    for (const auto& core : raw) {
        const auto boundary = codepoint_index_at_or_after(document, core.offset + core.length);
        const auto end = scan_admission(document, boundary, CandidateSurfaceKind::Currency).end;
        const auto finish =
            document.span_from_codepoints(boundary, std::max(boundary, end)).byte_end;
        if (!ranges.empty() && core.offset < ranges.back().offset + ranges.back().length) {
            auto& previous = ranges.back();
            previous.length = std::max(previous.offset + previous.length, finish) - previous.offset;
        } else {
            ranges.push_back({core.offset, finish - core.offset});
        }
    }
    return ranges;
}

struct Checks {
    struct RubleExpectation {
        std::size_t start;
        std::size_t window;
        std::size_t refusal;
    };

    std::size_t cases = 0;
    std::size_t failures = 0;

    void ranges(const std::string_view test,
                const std::string_view input,
                const std::vector<SourceRange>& expected,
                const std::vector<SourceRange>& actual) {
        if (expected.size() == actual.size() &&
            std::equal(expected.begin(), expected.end(), actual.begin(), [](auto a, auto b) {
                return a.offset == b.offset && a.length == b.length;
            }))
            return;
        if (failures++ >= 24)
            return;
        std::cerr << test << " case=" << cases << " input=[" << input << "] expected";
        for (const auto& range : expected)
            std::cerr << ' ' << range.offset << ':' << range.length;
        std::cerr << " actual";
        for (const auto& range : actual)
            std::cerr << ' ' << range.offset << ':' << range.length;
        std::cerr << '\n';
    }

    void endpoint(const std::string_view test,
                  const std::string_view input,
                  const std::size_t expected,
                  const std::size_t actual) {
        if (expected != actual && failures++ < 24)
            std::cerr << test << " case=" << cases << " input=[" << input << "] expected "
                      << expected << " actual " << actual << '\n';
    }

    void check(const std::string& input,
               const std::size_t begin = 0,
               const std::vector<RubleExpectation>& new_currency_contract = {}) {
        ++cases;
        const Utf8Document document(input);
        auto expected_unsupported = reference_ranges(input, unsupported_currency);
        auto expected_cores = reference_ranges(input, currency);
        auto expected_currency = reference_end(input, begin, currency);
        for (const auto& test : new_currency_contract) {
            // These rows explicitly prescribe no accepted core and either
            // a complete refusal or no currency candidate. All other
            // amounts in the input still use the frozen regex oracle.
            const auto replace = [&](std::vector<SourceRange>& ranges, std::size_t length) {
                const auto first =
                    std::lower_bound(ranges.begin(),
                                     ranges.end(),
                                     test.start,
                                     [](const SourceRange& range, std::size_t offset) {
                                         return range.offset < offset;
                                     });
                const auto last =
                    std::lower_bound(first,
                                     ranges.end(),
                                     test.start + test.window,
                                     [](const SourceRange& range, std::size_t offset) {
                                         return range.offset < offset;
                                     });
                const auto at = ranges.erase(first, last);
                if (length)
                    ranges.insert(at, {test.start, length});
            };
            replace(expected_cores, 0);
            replace(expected_unsupported, test.refusal);
            if (test.start == begin)
                expected_currency = 0;
        }
        ranges("measurement",
               input,
               reference_ranges(input, measurement),
               scan_admission_measurements(document));
        ranges("currency", input, expected_cores, scan_admission_currencies(document));
        ranges("unsupported core",
               input,
               expected_unsupported,
               scan_unsupported_currency_cores(document));
        ranges("unsupported expanded",
               input,
               expand_reference_currency(document, expected_unsupported),
               scan_unsupported_currency(document));

        const auto point = tts_front::detail::codepoint_index_at_or_after(document, begin);
        const auto byte_end = [&](const std::size_t end) {
            return end == 0 ? 0 : document.span_from_codepoints(point, end).byte_end;
        };
        const auto expected_measurement = reference_end(input, begin, measurement);
        const auto expected_percent = reference_end(input, begin, percent);
        endpoint("anchored measurement",
                 input,
                 expected_measurement,
                 byte_end(scan_admission_measurement_at(document, point)));
        endpoint("anchored currency",
                 input,
                 expected_currency,
                 byte_end(scan_admission_currency_at(document, point)));
        const auto expected_genitive =
            std::max({expected_measurement, expected_currency, expected_percent});
        const auto genitive = classify_genitive_surface(document, point, false);
        endpoint("genitive endpoint", input, expected_genitive, genitive.end);
        const auto expected_kind = expected_percent != 0 && expected_percent == expected_genitive
                                       ? CandidateSurfaceKind::Percent
                                       : CandidateSurfaceKind::Contextual;
        endpoint("genitive kind",
                 input,
                 static_cast<std::size_t>(expected_kind),
                 static_cast<std::size_t>(genitive.kind));
    }

    void nested(const std::string& input) {
        using namespace tts_front::detail;
        const Utf8Document document(input);
        for (const auto kind : {CandidateSurfaceKind::Currency,
                                CandidateSurfaceKind::Unit,
                                CandidateSurfaceKind::Contextual}) {
            AdmissionCursor typed(document), surfaces(document);
            for (std::size_t point = 0; point <= document.points.size(); ++point) {
                const auto compare = [&](const AdmissionResult& a, const AdmissionResult& b) {
                    if ((a.kind != b.kind || a.begin != b.begin || a.base_end != b.base_end ||
                         a.end != b.end || a.outcome != b.outcome) &&
                        failures++ < 24)
                        std::cerr << "admission parity at " << point << " in " << input << '\n';
                };
                compare(scan_admission(document, point, kind),
                        scan_admission(document, point, kind, &typed));
                if (!is_numeric_surface_start(document, point))
                    continue;
                const auto candidate = scan_candidate_surface(document, point, kind);
                compare(scan_admission(document, candidate, kind),
                        scan_admission(document, candidate, kind, &surfaces));
            }
        }
    }
};

} // namespace

int main() {
    Checks checks;
    for (const auto* first : {"+1руб", "−1₽", "+1 234,5 руб.", "1кг", "$1", "$-1", "0001"})
        for (const auto* connector : {"+", "/", " / ", " #", " % ", " $", "./", "; "})
            for (const auto* last : {"2 руб./4", "2₽́", "2кг / 3кг", "3,4 $5", "2кѓ слово"})
                checks.nested(std::string(first) + connector + last + "; 5");
    const std::string nested = "+1руб+2 руб./4";
    const Utf8Document document(nested);
    checks.ranges(
        "nested core", nested, {{0, 8}, {8, 10}}, scan_unsupported_currency_cores(document));
    checks.ranges("nested expansion", nested, {{0, 20}}, scan_unsupported_currency(document));
    constexpr std::string_view prefix = "OpenAI: после ";
    for (const auto* unit :
         {"километров", "километра",   "километр",   "км",          "килограммов", "килограмма",
          "килограмм",  "кг",          "kg",         "сантиметров", "сантиметра",  "сантиметр",
          "см",         "миллиметров", "миллиметра", "миллиметр",   "мм",          "ГБ",
          "МБ",         "GB",          "MB",         "м",           "рублей",      "рубля",
          "рубль",      "руб",         "₽",          "метров",      "рубежей"}) {
        for (const auto* sign : {"", "-", "+", "−"}) {
            for (const auto* tail : {"",
                                     "_",
                                     "2",
                                     "xyz",
                                     "а",
                                     "ё",
                                     "é",
                                     "‧",
                                     "́",
                                     "́а",
                                     "́ слово",
                                     " /4",
                                     "...x",
                                     "; 4"}) {
                const auto input = std::string(sign) + "2 " + unit + tail;
                const std::string_view word = unit;
                const std::string_view ending = tail;
                const bool short_form = word == "руб";
                const bool full_form = word == "рублей" || word == "рубля" || word == "рубль";
                const bool ordinary =
                    word == "рубежей" ||
                    (short_form && (ending == "а" || ending == "ё" || ending == "́а"));
                const bool attached = ending == "_" || ending == "2" || ending == "xyz" ||
                                      ending == "а" || ending == "ё" || ending == "é" ||
                                      ending == "...x";
                const bool marked = ending == "́" || ending == "́а" || ending == "́ слово";
                const bool unsupported_sign =
                    std::string_view(sign) == "+" || std::string_view(sign) == "−";
                if (!ordinary && (short_form || full_form) && (attached || marked)) {
                    // The grapheme-bearing forms have a dedicated combining
                    // protector; only an unsupported sign belongs in the raw
                    // currency refusal index for those rows.
                    const auto word_bytes =
                        (marked && ending == "́ слово")
                            ? std::string_view("́").size() + input.size() - ending.size()
                            : input.size();
                    const auto refusal =
                        attached || unsupported_sign || ending == "́а" ? word_bytes : 0;
                    checks.check(input, 0, {{0, input.size(), refusal}});
                    checks.check(std::string(prefix) + input + "; из 5 кг и 8 ₽",
                                 prefix.size(),
                                 {{prefix.size(), input.size(), refusal}});
                } else {
                    checks.check(input);
                    checks.check(std::string(prefix) + input + "; из 5 кг и 8 ₽", prefix.size());
                }
            }
        }
    }
    for (const auto* suffix : {"кг", "м", "руб.", "₽", "%"}) {
        for (const auto* sign : {"", "-", "+", "−"}) {
            for (const auto* space : {"", " ", "\t", "\n", "\r", "\f", "\v", " \t\n", " "}) {
                for (const auto* number : {"2",
                                           "2,50",
                                           "2.50",
                                           "2,123",
                                           "1 001",
                                           "1 001 001",
                                           "1 001,5",
                                           "1\t001,5",
                                           "1  001,5",
                                           "1\t 001,5",
                                           "1234 001,5",
                                           "1 1001,5",
                                           "1 001,1,234",
                                           "1e+x1e+x2",
                                           "1e+2",
                                           "2..3",
                                           "2.,3"}) {
                    checks.check(std::string(sign) + number + space + suffix);
                }
            }
        }
    }
    for (const std::string_view bad : {"2 руб.x", "2 руб..x", "2 руб...x", "2 руб....x"})
        checks.check(std::string(bad), 0, {{0, bad.size(), bad.size()}});
    checks.check("2 руб.́ /4",
                 0,
                 {{0, std::string_view("2 руб.́ /4").size(), std::string_view("2 руб.́").size()}});
    constexpr std::string_view three = "2 кг; ";
    constexpr std::string_view four = "2 кг; 3 рубӄ; ";
    checks.check(
        "2 кг; 3 рубӄ; 4 рубš",
        0,
        {{three.size(), std::string_view("3 рубӄ").size(), 0},
         {four.size(), std::string_view("4 рубš").size(), std::string_view("4 рубš").size()}});
    for (const auto* input : {"1 001,5 ₽/4 ₽",
                              "+3 руб... /4 ₽",
                              "1 001 ₽; 2 ₽",
                              "1 001,1,234 руб.; 8 ₽",
                              "12 345 678 901,5 ₽",
                              "+1 234,5 руб. /4; 4 попытки",
                              "1234 001 001,5 ₽",
                              "12 кг34 руб.#56 ₽; 7",
                              "1 001 ₽ 4 ₽",
                              "2 ₽́ /4; 3 руб.. 5 ₽"}) {
        checks.check(input);
    }
    // Complete genitive classifier results from the pinned base, including
    // its original source offsets after projecting away combining marks.
    struct ProjectionCase {
        std::string_view suffix;
        std::size_t end;
        CandidateSurfaceKind kind = CandidateSurfaceKind::Contextual;
    };
    for (const auto& test : {ProjectionCase{"2́ кг", 19},
                             ProjectionCase{"2́ руб...", 24},
                             ProjectionCase{"2 руб́...x", 0},
                             ProjectionCase{"2́%", 15, CandidateSurfaceKind::Percent},
                             ProjectionCase{"2 кѓа", 19},
                             ProjectionCase{"2 м́а", 0},
                             ProjectionCase{"2́ руб.́ /4", 24},
                             ProjectionCase{"2 руб.́ /4", 22},
                             ProjectionCase{"2́ неведомое", 0},
                             ProjectionCase{"2́ 001 ₽", 0}}) {
        constexpr std::string_view governor = "после ";
        const auto input = std::string(governor) + std::string(test.suffix);
        const Utf8Document document(input);
        const auto point =
            tts_front::detail::codepoint_index_at_or_after(document, governor.size());
        const auto actual = classify_genitive_surface(document, point, true);
        checks.endpoint("projected genitive endpoint", input, test.end, actual.end);
        checks.endpoint("projected genitive kind",
                        input,
                        static_cast<std::size_t>(test.kind),
                        static_cast<std::size_t>(actual.kind));
    }
    std::cout << checks.cases
              << " inputs, eight comparisons per input, plus genitive projections\n";
    if (checks.failures != 0)
        std::cerr << checks.failures << " parity failures\n";
    return checks.failures != 0;
}
