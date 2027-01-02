#include "tts_front/language/russian.hpp"

#include <cstdlib>

namespace tts_front::detail::russian {

const char* const ones[] = {"ноль",        "один",       "два",          "три",
                            "четыре",      "пять",       "шесть",        "семь",
                            "восемь",      "девять",     "десять",       "одиннадцать",
                            "двенадцать",  "тринадцать", "четырнадцать", "пятнадцать",
                            "шестнадцать", "семнадцать", "восемнадцать", "девятнадцать"};
const char* const tens[] = {"",
                            "",
                            "двадцать",
                            "тридцать",
                            "сорок",
                            "пятьдесят",
                            "шестьдесят",
                            "семьдесят",
                            "восемьдесят",
                            "девяносто"};
const char* const hundreds[] = {"",
                                "сто",
                                "двести",
                                "триста",
                                "четыреста",
                                "пятьсот",
                                "шестьсот",
                                "семьсот",
                                "восемьсот",
                                "девятьсот"};
std::string plural_form(long long value, const char* one, const char* few, const char* many) {
    const auto n = std::llabs(value) % 100;
    const auto last = n % 10;
    if (n >= 11 && n <= 19)
        return many;
    if (last == 1)
        return one;
    if (last >= 2 && last <= 4)
        return few;
    return many;
}

namespace {
std::string under_1000(int n, bool feminine, CardinalCase form) {
    std::string result;
    if (n >= 100) {
        result += hundreds[n / 100];
        n %= 100;
        if (n)
            result += " ";
    }
    if (n >= 20) {
        result += tens[n / 10];
        n %= 10;
        if (n)
            result += ' ';
    }
    // Select the unit while its value is still known. Teens are indivisible.
    if (feminine && n == 1)
        result += form == CardinalCase::Accusative ? "одну" : "одна";
    else if (feminine && n == 2)
        result += "две";
    else if (n)
        result += ones[n];
    return result.empty() ? "ноль" : result;
}

std::string cardinal(long long n, bool feminine, CardinalCase form) {
    if (n < 0)
        return "минус " + cardinal(-n, feminine, form);
    if (n < 1000)
        return under_1000(static_cast<int>(n), feminine, form);
    if (n >= 1000000000)
        return std::to_string(n);

    const bool thousands = n < 1000000;
    const auto scale = thousands ? 1000 : 1000000;
    const int count = static_cast<int>(n / scale);
    const auto noun =
        thousands
            ? plural_form(
                  count, form == CardinalCase::Accusative ? "тысячу" : "тысяча", "тысячи", "тысяч")
            : plural_form(count, "миллион", "миллиона", "миллионов");
    auto result = under_1000(count, thousands, form) + " " + noun;
    if (n % scale)
        result += " " + cardinal(n % scale, feminine, form);
    return result;
}
} // namespace

std::string number(long long value) {
    return cardinal(value, false, CardinalCase::Nominative);
}

std::string feminine_number(long long value, CardinalCase form) {
    return cardinal(value, true, form);
}

std::string number_for_token(std::string_view token, long long value, CardinalCase form) {
    if (value == 0 && !token.empty() && token.front() == '-')
        return "минус ноль";
    return cardinal(value, false, form);
}

} // namespace tts_front::detail::russian
