#pragma once

#include <regex>
#include <string>

namespace tts_front::detail::russian {

struct Patterns {
    const std::regex date{R"(\b(\d{1,2})\.(\d{1,2})\.(\d{4})(?![0-9]))"};
    const std::regex year{R"(\b(\d{4})\s*г\.)"};
    const std::regex year_locative_context{R"((В|в)(\s+)((?:\+|-|−)?\d{4})(\s+году))"};
    const std::regex year_accusative_context{R"((За|за)(\s+)((?:\+|-|−)?\d{4})(\s+год))"};
    const std::regex year_locative_attached{R"((В|в)(\s+)((?:\+|-|−)?\d{4})(год(?:у|а)?))"};
    const std::regex year_accusative_attached{R"((За|за)(\s+)((?:\+|-|−)?\d{4})(год))"};
    const std::regex year_range_context{
        R"((С|с)(\s+)((?:\+|-|−)?\d{4})(\s+по\s+)((?:\+|-|−)?\d{4})(\s+год))"};
    const std::regex decimal_percent_suffix{R"((%)([^0-9]|$))"};
    static constexpr char rubles[] = "рублей|рубля|рубль|";
    static constexpr char measured[] =
        "километров|километра|километр|км|килограммов|килограмма|килограмм|кг|"
        "сантиметров|сантиметра|сантиметр|см|миллиметров|миллиметра|миллиметр|мм|ГБ|МБ|GB|MB|";
    const std::regex currency_decimal_suffix{std::string("(") + rubles +
                                             R"(руб)(\.\.\.(?![A-Za-z0-9])|[^0-9A-Za-z]|$))"};
    const std::regex currency_suffix{
        std::string("(") + rubles +
        R"(руб)(\.\.\.(?![А-Яа-яЁёA-Za-z0-9])|[^А-Яа-яЁёA-Za-z0-9]|$))"};
    const std::regex time{R"(\b(\d{1,2}):(\d{2})\b)"};
    const std::regex measurement_suffix{std::string("(") + measured +
                                        R"(м)([^А-Яа-яЁёA-Za-z0-9]|$))"};
    // Mixed cores do not consume the delimiter. Malformed discovery allows
    // lexical tails, except after the short forms руб[.] and м.
    const std::regex mixed_suffix{std::string("(?:") + rubles + R"(руб\.?|)" + measured +
                                  R"(м)(?=[^А-Яа-яЁёA-Za-z0-9_]|$))"};
    const std::regex malformed_suffix{std::string("(?:") + rubles + R"(руб\.?(?![А-Яа-яЁё])|)" +
                                      measured + R"(м(?![А-Яа-яЁёA-Za-z])))"};
    // Only the fixed lexical prefix is a pattern. Whitespace, signs and
    // unbounded magnitudes are scanned separately in both genitive passes.
    const std::regex decimal_governor{"до"};
    const std::regex genitive_governor{R"([Пп]осле|[Ии]з)"};
    const std::regex abbreviation_td{R"((^|[^A-Za-zА-Яа-яЁё])т\.д\.)"};
    const std::regex abbreviation_tp{R"((^|[^A-Za-zА-Яа-яЁё])т\.п\.)"};
};

const Patterns& patterns();

} // namespace tts_front::detail::russian
