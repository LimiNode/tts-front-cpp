#include "tts_front/language/english.hpp"
#include "tts_front/language/english/numbers.hpp"
#include "tts_front/language/english/patterns.hpp"
#include "tts_front/language/mixed_numeric.hpp"
#include "tts_front/normalization/admission.hpp"

#include <optional>
#include <regex>
#include <string>
#include <string_view>
#include <vector>

namespace tts_front::detail::english {
namespace {

MixedQuantityPattern candidate_pattern() {
    static const std::regex units{
        R"((?:kilometers|kilometres|kilometer|kilometre|km|kilogram|kilograms|kg|meters|metres|meter|m|centimeters|centimetres|centimeter|cm|millimeters|millimetres|millimeter|mm|GB|MB)(?=[^A-Za-z0-9_]|$))"};
    return {".", "$", units};
}

MixedQuantityPattern malformed_pattern() {
    static const std::regex units{
        R"((?:kilometers|kilometres|kilometer|kilometre|km|kilogram|kilograms|kg|meters|metres|meter|m|centimeters|centimetres|centimeter|cm|millimeters|millimetres|millimeter|mm))"};
    return {".", "$+", units};
}

std::optional<std::string> format(std::string_view candidate) {
    const auto match = parse_mixed_quantity(candidate, candidate_pattern());
    if (!match)
        return std::nullopt;
    const auto& token = match->number;
    const auto integer_text = candidate.substr(token.begin, token.integer_end - token.begin);
    long long integer = 0;
    if (!try_parse_long(integer_text, integer))
        return std::nullopt;
    const auto fraction =
        token.decimal() ? candidate.substr(token.integer_end + 1, token.end - token.integer_end - 1)
                        : std::string_view{};
    if (match->unit.empty()) {
        if (token.decimal()) {
            long long cents = 0;
            if (fraction.size() > 2 || !try_parse_long(fraction, cents))
                return std::nullopt;
            if (fraction.size() == 1)
                cents *= 10;
            return number_for_token(integer_text, integer) +
                   (integer == 1 ? " dollar " : " dollars ") + number(cents) +
                   (cents == 1 ? " cent" : " cents");
        }
        return number_for_token(integer_text, integer) + (integer == 1 ? " dollar" : " dollars");
    }
    const auto unit = match->unit;
    const auto number_text = candidate.substr(token.begin, token.end - token.begin);
    std::string spoken = number_for_token(number_text, integer);
    if (!fraction.empty())
        spoken += " point " + digits(std::string(fraction));
    const bool singular = fraction.empty() && (integer == 1 || integer == -1);
    const auto unit_name =
        unit == "kg" || unit.find("kilogram") == 0  ? (singular ? "kilogram" : "kilograms")
        : unit == "km" || unit.find("kilomet") == 0 ? (singular ? "kilometer" : "kilometers")
        : unit == "m" || unit == "meter" || unit == "meters" || unit == "metres"
            ? (singular ? "meter" : "meters")
        : unit == "cm" || unit.find("centimet") == 0 ? (singular ? "centimeter" : "centimeters")
        : unit == "mm" || unit.find("millimet") == 0 ? (singular ? "millimeter" : "millimeters")
        : unit == "MB"                               ? (singular ? "megabyte" : "megabytes")
                                                     : (singular ? "gigabyte" : "gigabytes");
    spoken += std::string(" ") + unit_name;
    return spoken;
}

std::optional<std::string>
format_number(std::string_view candidate, std::string_view, const MappedText&, std::size_t) {
    long long value = 0;
    if (!try_parse_long(candidate, value))
        return std::nullopt;
    return number_for_token(candidate, value);
}

std::vector<MixedCandidateMatch> scan_candidate_matches(std::string_view text) {
    return scan_mixed_quantities(text, candidate_pattern(), MixedSearch::Candidate);
}

std::vector<MixedCandidateMatch> scan_malformed_matches(const Utf8Document& document) {
    return scan_mixed_quantities(document.bytes, malformed_pattern(), MixedSearch::Malformed);
}

} // namespace

const MixedLanguageRules& mixed_language_rules() {
    static const MixedLanguageRules rules{
        &scan_candidate_matches, &scan_malformed_matches, &format, &format_number};
    return rules;
}

} // namespace tts_front::detail::english
