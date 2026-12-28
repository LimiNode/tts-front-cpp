#pragma once

#include <regex>

namespace tts_front::detail::english {

struct Patterns {
    const std::regex date{
        R"(\b(January|February|March|April|May|June|July|August|September|October|November|December)\s+([0-9]{1,2}),\s+([0-9]{4})(?![0-9]))"};
    const std::regex year_range_context{R"(\bfrom\s+([0-9]{4})\s+to\s+([0-9]{4})(?![0-9]))",
                                        std::regex_constants::icase};
    const std::regex year_context{R"(\b(in|from)\s+([0-9]{4})(?![0-9]))",
                                  std::regex_constants::icase};
    const std::regex ordinal_ending{R"((st|nd|rd|th)\b)"};
    const std::regex time{R"(\b(\d{1,2}):(\d{2})\b)"};
    const std::regex measurement_suffix{
        R"((kilometers|kilometres|kilometer|kilometre|km|kilogram|kilograms|kg|meters|metres|meter|m|centimeters|centimetres|centimeter|cm|millimeters|millimetres|millimeter|mm|GB|MB)([^A-Za-z0-9]|$))"};
};

const Patterns& patterns();

} // namespace tts_front::detail::english
