#include "tts_front/core/numeric_scanner.hpp"
#include "tts_front/core/utf8_document.hpp"
#include "tts_front/language/russian/admission.hpp"

#include <algorithm>
#include <iostream>
#include <regex>
#include <string>
#include <vector>

namespace {

using tts_front::detail::SourceRange;
using tts_front::detail::Utf8Document;

std::vector<SourceRange> reference_ranges(const std::string& input, const std::regex& pattern) {
    std::vector<SourceRange> ranges;
    for (std::sregex_iterator it(input.begin(), input.end(), pattern), end; it != end; ++it)
        ranges.push_back(
            {static_cast<std::size_t>(it->position()), static_cast<std::size_t>(it->length())});
    return ranges;
}

std::vector<SourceRange> production_ranges(const Utf8Document& document, const bool currency) {
    std::vector<SourceRange> ranges;
    for (std::size_t point = 0; point < document.points.size(); ++point) {
        if (!tts_front::detail::is_numeric_surface_start(document, point))
            continue;
        const auto end =
            currency ? tts_front::detail::russian::scan_admission_currency_at(document, point)
                     : tts_front::detail::russian::scan_admission_measurement_at(document, point);
        if (end == 0)
            continue;
        const auto begin = document.points[point].offset;
        const auto finish = document.span_from_codepoints(0, end).byte_end;
        ranges.push_back({begin, finish - begin});
        point = end - 1;
    }
    return ranges;
}

bool equal_ranges(const std::vector<SourceRange>& left, const std::vector<SourceRange>& right) {
    return left.size() == right.size() &&
           std::equal(left.begin(), left.end(), right.begin(), [](const auto& a, const auto& b) {
               return a.offset == b.offset && a.length == b.length;
           });
}

} // namespace

int main() {
    const std::string kg = "\xD0\xBA\xD0\xB3";
    const std::string rub = "\xD1\x80\xD1\x83\xD0\xB1";
    const std::string measurement_pattern = "(-?\\d+(?:[.,][0-9]+)?\\s*(?:" + kg + "|GB|MB))";
    const std::string currency_pattern = "(-?\\d+(?:[.,][0-9]+)?\\s*(?:" + rub + "лей|" + rub +
                                         "ля|" + rub + "ль|" + rub +
                                         ")(?:\\.{1,3})?(?![A-Za-zА-Яа-яЁё0-9_]))";
    const std::regex measurement(measurement_pattern);
    const std::regex currency(currency_pattern);
    const std::vector<std::string> cases = {"-2 " + kg,
                                            "+2 " + kg,
                                            "\xE2\x88\x92"
                                            "2 " +
                                                kg,
                                            "2 " + kg,
                                            "2 " + kg + "foo",
                                            "2 " + kg + "2",
                                            "2 " + kg + "задача",
                                            "2 мfoo",
                                            "2 м2",
                                            "2 мзадача",
                                            "2\n" + kg,
                                            "2 " + rub + ".x",
                                            "2 " + rub + "..x",
                                            "2 " + rub + "\xCC\x81",
                                            "2 " + kg +
                                                "\xCC\x81"
                                                "a",
                                            "1  250,50 " + rub + ".",
                                            "1\t 250,50 " + rub + ".",
                                            "1 250,50 " + rub + "."};
    std::size_t case_index = 0;
    for (const auto& input : cases) {
        const Utf8Document document(input);
        const auto expected_measurement = reference_ranges(input, measurement);
        const auto actual_measurement = production_ranges(document, false);
        const auto expected_currency = reference_ranges(input, currency);
        const auto actual_currency = production_ranges(document, true);
        if (!document.valid || !equal_ranges(expected_measurement, actual_measurement) ||
            !equal_ranges(expected_currency, actual_currency)) {
            std::cerr << "parity mismatch case=" << case_index << " input bytes=" << input.size()
                      << " measurement=" << expected_measurement.size() << "/"
                      << actual_measurement.size() << " currency=" << expected_currency.size()
                      << "/" << actual_currency.size() << '\n';
            return 1;
        }
        ++case_index;
    }
    return 0;
}
