#include "tts_front/language/english.hpp"

namespace tts_front::detail::english {

std::string number(long long value) {
    static const char* const ones[] = {"zero",    "one",     "two",       "three",    "four",
                                       "five",    "six",     "seven",     "eight",    "nine",
                                       "ten",     "eleven",  "twelve",    "thirteen", "fourteen",
                                       "fifteen", "sixteen", "seventeen", "eighteen", "nineteen"};
    static const char* const tens[] = {
        "", "", "twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety"};
    if (value < 0)
        return "minus " + number(-value);
    if (value < 20)
        return ones[value];
    if (value < 100)
        return std::string(tens[value / 10]) +
               (value % 10 ? " " + std::string(ones[value % 10]) : "");
    if (value < 1000)
        return std::string(ones[value / 100]) + " hundred" +
               (value % 100 ? " " + number(value % 100) : "");
    if (value < 1000000)
        return number(value / 1000) + " thousand" +
               (value % 1000 ? " " + number(value % 1000) : "");
    if (value < 1000000000)
        return number(value / 1000000) + " million" +
               (value % 1000000 ? " " + number(value % 1000000) : "");
    return std::to_string(value);
}

std::string number_for_token(std::string_view token, long long value) {
    if (value == 0 && !token.empty() && token.front() == '-')
        return "minus zero";
    return number(value);
}

std::string measurement(std::string_view token,
                        long long value,
                        std::string_view fraction,
                        std::string_view unit) {
    auto spoken = number_for_token(token, value);
    if (!fraction.empty())
        spoken += " point " + digits(fraction);
    const bool singular = fraction.empty() && (value == 1 || value == -1);
    const auto name = unit == "kg" || unit.find("kilogram") == 0  ? "kilogram"
                      : unit == "km" || unit.find("kilomet") == 0 ? "kilometer"
                      : unit == "m" || unit == "meter" || unit == "meters" || unit == "metres"
                          ? "meter"
                      : unit == "cm" || unit.find("centimet") == 0 ? "centimeter"
                      : unit == "mm" || unit.find("millimet") == 0 ? "millimeter"
                      : unit == "MB"                               ? "megabyte"
                                                                   : "gigabyte";
    return spoken + " " + name + (singular ? "" : "s");
}

std::optional<std::string> dollar_amount(std::string_view token, std::string_view fraction) {
    long long dollars = 0, cents = 0;
    if (!try_parse_long(token, dollars) || fraction.size() > 2 ||
        (!fraction.empty() && !try_parse_long(fraction, cents)))
        return std::nullopt;
    auto spoken = number_for_token(token, dollars) + (dollars == 1 ? " dollar" : " dollars");
    if (!fraction.empty()) {
        if (fraction.size() == 1)
            cents *= 10;
        spoken += " " + number(cents) + (cents == 1 ? " cent" : " cents");
    }
    return spoken;
}

std::string year(long long value) {
    if (value >= 1000 && value < 2000)
        return number(value / 100) + " " + (value % 100 ? number(value % 100) : "hundred");
    return number(value);
}

const char* ordinal_suffix(long long value) {
    const auto last_two = value % 100;
    if (last_two >= 11 && last_two <= 13)
        return "th";
    switch (value % 10) {
    case 1:
        return "st";
    case 2:
        return "nd";
    case 3:
        return "rd";
    default:
        return "th";
    }
}

std::string ordinal(long long value) {
    if (value < 0)
        return "minus " + ordinal(-value);
    if (value == 0)
        return "zeroth";
    static const char* const under_twenty[] = {
        "",          "first",     "second",      "third",      "fourth",
        "fifth",     "sixth",     "seventh",     "eighth",     "ninth",
        "tenth",     "eleventh",  "twelfth",     "thirteenth", "fourteenth",
        "fifteenth", "sixteenth", "seventeenth", "eighteenth", "nineteenth"};
    static const char* const tens[] = {"",
                                       "",
                                       "twentieth",
                                       "thirtieth",
                                       "fortieth",
                                       "fiftieth",
                                       "sixtieth",
                                       "seventieth",
                                       "eightieth",
                                       "ninetieth"};
    if (value < 20)
        return under_twenty[value];
    if (value < 100)
        return value % 10 == 0 ? tens[value / 10]
                               : number(value / 10 * 10) + " " + under_twenty[value % 10];
    if (value < 1000)
        return value % 100 == 0 ? number(value / 100) + " hundredth"
                                : number(value / 100) + " hundred " + ordinal(value % 100);
    if (value < 1000000)
        return value % 1000 == 0 ? number(value / 1000) + " thousandth"
                                 : number(value / 1000) + " thousand " + ordinal(value % 1000);
    if (value < 1000000000)
        return value % 1000000 == 0
                   ? number(value / 1000000) + " millionth"
                   : number(value / 1000000) + " million " + ordinal(value % 1000000);
    return std::to_string(value);
}

std::string digits(std::string_view value) {
    static const char* const names[] = {
        "zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine"};
    std::string result;
    for (const char digit : value) {
        if (!result.empty())
            result += ' ';
        result += names[digit - '0'];
    }
    return result;
}

} // namespace tts_front::detail::english
