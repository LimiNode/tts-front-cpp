#include <initializer_list>
#include <iostream>
#include <string>
#include <string_view>
#include <tts_front.hpp>

namespace {
using namespace tts_front;

struct Reading {
    std::string_view input;
    std::string_view expected;
    std::string_view pronunciation = {};
};

bool check(const TextFrontendOptions& options,
           const Reading& test,
           bool mixed = false,
           std::initializer_list<std::string_view> refused = {}) {
    const auto result = TextFrontend{}.process(std::string(test.input), options);
    const auto count = static_cast<std::size_t>(mixed) + refused.size();
    bool diagnostic = result.warnings.size() == count;
    if (diagnostic && mixed) {
        const auto& warning = result.warnings.front();
        diagnostic = warning.code == WarningCode::AmbiguousNormalization && warning.offset == 0 &&
                     warning.length == test.input.size();
    }
    if (diagnostic) {
        auto index = static_cast<std::size_t>(mixed);
        for (auto part : refused) {
            const auto& warning = result.warnings[index++];
            diagnostic = diagnostic && warning.code == WarningCode::UnresolvedNumber &&
                         warning.offset == test.input.find(part) && warning.length == part.size();
        }
    }
    const auto spoken = test.pronunciation.empty() ? test.expected : test.pronunciation;
    if (result.original_text == test.input && result.normalized_text == test.expected &&
        result.pronunciation_text == spoken && diagnostic)
        return true;
    std::cerr << test.input << " => " << result.normalized_text << " / "
              << result.pronunciation_text << " warnings=" << result.warnings.size() << '\n';
    for (const auto& warning : result.warnings)
        std::cerr << warning.offset << ':' << warning.length << ' ' << warning.message << '\n';
    return false;
}

bool connected_amounts(const TextFrontendOptions& options, bool automatic) {
    const bool version = check(
        options, {"Цена 2 руб.×v1.2; 4", "Цена 2 руб.×v1.2; четыре"}, automatic, {"2 руб.×v1.2"});
    const bool separated = check(options,
                                 {"Цена 2 руб×-1 002 — 000; 3", "Цена 2 руб×-1 002 — ноль; три"},
                                 automatic,
                                 {"2 руб×-1 002"});
    bool ok = check(
        options,
        {"Тариф 2 руб.×1 250+2 500 рублей за месяц.", "Тариф 2 руб.×1 250+2 500 рублей за месяц."},
        automatic,
        {"2 руб.×1 250+2 500"});
    for (const std::string op : {"×", "÷"}) {
        for (const std::string gap : {" ", "\u00a0", "\u202f"}) {
            for (const auto& prefix : {"2 руб" + op + "2+",
                                       "2 руб" + op + "2+3+",
                                       "2 руб" + op + "2" + op + "-",
                                       "2 руб." + op + "1 250+"}) {
                const auto amount = prefix + "100" + gap + "000";
                const auto display = options.cleanup_spacing ? prefix + "100 000" : amount;
                const auto input = "Цена " + amount + "; 4";
                const auto expected = "Цена " + display + "; четыре";
                ok = check(options, {input, expected}, automatic, {amount}) && ok;
            }
        }
    }
    return check(options,
                 {"Цена 2 руб1,2-2 500,50 кг; 4", "Цена 2 руб1,2-2 500,50 кг; четыре"},
                 false,
                 {"2 руб1,2-2 500,50"}) &&
           version && separated && ok;
}

bool technical_neighbors(const TextFrontendOptions& options, int mode) {
    struct Token {
        std::string_view input;
        std::string_view russian;
        std::string_view english;
        bool latin = true;
    };
    const Token tokens[] = {
        {"v1.2", "v1.2", "v1.2"},
        {"192.168.1.1", "192.168.1.1", "192.168.1.1", false},
        {"HTTP/2", "аш ти ти пи два", "H-T-T-P two"},
        {"RTX 4090", "эр ти икс сорок девяносто", "R-T-X forty ninety"},
    };
    bool ok = check(options, {"1e+2", "1e+2"}, false, {"1e+2"});
    for (const std::string exponent : {"1e+", "1E-", "1e−"}) {
        ok = check(options, {exponent, exponent}, false, {exponent}) && ok;
        const auto fields = exponent + " $2руб.7кг; ";
        ok = check(options, {fields + "3", fields + "три"}, mode != 0, {"$2руб.7кг", exponent}) &&
             ok;
    }
    ok = check(options,
               {"1e + $2руб.7кг; 3", "1e + $2руб.7кг; три"},
               mode != 0,
               {"+ $2руб.7кг", "1e"}) &&
         ok;
    ok =
        check(options, {"1e+$2руб.7кг; 3", "1e+$2руб.7кг; три"}, mode == 1, {"1e+$2руб.7кг"}) && ok;
    // A generic identifier may straddle the symbol and first digit.
    // Only the confirmed right field extends beyond its end.
    ok = check(options, {"CUDA12", "CUDA12"}, false, {"12"}) && ok;
    for (const std::string left :
         {"API-2", "CUDA12", "user2@example.org", "https://host.example/v1.2 "}) {
        for (const std::string amount : {"$2руб.7кг", "$2 500,45руб.7кг"}) {
            const auto body = left + amount + "; ";
            const auto input = body + "3";
            const auto output = body + "три";
            const Reading reading{input, output};
            const bool paired = left == "CUDA12"
                                    ? check(options, reading, mode == 1, {amount, "12"})
                                    : check(options, reading, mode == 1, {amount});
            ok = paired && ok;
        }
    }
    ok = check(options, {"v1.2руб.7кг; 3", "v1.2руб.7кг; три"}, mode == 1) && ok;
    for (const auto& token : tokens) {
        const auto isolated = mode == 0 ? token.russian : token.english;
        ok = check(options, {token.input, token.input, isolated}) && ok;
        const auto input = std::string(token.input) + " ₽2руб.7кг; 3";
        const auto expected = std::string(token.input) + " ₽2руб.7кг; три";
        const auto spoken = std::string(token.russian) + " ₽2руб.7кг; три";
        ok =
            check(options, {input, expected, spoken}, mode == 1 && token.latin, {"2руб.7кг"}) && ok;
        const auto joined = std::string(token.input) + "$2руб.7кг; 3";
        const auto normalized = std::string(token.input) + "$2руб.7кг; три";
        const auto reading =
            std::string(mode == 2 ? token.english : token.russian) + "$2руб.7кг; три";
        ok = check(
                 options, {joined, normalized, reading}, mode == 1 && token.latin, {"$2руб.7кг"}) &&
             ok;
    }
    return ok;
}

bool adjacent_refusals(const TextFrontendOptions& options, int mode) {
    bool ok = true;
    for (const std::string amount : {"$2 500 кѓ", "$+1 234.5 ₽", "$-11234 567 ₽"}) {
        ok =
            check(
                options, {"Цена " + amount + "; 3", "Цена " + amount + "; три"}, false, {amount}) &&
            ok;
    }
    ok = check(options, {"Цена $2 500; 3", "Цена $две тысячи пятьсот; три"}) && ok;
    for (const std::string sign : {"+", "-", "−"}) {
        const auto lhs = sign + "2";
        for (const std::string symbol : {"$", "€"}) {
            for (const std::string gap : {"", " ", "\u00a0", "\u202f"}) {
                const auto rhs = symbol + gap + "2 500 руб.7кг";
                const auto fields = "Итого:" + lhs + " " + rhs;
                const auto input = fields + "; 3";
                const auto space = options.cleanup_spacing && !gap.empty() ? " " : gap;
                const auto expected = "Итого:" + lhs + " " + symbol + space + "2 500 руб.7кг; три";
                ok = check(options, {input, expected}, false, {lhs, rhs}) && ok;
            }
        }
        const auto attached = lhs + "$2 500 000 руб.7кг";
        const auto postfix = "Итого:" + lhs + "% $2 500 руб.7кг; ";
        ok = check(options, {postfix + "3", postfix + "три"}, false, {lhs, "$2 500 руб.7кг"}) && ok;
        const auto compound = lhs + "% $/4";
        ok = check(options,
                   {"Итого:" + compound + "; 3", "Итого:" + compound + "; три"},
                   false,
                   {compound}) &&
             ok;
        const auto input = "Итого:" + attached + "; 3";
        const auto expected = "Итого:" + attached + "; три";
        ok = check(options, {input, expected}, false, {attached}) && ok;
        const auto magnitude = lhs + "$2 500 000";
        ok = check(options,
                   {"Итого:" + magnitude + "; 3", "Итого:" + magnitude + "; три"},
                   false,
                   {magnitude}) &&
             ok;
        ok = check(options,
                   {"Итого:" + lhs + " $/4; 3", "Итого:" + lhs + " $/4; три"},
                   false,
                   {lhs + " $/4"}) &&
             ok;
    }
    ok = check(options,
               {"v1.2 ₽2 500,45руб.7кг; 3", "v1.2 ₽2 500,45руб.7кг; три"},
               mode == 1,
               {"2 500,45руб.7кг"}) &&
         ok;
    ok = check(options,
               {"v1.2 ₽ 2 500,45руб.7кг; 3", "v1.2 ₽ 2 500,45руб.7кг; три"},
               mode == 1,
               {"2 500,45руб.7кг"}) &&
         ok;
    for (const std::string tail : {"7%", "7руб.", "7кг"}) {
        const auto amount = "2 500,45руб." + tail;
        for (const std::string symbol : {"$", "€", "₽"}) {
            const auto fields = "Итого:−2 " + symbol + amount;
            const auto right = symbol == "₽" ? amount : symbol + amount;
            ok = check(options, {fields + "; 3", fields + "; три"}, false, {"−2", right}) && ok;
        }
    }
    return ok;
}

bool exponent_fields(const TextFrontendOptions& options, int mode) {
    bool ok = check(options,
                    {"1e+2рублейка; 3; 4; 5", "1e+2рублейка; три; четыре; пять"},
                    mode == 1,
                    {"1e+2рублейка"});
    for (const std::string number : {"1e+2", "1,5e+2", "2.5e-2"}) {
        for (const std::string suffix : {"руб́", "руб.́", "руб×2 000"}) {
            const auto field = number + suffix;
            ok = check(options,
                       {field + "; 3", field + "; три"},
                       mode == 1 || (mode == 2 && suffix == "руб×2 000"),
                       {field}) &&
                 ok;
        }
        for (const std::string suffix : {"рубx", " рубx", "рублейка", "руб.7кг"}) {
            const auto field = number + suffix;
            const bool mixed = mode == 1 || (mode == 2 && suffix.back() == 'x');
            for (const std::string separator : {"; ", "! ", "? "}) {
                const auto prefix = field + separator;
                ok = check(options, {prefix + "3 руб.", prefix + "три рубля."}, mixed, {field}) &&
                     ok;
            }
        }
    }
    return check(options, {"1e 1рубx; 3", "1e 1рубx; три"}, mode != 0, {"1рубx", "1e"}) && ok;
}

constexpr Reading amounts[] = {
    {"«За 1250 рублей»", "«За одну тысячу двести пятьдесят рублей»"},
    {"5 рублей. Спасибо!", "пять рублей. Спасибо!"},
    {"5,50 рублей. Спасибо!", "пять рублей пятьдесят копеек. Спасибо!"},
    {"«5 рублей...»", "«пять рублей...»"},
    {"«5 руб...»", "«пять рублей...»"},
    {"1 руб. сегодня", "один рубль сегодня"},
    {"5 рубежей", "пять рубежей"},
    {"«5 руб.»", "«пять рублей.»"},
    {"«5 рублей…»", "«пять рублей…»"},
    {"(5 рублей)", "(пять рублей)"},
    {"\"5 рублей\"", "\"пять рублей\""},
    {"“5,50 рублей...”", "“пять рублей пятьдесят копеек...”"},
    {"5 рублей! 2 рубля?", "пять рублей! два рубля?"},
    {"За 1250 рублей; цена 1250 рублей.",
     "За одну тысячу двести пятьдесят рублей; цена одна тысяча двести пятьдесят рублей."},
    {"За́ 1 250 рублей", "За́ одну тысячу двести пятьдесят рублей"},
    {"ЗА 21000 рублей", "ЗА двадцать одну тысячу рублей"},
    {"за 1001250,01 руб.", "за один миллион одну тысячу двести пятьдесят рублей одну копейку."},
    {"За 11000 рублей", "За одиннадцать тысяч рублей"},
    {"За 22000 рублей", "За двадцать две тысячи рублей"},
    {"За 1,21 руб.", "За один рубль двадцать одну копейку."},
    {"1,01 руб.", "один рубль одна копейка."},
    {"42,42 руб.", "сорок два рубля сорок две копейки."},
    {"За 1,11 руб.", "За один рубль одиннадцать копеек."},
    {"За 1,12 руб.", "За один рубль двенадцать копеек."},
    {"За 1,00 руб.", "За один рубль."},
    {"из-за 1250 рублей", "из-за одна тысяча двести пятьдесят рублей"},
    {"глаза 1250 рублей", "глаза одна тысяча двести пятьдесят рублей"},
    {"база 1250 рублей", "база одна тысяча двести пятьдесят рублей"},
    {"За 2026 год", "За две тысячи двадцать шестой год"},
};
} // namespace

int main() {
    bool passed = true;
    for (const bool cleanup : {false, true}) {
        for (int mode = 0; mode != 3; ++mode) {
            TextFrontendOptions options;
            options.cleanup_spacing = cleanup;
            if (mode == 0)
                options.language = Language::Russian;
            if (mode == 2)
                options.mixed_language_policy = MixedLanguagePolicy::SegmentCandidates;
            passed = connected_amounts(options, mode != 0) && passed;
            passed = adjacent_refusals(options, mode) && passed;
            passed = exponent_fields(options, mode) && passed;
            passed = technical_neighbors(options, mode) && passed;
            for (const auto& test : amounts)
                passed = check(options, test) && passed;
            for (const std::string_view amount : {"1250 рублейка",
                                                  "+2,50 руб.",
                                                  "−2,50 руб.",
                                                  "2,500 руб.",
                                                  "1 250,50 руб.",
                                                  "5 рублей́",
                                                  "1250,50 руб.́",
                                                  "-1 250 руб.́",
                                                  "5 рублей́ка",
                                                  "5 рублей.../4",
                                                  "1250 рублейXYZ",
                                                  "5 руб.x"}) {
                const std::string prefix = "«За ";
                const auto input = prefix + std::string(amount) + "»; 3";
                const auto expected = prefix + std::string(amount) + "»; три";
                const bool mixed = mode != 0 && (amount == "1250 рублейXYZ" || amount == "5 руб.x");
                passed = check(options, {input, expected}, mixed, {amount}) && passed;
            }
            for (const std::string_view amount :
                 {"1.2.3рубx", "2024руб1 234", "2 руб×1 000", "2,5%/2 руб×4"}) {
                const std::string prefix = "Цена ";
                const auto input = prefix + std::string(amount) + "; 3";
                const auto expected = prefix + std::string(amount) + "; три";
                const bool mixed = mode != 0 && amount != "2024руб1 234";
                passed = check(options, {input, expected}, mixed, {amount}) && passed;
            }
            passed = check(options,
                           {"2,5% 2 руб×4; 3", "две целых пять десятых процента 2 руб×4; три"},
                           mode != 0,
                           {"2 руб×4"}) &&
                     passed;
            constexpr std::string_view malformed_group = "2,5руб1 23410241 234это";
            passed = check(options,
                           {":2,5руб1 23410241 234это; 4", ":2,5руб1 23410241 234это; четыре"},
                           false,
                           {malformed_group}) &&
                     passed;
            constexpr std::string_view near_exponent = "1руб.9кг";
            passed = check(options,
                           {"1e 1руб.9кг; 3", "1e 1руб.9кг; три"},
                           mode != 0,
                           {near_exponent, "1e"}) &&
                     passed;
            passed = check(options,
                           {"001%к,1руб.9кг; 3", "001%к,1руб.9кг; три"},
                           false,
                           {near_exponent, "001%к"}) &&
                     passed;
            passed = check(options,
                           {"1e+2руб.1,2$2nd:г; 3", "1e+2руб.1,2$2nd:г; три"},
                           mode != 0,
                           {"1e+2руб.1,2$2nd:г"}) &&
                     passed;
            passed = check(options,
                           {"001%к,1e+2руб.́%", "001%к,1e+2руб.́%"},
                           mode == 1,
                           {"001%к,1e+2руб.́"}) &&
                     passed;
            passed = check(options,
                           {"001%к,1e+2руб.1,2$2nd:г; 3", "001%к,1e+2руб.1,2$2nd:г; три"},
                           mode != 0,
                           {"1e+2руб.1,2$2nd:г", "001%к"}) &&
                     passed;
            passed = check(options,
                           {"1234,1e+22024руб.2; 3", "1234,1e+22024руб.2; три"},
                           mode == 1,
                           {"1234,1e+22024руб.2"}) &&
                     passed;
            passed = check(options,
                           {"1234, 1e+22024руб.2; 3",
                            "одна тысяча двести тридцать четыре, 1e+22024руб.2; три"},
                           mode == 1,
                           {"1e+22024руб.2"}) &&
                     passed;
            for (const std::string_view amount :
                 {"$1.2рубx", "€1.2рубx", "−$1.2рубx", "$-1.2рубx"}) {
                const auto input = "1234 " + std::string(amount) + "; 3";
                const auto expected =
                    "одна тысяча двести тридцать четыре " + std::string(amount) + "; три";
                passed = check(options, {input, expected}, mode != 0, {amount}) && passed;
            }
            passed = check(options,
                           {"1234$1.2рубx; 3", "1234$1.2рубx; три"},
                           mode != 0,
                           {"1234$1.2рубx"}) &&
                     passed;
            for (const std::string gap : {" ", "\u00a0", "\u202f"}) {
                const auto amount = "−$" + gap + "2рубx";
                const auto input = "1 " + amount + "; 3";
                const auto expected = "один −$" + (cleanup ? std::string(" ") : gap) + "2рубx; три";
                passed = check(options, {input, expected}, mode != 0, {amount}) && passed;
            }
            for (const std::string gap : {"\u00a0", "\u202f"}) {
                constexpr std::string_view malformed = "2рубx";
                const auto display_gap = cleanup ? std::string(" ") : gap;
                const Reading owners[] = {
                    {"RTX 4090 ₽",
                     mode == 0   ? "эр ти икс сорок девяносто ₽"
                     : mode == 2 ? "R-T-X forty ninety ₽"
                                 : "RTX 4090 ₽"},
                    {"C++ $",
                     mode == 0   ? "си плюс плюс $"
                     : mode == 2 ? "C plus plus $"
                                 : "C++ $"},
                };
                const auto tail = std::string(malformed) + "; три";
                const auto exponent = "1e+2 ₽" + gap + std::string(malformed) + "; 3";
                passed = check(options,
                               {exponent, "1e+2 ₽" + display_gap + tail},
                               mode != 0,
                               {malformed, "1e+2"}) &&
                         passed;
                for (const auto& owner : owners) {
                    const auto input =
                        std::string(owner.input) + gap + std::string(malformed) + "; 3";
                    const auto expected = std::string(owner.input) + display_gap + tail;
                    const auto spoken = std::string(owner.expected) + display_gap + tail;
                    passed =
                        check(options, {input, expected, spoken}, mode != 0, {malformed}) && passed;
                }
                const auto input = "OpenAI:+2 ₽" + gap + "2руб.7кг; 3";
                const auto expected =
                    "OpenAI:+2 ₽" + display_gap + "2руб.7кг; " + (mode == 2 ? "three" : "три");
                passed = check(options, {input, expected}, mode != 0, {"+2", "2руб.7кг"}) && passed;

                const auto amount = "1 ₽" + gap + std::string(malformed);
                const auto control = "1 ₽" + display_gap + std::string(malformed) + "; три";
                passed = check(options, {amount + "; 3", control}, mode != 0, {amount}) && passed;
            }
            passed = check(options,
                           {"1e+2 ₽2руб.7кг; 3", "1e+2 ₽2руб.7кг; три"},
                           mode == 1,
                           {"2руб.7кг", "1e+2"}) &&
                     passed;
            passed = check(options,
                           {"1e+2 ₽ 2руб.7кг; 3", "1e+2 ₽ 2руб.7кг; три"},
                           mode == 1,
                           {"2руб.7кг", "1e+2"}) &&
                     passed;
            passed = check(options, {"v1.2 ₽2руб.́; 3", "v1.2 ₽2руб.́; три"}, mode == 1, {"2руб.́"}) &&
                     passed;
            passed =
                check(options, {"1 ₽2руб.7кг; 3", "1 ₽2руб.7кг; три"}, false, {"1 ₽2руб.7кг"}) &&
                passed;
            if (mode == 2) {
                // A foreign formatter cannot read just "$2". The complete
                // integer stays with the same Russian owner as in RU mode.
                passed = check(options,
                               {"Итого:−2 $2 500; 3", "Итого:−2 $две тысячи пятьсот; три"},
                               false,
                               {"−2"}) &&
                         passed;
                passed =
                    check(options, {"Цена $2 500; 3", "Цена $две тысячи пятьсот; три"}) && passed;
                passed = check(options, {"Цена $2; 3", "Цена two dollars; три"}) && passed;
                passed =
                    check(options,
                          {"Цена $12 000 мин; 3 kg", "Цена $двенадцать тысяч мин; three kilograms"},
                          true) &&
                    passed;
                passed = check(options,
                               {"Цена $12 мин; 3 kg", "Цена twelve dollars мин; three kilograms"},
                               true) &&
                         passed;
                passed = check(options,
                               {"Итого:−2 $2 500 мин; 3 kg",
                                "Итого:−2 $две тысячи пятьсот мин; three kilograms"},
                               true,
                               {"−2"}) &&
                         passed;
                passed =
                    check(options, {"В 1,000.00₽", "В 1,000.00₽"}, false, {"000.00₽"}) && passed;
                passed = check(options, {"В 10:00₽.", "В 10:00₽."}, false, {"00₽"}) && passed;
                passed = check(options,
                               {"in -1,-2.3-2.31024руб.1st", "in minus one,-2.3-2.31024руб.1st"},
                               true,
                               {"-2.3-2.31024руб.1st"}) &&
                         passed;
                constexpr std::string_view hash_amount = "+1 001,1,234 руб.kg";
                passed =
                    check(options,
                          {"OpenAI:#+1 001,1,234 руб.kg; 4", "OpenAI:#+1 001,1,234 руб.kg; four"},
                          true,
                          {hash_amount}) &&
                    passed;
                passed = check(options,
                               {"The current price is за 1250 рублей",
                                "The current price is за одну тысячу двести пятьдесят рублей"},
                               true) &&
                         passed;
                passed =
                    check(options,
                          {"Price за 1,01 руб. today", "Price за один рубль одну копейку today"},
                          true) &&
                    passed;
            }
        }
    }
    return passed ? 0 : 1;
}
