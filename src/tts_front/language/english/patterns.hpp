#pragma once

#include <regex>
#include <string>

namespace tts_front::detail::english {

struct Patterns {
    const std::regex month{
        R"(\b(January|February|March|April|May|June|July|August|September|October|November|December))"};
    const std::regex range_governor{R"(\bfrom)", std::regex_constants::icase};
    const std::regex year_governor{R"(\b(in|from))", std::regex_constants::icase};
    const std::regex ordinal_ending{R"((st|nd|rd|th)\b)"};
    const std::regex time{R"(\b(\d{1,2}):(\d{2})\b)"};
    // The formatter and mixed discovery share the spelling order. Only
    // supported surfaces include storage units; malformed discovery does not.
    static constexpr char measured[] =
        "kilometers|kilometres|kilometer|kilometre|km|kilogram|kilograms|kg|meters|metres|meter|m|"
        "centimeters|centimetres|centimeter|cm|millimeters|millimetres|millimeter|mm";
    const std::regex measurement_suffix{std::string("(") + measured + R"(|GB|MB)([^A-Za-z0-9]|$))"};
    const std::regex mixed_suffix{std::string("(?:") + measured + R"(|GB|MB)(?=[^A-Za-z0-9_]|$))"};
    const std::regex malformed_suffix{measured};
};

const Patterns& patterns();

} // namespace tts_front::detail::english
