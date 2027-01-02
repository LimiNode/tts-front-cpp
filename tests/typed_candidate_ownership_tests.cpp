#include <iostream>
#include <string>
#include <string_view>
#include <tts_front.hpp>
#include <vector>

namespace {

using namespace tts_front;

enum class Mode { Ru, En, Auto, Segment };

constexpr auto generic = "Unsupported numeric-like candidate preserved verbatim";
constexpr auto mixed = "Unsupported mixed-language numeric candidate";
constexpr auto boundary = "Unsupported mixed-language numeric boundary";
constexpr auto colon = "Unsupported signed numeric candidate after colon";
constexpr auto dominant = "Mixed Cyrillic/Latin input uses dominant-language normalization";
constexpr auto segmented = "Mixed Cyrillic/Latin input uses segmented candidate normalization";

struct Diagnostic {
    std::size_t offset;
    std::size_t length;
    std::string_view message;
};

struct Check {
    Mode mode;
    TextFrontend frontend;

    bool operator()(const std::string& input,
                    const std::string& expected,
                    std::vector<Diagnostic> warnings,
                    bool ambiguous = false,
                    std::string_view cleaned = {},
                    std::string_view pronunciation = {}) const {
        const auto clean = cleaned.empty() ? std::string_view(expected) : cleaned;
        const auto raw_ok = expect(input, false, expected, warnings, ambiguous, pronunciation);
        return expect(input, true, clean, warnings, ambiguous, pronunciation) && raw_ok;
    }

    bool expect(const std::string& input,
                bool cleanup,
                std::string_view target,
                std::vector<Diagnostic> warnings,
                bool ambiguous = false,
                std::string_view pronunciation = {}) const {
        TextFrontendOptions options;
        options.language = mode == Mode::Ru   ? Language::Russian
                           : mode == Mode::En ? Language::English
                                              : Language::Auto;
        if (mode == Mode::Segment)
            options.mixed_language_policy = MixedLanguagePolicy::SegmentCandidates;
        if (ambiguous)
            warnings.insert(warnings.begin(),
                            {0, input.size(), mode == Mode::Segment ? segmented : dominant});

        options.cleanup_spacing = cleanup;
        const auto result = frontend.process(input, options);
        const auto pronounced = pronunciation.empty() ? target : pronunciation;
        bool ok = result.original_text == input && result.normalized_text == target &&
                  result.pronunciation_text == pronounced &&
                  result.warnings.size() == warnings.size();
        for (std::size_t i = 0; ok && i < warnings.size(); ++i) {
            const auto& actual = result.warnings[i];
            const auto& gold = warnings[i];
            const auto code = ambiguous && i == 0 ? WarningCode::AmbiguousNormalization
                                                  : WarningCode::UnresolvedNumber;
            ok = actual.code == code && actual.message == gold.message &&
                 actual.offset == gold.offset && actual.length == gold.length;
        }
        if (!ok) {
            std::cerr << "mode=" << static_cast<int>(mode) << " cleanup=" << cleanup
                      << " input=" << input << " normalized=" << result.normalized_text
                      << " pronunciation=" << result.pronunciation_text << '\n';
            for (const auto& w : result.warnings)
                std::cerr << w.offset << ':' << w.length << ' ' << w.message << '\n';
        }
        return ok;
    }
};

bool independent_decimal_fields(const Check& check) {
    const bool en = check.mode == Mode::En;
    const bool segment = check.mode == Mode::Segment;
    const std::string year = en ? "two thousand twenty four" : "две тысячи двадцать четыре";
    const auto weight = en || segment ? "two kilograms" : "два kg";
    for (const auto& subject : {std::string("Склад "), std::string("Курс ")}) {
        const auto label = subject == "Склад " ? ". " : ". Вес ";
        for (const auto* tail : {"", ".", ". И всё.", ". Следующее предложение."}) {
            if (!check(subject + "2024" + label + "2 kg" + tail,
                       subject + year + label + weight + tail,
                       {},
                       segment || check.mode == Mode::Auto))
                return false;
        }
    }
    return true;
}

bool fields_after_decimal(const Check& check) {
    const bool en = check.mode == Mode::En;
    const std::string amount =
        en ? "1234,56" : "одна тысяча двести тридцать четыре целых пятьдесят шесть сотых";
    const std::vector<Diagnostic> first =
        en ? std::vector<Diagnostic>{{11, 7, generic}} : std::vector<Diagnostic>{};
    const auto clock = en ? "twelve hours thirty minutes" : "двенадцать часов тридцать минут";
    for (const auto* gap : {" ", "\t", "\n", "\u00a0", "\u202f"}) {
        if (!check(std::string("Сумма 1234,56") + gap + "12:30",
                   "Сумма " + amount + gap + clock,
                   first,
                   false,
                   "Сумма " + amount + " " + clock))
            return false;
    }
    if (!check("Итого 1234,56 20%",
               "Итого " + amount + (en ? " twenty percent" : " двадцать процентов"),
               first) ||
        !check("Сумма 1234,56 100%",
               "Сумма " + amount + (en ? " one hundred percent" : " сто процентов"),
               first) ||
        !check("Сумма 1234,56 -100%",
               "Сумма " + amount + (en ? " minus one hundred percent" : " минус сто процентов"),
               first) ||
        !check("Сумма 1234,56 192.168.1.1", "Сумма " + amount + " 192.168.1.1", first))
        return false;
    auto plus = first;
    plus.push_back({19, 5, generic});
    if (!check("Сумма 1234,56 +100%", "Сумма " + amount + " +100%", plus) ||
        !check("Сумма 1234,56 −100%", "Сумма 1234,56 −100%", {{11, 15, generic}}))
        return false;
    if (en)
        return check("Сумма 1234,56 2,5 кг",
                     "Сумма 1234,56 2,5 кг",
                     {{11, 7, generic}, {19, 8, generic}}) &&
               check("Курс 1234,56 22.05.2024",
                     "Курс 1234,56 22.05.2024",
                     {{9, 7, generic}, {17, 10, generic}});
    constexpr auto decimal = "Unable to parse Russian decimal";
    for (const auto* sign : {"+", "-", "−"}) {
        const auto attached = std::string("1234,56") + sign + "2";
        if (check.mode == Mode::Ru && !check(attached, attached, {{0, attached.size(), decimal}}))
            return false;
    }
    if (check.mode == Mode::Ru && !check("20241,2 3,14%",
                                         "двадцать тысяч двести сорок одна целая две десятых три "
                                         "целых четырнадцать сотых процента",
                                         {}))
        return false;
    if (check.mode == Mode::Segment) {
        // An intact quantity delimits the decimal even when its own left
        // boundary prevents a mixed reading. A marked unit is not intact.
        for (const std::string gap : {"\u00a0", "\u202f"}) {
            const auto input = "Сумма 1234,56" + gap + "100 кг";
            if (!check.expect(input,
                              false,
                              "Сумма " + amount + gap + "100 кг",
                              {{18 + gap.size(), 8, boundary}}) ||
                !check.expect(input, true, "Сумма " + amount + " сто килограммов", {}) ||
                !check(input + "\u0301 слово",
                       input + "\u0301 слово",
                       {{11, 17 + gap.size(), mixed}},
                       false,
                       "Сумма 1234,56 100 кѓ слово"))
                return false;
        }
    }
    return check(
               "Сумма 123,56 12:30",
               "Сумма сто двадцать три целых пятьдесят шесть сотых двенадцать часов тридцать минут",
               {}) &&
           check("Сумма 1234,56 12 345 кг",
                 "Сумма " + amount + " двенадцать тысяч триста сорок пять килограммов",
                 {}) &&
           check("Сумма 1234,56 100 000 кг", "Сумма 1234,56 100 000 кг", {{11, 15, decimal}}) &&
           check("Сумма 345,1234 567 руб.", "Сумма 345,1234 567 руб.", {{11, 12, decimal}}) &&
           check("Сумма 1234,2 000 192.168.1.1",
                 "Сумма 1234,2 000 192.168.1.1",
                 {{11, 10, decimal}}) &&
           check("Сумма 1234,56 100 кѓ слово",
                 "Сумма 1234,56 100 кѓ слово",
                 {{11, 18, check.mode == Mode::Segment ? mixed : generic}}) &&
           check("Курс 1234,56 22.05.2024",
                 "Курс " + amount + " двадцать второе мая две тысячи двадцать четвёртого года",
                 {}) &&
           check("Сумма 1234,56 2,5 кг",
                 "Сумма " + amount + " две целых пять десятых килограмма",
                 {}) &&
           check("Сумма 1234,56 100,5 кг",
                 "Сумма " + amount + " сто целых пять десятых килограмма",
                 {}) &&
           check("Сумма 1234,56 100 кг", "Сумма " + amount + " сто килограммов", {}) &&
           check("Сумма 1234,56 100 kg",
                 "Сумма " + amount +
                     (check.mode == Mode::Segment ? " one hundred kilograms" : " сто kg"),
                 {},
                 check.mode != Mode::Ru) &&
           check("Сумма 1234,56 2 kg",
                 "Сумма " + amount + (check.mode == Mode::Segment ? " two kilograms" : " два kg"),
                 {},
                 check.mode != Mode::Ru);
}

bool governed_group_before_protection(const Check& check) {
    constexpr auto inflection = "Unable to inflect compound genitive";
    const bool en = check.mode == Mode::En;
    const std::string tail = en ? " 192.168.1.1; four" : " 192.168.1.1; четыре";
    for (const std::string gap : {" ", "\u00a0", "\u202f"}) {
        const auto input = "после 1" + gap + "200 192.168.1.1; 4";
        const auto literal = "после 1" + gap + "200" + tail;
        const auto target = en ? "после one thousand two hundred" + tail : "после 1 200" + tail;
        const std::vector<Diagnostic> warnings =
            en ? std::vector<Diagnostic>{}
               : std::vector<Diagnostic>{{11, 4 + gap.size(), inflection}};
        if (!check.expect(input, true, target, warnings, false) ||
            !(gap == " "
                  ? check.expect(input, false, target, warnings, false)
                  : check.expect(input, false, literal, {{11, 4 + gap.size(), generic}}, false)))
            return false;
    }
    if (en)
        return check("после 2 000:5 ₽", "после 2 000:5 ₽", {{11, 11, generic}});
    const std::vector<Diagnostic> currency =
        check.mode == Mode::Segment
            ? std::vector<Diagnostic>{{11, 11, mixed}}
            : std::vector<Diagnostic>{{17, 5, generic}, {11, 5, inflection}};
    return check("после 2 000:5 ₽", "после 2 000:5 ₽", currency) &&
           check("после 12345; после 1 200 192.168.1.1; 4",
                 "после 12345; после 1 200" + tail,
                 {{11, 5, inflection}, {29, 5, inflection}}) &&
           check("после 1 200,15.50 $; 4",
                 "после 1 200,15.50 $; четыре",
                 {{17, 7, generic}, {11, 5, inflection}}) &&
           check("после 1 200 22.05.2024; 4",
                 "после 1 200 22.05.2024; четыре",
                 {{11, 5, inflection}, {17, 11, generic}}) &&
           check("после 0 123 192.168.1.1; 4", "после ста двадцати трёх" + tail, {});
}

bool currency_after_decimal(const Check& check) {
    if (check.mode == Mode::En)
        return check("Сумма 1234,56 100,10 $; 4",
                     "Сумма 1234,56 100,10 $; four",
                     {{19, 8, generic}, {11, 7, generic}});
    const std::string amount =
        "Сумма одна тысяча двести тридцать четыре целых пятьдесят шесть сотых";
    const auto refusal = check.mode == Mode::Segment ? mixed : generic;
    return check("Сумма 1234,56 100,10 руб.", amount + " сто рублей десять копеек.", {}) &&
           check("Сумма 12,50 100,10 руб.",
                 "Сумма двенадцать целых пятьдесят сотых сто рублей десять копеек.",
                 {}) &&
           check("Сумма 1234,56 200,50 ₽; 4", amount + " 200,50 ₽; четыре", {{19, 10, refusal}}) &&
           check("Сумма 1234,56 100,10 $; 4", amount + " 100,10 $; четыре", {{19, 8, generic}}) &&
           check(
               "Сумма 1234,56 100,10 руб́; 4", amount + " 100,10 руб́; четыре", {{19, 15, refusal}});
}

bool dotted_measurements(const Check& check) {
    constexpr auto measurement = "Unable to parse Russian measurement";
    if (check.mode == Mode::En)
        return check("Вес 100.5 кг", "Вес 100.5 кг", {{7, 10, generic}}) &&
               check("Вес 100.5 kg", "Вес one hundred point five kilograms", {});
    for (const std::string sign : {"", "+", "-", "−"}) {
        const auto input = "Вес " + sign + "2.5 кг.";
        if (!check(input, input, {{7, 8 + sign.size(), measurement}}))
            return false;
    }
    const std::string left = "Вес одна тысяча двести тридцать четыре целых пятьдесят шесть сотых";
    const auto marked = check.mode == Mode::Segment ? mixed : generic;
    return check("Вес 100.5 кг", "Вес 100.5 кг", {{7, 10, measurement}}) &&
           check("Вес 1234,56 100.5 кг; 4", left + " 100.5 кг; четыре", {{15, 10, measurement}}) &&
           check("Вес 1234,56 100.5 кѓ; 4", left + " 100.5 кѓ; четыре", {{15, 12, marked}}) &&
           check("Вес 1234,56 100,5 кг; 4",
                 left + " сто целых пять десятых килограмма; четыре",
                 {}) &&
           check("Вес 2.5.2024 кг", "Вес второе мая две тысячи двадцать четвёртого года кг", {}) &&
           check("Вес v2.5 кг", "Вес v2.5 кг", {}, check.mode == Mode::Auto) &&
           (check.mode != Mode::Segment || check("Вес 1234,56 100.5 kg; 4",
                                                 left + " one hundred point five kilograms; четыре",
                                                 {},
                                                 true));
}

bool attached_numeric_fields(const Check& check) {
    const bool en = check.mode == Mode::En;
    const auto refusal = en ? generic : "Unable to parse Russian decimal";
    for (const std::string sign : {"+", "-", "−"}) {
        for (const std::string right : {"2", "2,5", "2.50", "12:30"}) {
            const auto token = "1234,56" + sign + right;
            if (!check("Сумма " + token, "Сумма " + token, {{11, token.size(), refusal}}))
                return false;
        }
    }
    if (en)
        return check("Сумма 1234,56+2,5; 4", "Сумма 1234,56+2,5; four", {{11, 12, refusal}});
    return check("Сумма 1234,56+2,5; 4", "Сумма 1234,56+2,5; четыре", {{11, 11, refusal}}) &&
           check("Сумма 1234,56+100,10 $/4; 4",
                 "Сумма 1234,56+100,10 $/4; четыре",
                 {{11, 18, refusal}}) &&
           check(
               "Сумма 1234,56+12:30/4; 4", "Сумма 1234,56+12:30/4; четыре", {{11, 15, refusal}}) &&
           check("Сумма 1234,56+1234,56+1234,56; 4",
                 "Сумма 1234,56+1234,56+1234,56; четыре",
                 {{11, 23, refusal}}) &&
           check("Сумма 1234,56-2.5 100 кг; 4",
                 "Сумма 1234,56-2.5 сто килограммов; четыре",
                 {{11, 11, refusal}}) &&
           check("Сумма 1234,56+2 000 кг; 4",
                 "Сумма 1234,56+2 000 кг; четыре",
                 {{11, 13, refusal}}) &&
           check(
               "Сумма 1234,56 -2,5; 4",
               "Сумма одна тысяча двести тридцать четыре целых пятьдесят шесть сотых -2,5; четыре",
               {{19, 5, generic}});
}

bool numeric_ownership_after_late_protection(const Check& check) {
    constexpr auto measurement = "Unable to parse Russian measurement";
    const bool en = check.mode == Mode::En;
    for (const auto* connector : {"+", "-", "−", "/", "="}) {
        const bool technical = connector[0] == '+' || connector[0] == '-';
        const bool ambiguous =
            check.mode == Mode::Auto || (check.mode == Mode::Segment && !technical);
        const auto left = std::string("Цена AB") + connector + "7,1";
        const std::size_t offset = connector[0] == '/' || connector[0] == '=' ? 12 : 11;
        if (!check(left + " 100.5 кг; 4",
                   left + (en ? " 100.5 кг; four" : " 100.5 кг; четыре"),
                   en ? std::vector<Diagnostic>{{offset,
                                                 left.size() + 6 + technical - offset,
                                                 generic}}
                      : std::vector<Diagnostic>{{offset, left.size() - offset, generic},
                                                {left.size() + 1, 10, measurement}},
                   ambiguous))
            return false;
    }
    if (en)
        return true;
    return check("Цена AB-7,1 100,10 ₽; 4",
                 "Цена AB-7,1 100,10 ₽; четыре",
                 {{16, 10, check.mode == Mode::Segment ? mixed : generic}, {11, 4, generic}},
                 check.mode == Mode::Auto) &&
           check("Цена АБ-7,1 100,10 руб.",
                 "Цена АБ-7,1 сто рублей десять копеек.",
                 {{13, 4, generic}}) &&
           check("Цена АБ+7,1 100.5 кг; 4",
                 "Цена АБ+7,1 100.5 кг; четыре",
                 {{13, 4, generic}, {18, 10, measurement}}) &&
           check("Цена АБ+7,1; 2.5 кг",
                 "Цена АБ+7,1; 2.5 кг",
                 {{13, 4, generic}, {19, 8, measurement}}) &&
           check("Вес 1,5–2.5 кг; 4", "Вес 1,5–2.5 кг; четыре", {{7, 14, generic}}) &&
           check("Вес 1 200,50-2.5 кг; 4", "Вес 1 200,50-2.5 кг; четыре", {{7, 17, generic}}) &&
           check("$1 234.5 кг", "$1 234.5 кг", {{0, 13, generic}});
}

bool dotted_measurement_context_space(const Check& check) {
    const bool en = check.mode == Mode::En;
    constexpr auto measurement = "Unable to parse Russian measurement";
    if (!check("Оплата +1 234.5 000,5 кг",
               "Оплата +1 234.5 000,5 кг",
               {{13, 6, generic}, {20, en ? 12u : 7u, generic}}))
        return false;
    for (const std::string gap : {"\u00a0", "\u202f"}) {
        const auto input = "Вес 100.5" + gap + "кг";
        const auto length = 9 + gap.size();
        if (en) {
            if (!check.expect(input, false, "Вес one hundred point five" + gap + "кг", {}) ||
                !check.expect(input, true, "Вес 100.5 кг", {{7, length, generic}}))
                return false;
        } else if (!check(input, input, {{7, length, measurement}}, false, "Вес 100.5 кг")) {
            return false;
        }
    }
    // Cleanup removes space before the point, but diagnostics still use
    // the whole original range and no later pass can read its digits.
    for (const std::string gap : {" ", "\u202f"}) {
        const auto input = "Вес 100" + gap + ".5 кг; 4";
        const auto expected = en ? "Вес 100.5 кг; four" : "Вес 100.5 кг; четыре";
        if (!check.expect(
                input, true, expected, {{7, 10 + gap.size(), en ? generic : measurement}}))
            return false;
        if (!en && !check.expect("Цена АБ+7,1 100" + gap + ".5 кг; 4",
                                 true,
                                 "Цена АБ+7,1 100.5 кг; четыре",
                                 {{13, 4, generic}, {18, 10 + gap.size(), measurement}}))
            return false;
    }
    if (!en && !check.expect("Цена АБ+7,1 100 ,10 руб.; 4",
                             true,
                             "Цена АБ+7,1 сто рублей десять копеек; четыре",
                             {{13, 4, generic}}))
        return false;
    const std::string compound = "Вес 1.2.3\u202fkǵ";
    return check.expect(compound,
                        false,
                        compound,
                        {{7, 5, generic}},
                        check.mode == Mode::Auto || check.mode == Mode::Segment);
}

bool grouped_field_and_integer_continuation(const Check& check) {
    if (check.mode == Mode::En)
        return check(
            "Вес 2,5 100 000 кг", "Вес 2,5 100 000 кг", {{7, 3, generic}, {11, 12, generic}});
    constexpr auto decimal = "Unable to parse Russian decimal";
    return check("Вес 2,5 100 000 кг", "Вес две целых пять десятых сто тысяч килограммов", {}) &&
           check("Сумма 1234,56+2,5+2,5 100 000 руб.; 4",
                 "Сумма 1234,56+2,5+2,5 сто тысяч рублей; четыре",
                 {{11, 15, decimal}}) &&
           check("В 12:30 100 000 человек пришли на площадь.",
                 "В двенадцать часов тридцать минут сто тысяч человек пришли на площадь.",
                 {}) &&
           check("Сумма 1234,56+2 $/4; 4", "Сумма 1234,56+2 $/4; четыре", {{11, 13, decimal}}) &&
           check("Сумма 1234,56+2/4; 4", "Сумма 1234,56+2/4; четыре", {{11, 11, decimal}}) &&
           check("Сумма 1234,56+2+100 000; 4",
                 "Сумма 1234,56+2+100 000; четыре",
                 {{11, 17, decimal}});
}

bool separate_operand_fields(const Check& check) {
    const bool en = check.mode == Mode::En;
    const auto refusal = en ? generic : "Unable to parse Russian decimal";
    bool ok = true;
    for (const std::string op : {"=", "*"}) {
        const auto left = "Сумма 1234,56+2 " + op;
        ok = check(left + "-1 200; 4",
                   left + (en ? "minus one thousand two hundred; four"
                              : "минус одна тысяча двести; четыре"),
                   {{11, 9, refusal}}) &&
             ok;
        for (const std::string sign : {"", "-", "+", "−"}) {
            const auto amount = sign + "100 000 руб.";
            const auto input = left + amount + "; 4";
            if (en)
                ok = check(input,
                           left + amount + "; four",
                           {{11, 9, refusal}, {left.size(), amount.size() - 1, generic}}) &&
                     ok;
            else if (sign.empty() || sign == "-")
                ok = check(input,
                           left + (sign.empty() ? "" : "минус ") + "сто тысяч рублей; четыре",
                           {{11, 9, refusal}}) &&
                     ok;
            else
                ok = check(input,
                           left + amount + "; четыре",
                           {{11, 9, refusal},
                            {left.size(), sign == "+" ? 8u : amount.size() - 1, generic}}) &&
                     ok;
        }
    }
    for (const std::string op : {"×", "÷"}) {
        for (const std::string operand : {"2.5", "2,5"}) {
            const auto field = "1" + op + operand + "+1 200%";
            for (const std::string end : {";", "!", "?", "/4;"}) {
                const auto left = "Сумма " + field + end;
                const auto input = left + " 4 руб.";
                const auto length = field.size() + end.size() - 1;
                if (en)
                    ok = check(input,
                               input,
                               {{14, length - 3, generic}, {left.size() + 1, 8, generic}}) &&
                         ok;
                else
                    ok = check(input,
                               left + " четыре рубля.",
                               {{11,
                                 length,
                                 check.mode == Mode::Segment
                                     ? mixed
                                     : "Unable to inflect a protected noun continuation"}},
                               check.mode != Mode::Ru) &&
                         ok;
            }
        }
    }
    return ok;
}

bool complete_grouped_operands(const Check& check) {
    const bool en = check.mode == Mode::En;
    const auto refusal = en ? generic : "Unable to parse Russian decimal";
    const auto tail = en ? "; four" : "; четыре";
    bool ok = true;
    if (!en) {
        // The two warnings must match the fields in isolation, not just
        // cover some prefix of the concatenation.
        for (const std::string gap : {"; ", " "}) {
            const auto left = "Вес АБ-7,1" + gap;
            ok = check(left + "1 200,50 кг; 4",
                       left + "1 200,50 кг; четыре",
                       {{11, 4, generic}, {left.size(), 8, generic}}) &&
                 ok;
            ok = check(left + "1 200.50 кг; 4",
                       left + "1 200.50 кг; четыре",
                       {{11, 4, generic}, {left.size(), 13, generic}}) &&
                 ok;
            ok = check(left + "100 000 руб.; 4",
                       left + "сто тысяч рублей; четыре",
                       {{11, 4, generic}}) &&
                 ok;
        }
    }
    for (const auto* token :
         {"1 200,50-2 500.5 кг", "+1 200,50—2 500.5 кг", "1,5-1 200,50 кг", "1,5+2 500.5 кг"}) {
        const auto text = std::string("Вес ") + token;
        ok = check(text + "; 4", text + tail, {{7, text.size() - 7, generic}}) && ok;
    }
    std::string chain = "1234,56+2";
    for (int count = 1; count <= 32; ++count) {
        chain += "+100 000";
        if (count <= 3 || count == 32) {
            const auto text = "Сумма " + chain;
            ok = check(text + "; 4", text + tail, {{11, chain.size(), refusal}}) && ok;
        }
    }
    ok = check("Сумма 1234,56+2 =100 000; 4",
               en ? "Сумма 1234,56+2 =one hundred thousand; four"
                  : "Сумма 1234,56+2 =сто тысяч; четыре",
               {{11, 9, refusal}}) &&
         ok;
    const bool automatic = check.mode == Mode::Auto || check.mode == Mode::Segment;
    for (const std::string op : {"×", "÷"}) {
        const auto text = "Сумма 1234,56+2" + op + "100 000";
        ok = check(text + "; 4",
                   text + tail,
                   {{11, 18, check.mode == Mode::Segment ? mixed : refusal}},
                   automatic) &&
             ok;
    }
    ok = check("Тест 4×2 000/ 3 метра; 4",
               std::string("Тест 4×2 000/ 3 метра") + tail,
               {{9,
                 en || check.mode == Mode::Segment ? 11u : 22u,
                 check.mode == Mode::Segment ? mixed : generic}},
               automatic) &&
         ok;
    ok = check("Вес 100 000-200 000 руб.; 4",
               std::string("Вес 100 000-200 000 руб.") + tail,
               {{7, 22, generic}}) &&
         ok;
    ok = check("Сумма 1234,56+2+100 000 192.168.1.1; 4",
               std::string("Сумма 1234,56+2+100 000 192.168.1.1") + tail,
               {{11, 17, refusal}}) &&
         ok;
    ok = check("Оплата 2000,00+192.168.1.1; 4",
               std::string("Оплата 2000,00+192.168.1.1") + tail,
               {{13, 8, generic}}) &&
         ok;
    for (const std::string token : {"1234,56+2 #100 234", "1234,56+2$100 234"}) {
        const auto text = "Сумма " + token;
        ok = check(text + "; 4", text + tail, {{11, token.size(), refusal}}) && ok;
    }
    for (const std::string gap : {" ", "\t", "\u00a0", "\u202f"}) {
        const auto text = "Вес 1234,56-1 200,50" + gap + "кг";
        ok = check(text + "; 4",
                   text + tail,
                   {{7, text.size() - 7, en ? generic : refusal}},
                   false,
                   std::string("Вес 1234,56-1 200,50 кг") + tail) &&
             ok;
    }
    if (!en) {
        ok = check("Сумма 1234,56+2 $100 000 руб.; 4",
                   "Сумма 1234,56+2 $100 000 руб.; четыре",
                   {{11, 18, refusal}}) &&
             ok;
        ok = check("Сумма 1234,56+2+100 000+100 000 руб.; 4",
                   "Сумма 1234,56+2+100 000+100 000 руб.; четыре",
                   {{11, 25, refusal}}) &&
             ok;
        ok = check("Сумма 1234,56+2+100 000+12:30 100 000; 4",
                   "Сумма 1234,56+2+100 000+12:30 сто тысяч; четыре",
                   {{11, 23, refusal}}) &&
             ok;
    }
    return ok;
}

bool rejected_compounds(const Check& check) {
    const bool automatic = check.mode == Mode::Auto || check.mode == Mode::Segment;
    const auto count = check.mode == Mode::En ? "zero" : "ноль";
    const auto weight =
        check.mode == Mode::En || check.mode == Mode::Segment ? "two kilograms." : "два kg.";
    for (const auto* gap : {" ", "\u00a0", "\u202f"}) {
        const auto label = std::string("Order #12") + gap;
        if (!check(label + "000 шт.; 2 kg.",
                   label + count + " шт.; " + weight,
                   {},
                   automatic,
                   std::string("Order #12 ") + count + " шт.; " + weight))
            return false;
    }
    if (!check(
            "Цена $1 234USD сегодня.", "Цена $1 234USD сегодня.", {{9, 9, generic}}, automatic) ||
        !check("Сумма 4 000..2 000 mm; 4",
               check.mode == Mode::En ? "Сумма 4 000..2 000 mm; four"
                                      : "Сумма 4 000..2 000 mm; четыре",
               {{11, 12, generic}},
               automatic))
        return false;
    if (check.mode == Mode::En)
        return check("1%January 2, 2024",
                     "1%January second, two thousand twenty four",
                     {{0, 9, generic}}) &&
               check("1%in 2024", "1%in two thousand twenty four", {{0, 4, generic}}) &&
               check("in 2001.January 2, 2024",
                     "in 2001.January two, two thousand twenty four",
                     {{3, 12, generic}}) &&
               check("$1,234.502", "$1,234.502", {{0, 10, "Unable to parse English currency"}}) &&
               check("$1,234.50", "one thousand two hundred thirty four dollars fifty cents", {});
    constexpr auto inflection = "Unable to inflect a compound numeric surface";
    constexpr auto continuation = "Unable to inflect a protected noun continuation";
    const bool segment = check.mode == Mode::Segment;
    const std::vector<Diagnostic> ordered =
        segment ? std::vector<Diagnostic>{{0, 13, mixed}, {15, 8, mixed}}
                : std::vector<Diagnostic>{{15, 8, generic}, {0, 13, generic}};
    if (!check("после 2 000-2 kg",
               "после 2 000-2 kg",
               {{11, segment ? 10U : 7U, segment ? mixed : generic}},
               automatic) ||
        !check("после 2 000%2 kg",
               "после 2 000%2 kg",
               {{11, segment ? 10U : 7U, segment ? mixed : generic}},
               automatic) ||
        !check("2 001руб́; 2 кгх", "2 001руб́; 2 кгх", ordered) ||
        !check("2 001руб́; 4", "2 001руб́; четыре", {{0, 13, segment ? mixed : generic}}) ||
        !check("2 002 задачи#4", "2 002 задачи#4", {{0, 20, continuation}}) ||
        !check("во 1500 книгу / +01см,",
               "во 1500 книгу / +01см,",
               {{5, 25, segment ? mixed : generic}}) ||
        !check("2 000 года2", "2 000 года2", {{0, 15, continuation}}) ||
        !check("12 000 книгу", "12 000 книгу", {{0, 17, generic}}) ||
        !check("12 000 книг", "двенадцать тысяч книг", {}))
        return false;
    if (segment && !check("OpenAI +1 002 задачи", "OpenAI +1 002 задачи", {{7, 6, generic}}, true))
        return false;
    if (!check(
            "после 2 000200 kg", "после 2 000200 kg", {{11, 8, generic}}, check.mode != Mode::Ru) ||
        !check("после 2 2 kg",
               segment ? "после двух two kilograms" : "после двух два kg",
               {},
               check.mode != Mode::Ru) ||
        !check("после 2 000x", "после 2 000x", {{11, 6, generic}}, check.mode != Mode::Ru) ||
        !check("после 2 000я", "после 2 000я", {{11, 7, generic}}) ||
        !check("после 2 000́ слово", "после 2 000́ слово", {{11, 7, generic}}) ||
        !check("после 2 000,5 кг", "после 2 000,5 кг", {{11, 7, generic}}) ||
        !check("после 0 123", "после ста двадцати трёх", {}) ||
        !check("после 2 000 руб.", "после 2 000 руб.", {{11, 13, inflection}}) ||
        !check("из 2 000; 4", "из 2 000; четыре", {{5, 5, "Unable to inflect compound genitive"}}))
        return false;
    for (const auto* sep : {". ", "; "}) {
        const auto size = std::string("Размер 3×4") + sep;
        if (!check(size + "2 кг.",
                   size + "два килограмма.",
                   {{13, 4, segment ? mixed : continuation}},
                   check.mode != Mode::Ru))
            return false;
    }
    for (const auto* sign : {"", "+", "-", "−", "$", "$−"}) {
        const auto marked = std::string(sign) + "1234,2 000 кѓ";
        const std::vector<Diagnostic> one = {{0, marked.size(), segment ? mixed : generic}};
        if (!check(marked, marked, one) ||
            !check(marked + " слово; 4", marked + " слово; четыре", one))
            return false;
    }
    if (!check("-$1234,2 000 кѓ", "-$1234,2 000 кѓ", {{0, 19, segment ? boundary : generic}}))
        return false;
    return !segment ||
           (check("до 1,2 2 kg",
                  "до 1,2 two kilograms",
                  {{5, 3, "Unable to inflect a genitive decimal"}},
                  true) &&
            check("тест 1January 2, 2024",
                  "тест oneJanuary two, two thousand twenty four",
                  {},
                  true) &&
            check("после 2GB", "после two gigabytes", {}, true) &&
            check("после 1-2 kg", "после 1-2 kg", {{11, 6, mixed}}, true) &&
            check("Цена: 1234,2 000 mm", "Цена: 1234,2 000 mm", {{10, 13, mixed}}, true));
}

bool nonbreaking_groups(const Check& check) {
    const auto message = check.mode == Mode::Segment ? mixed : generic;
    for (const auto* space : {"\u00a0", "\u202f"}) {
        const auto group = std::string("2") + space + "000";
        for (const auto* sign : {"", "+", "-", "−"}) {
            const auto quantity = sign + group + " кѓ";
            for (const auto* tail : {"", ";", "."}) {
                if (!check(quantity + tail,
                           quantity + tail,
                           {{0, quantity.size(), message}},
                           false,
                           std::string(sign) + "2 000 кѓ" + tail))
                    return false;
            }
        }
        const auto marked = group + " кѓ";
        if (!check(marked + " слово",
                   marked + " слово",
                   {{0, marked.size(), message}},
                   false,
                   "2 000 кѓ слово"))
            return false;
        const auto input = "до " + group + " руб.";
        const auto suffix = check.mode == Mode::En ? 7u : check.mode == Mode::Segment ? 8u : 0u;
        const std::vector<Diagnostic> rejected = {{5, group.size() + suffix, message}};
        if (!check.expect(input, false, input, rejected))
            return false;
        if (check.mode == Mode::En ? !check.expect(input, true, "до 2 000 руб.", rejected)
                                   : !check.expect(input, true, "до две тысячи рублей.", {}))
            return false;
    }
    return true;
}

bool group_separators(const Check& check) {
    const auto four = check.mode == Mode::En ? "four" : "четыре";
    for (const std::string space : {" ", "\u00a0", "\u202f"}) {
        const auto group = "2" + space + "000";
        for (const auto* sign : {"+", "-", "−"}) {
            const auto stem = std::string("Цена:") + sign;
            if (!check(stem + group + "; 4",
                       stem + group + "; " + four,
                       {{9, (std::string(sign) + group).size(), colon}},
                       false,
                       stem + "2 000; " + four))
                return false;
        }
        if (check.mode != Mode::En &&
            !check("Тариф 1234," + group + "; 4",
                   "Тариф 1234," + group + "; четыре",
                   {{11, 5 + group.size(), "Unable to parse Russian decimal"}},
                   false,
                   "Тариф 1234,2 000; четыре"))
            return false;
        if (check.mode == Mode::Segment) {
            for (const std::string dash : {"–", "—"}) {
                const auto amount = "2 000 " + dash + space + "3 000 ₽";
                if (!check("Цена " + amount + "; 4",
                           "Цена " + amount + "; четыре",
                           {{9, amount.size(), mixed}},
                           false,
                           "Цена 2 000 " + dash + " 3 000 ₽; четыре"))
                    return false;
            }
        }
        if (space != " " && (check.mode == Mode::Ru || check.mode == Mode::Auto)) {
            for (const auto& gap : {space, space + " ", " " + space, space + "\t", "\t" + space}) {
                const auto value = "2" + gap + "000";
                const auto full = "после " + value + " рублей";
                const auto brief = "до " + value + " руб.";
                if (!check.expect(full, false, full, {{11, value.size(), generic}}) ||
                    !check.expect(brief, false, brief, {{5, value.size(), generic}}))
                    return false;
            }
        }
    }
    return true;
}

bool order(const Check& check) {
    const auto message = check.mode == Mode::Segment ? mixed : generic;
    const std::string amount = "+2,50 руб./2";
    const std::string grouped = "1 250,50 руб.";
    const std::string unit = "2 ГБ/день";
    const std::string year = "В 2024году. Вес 2 кг/сутки.";
    if (check.mode == Mode::En) {
        // English has no Russian unit formatter. Its interpretation is unchanged.
        return check(amount, "+2,50 руб./two", {{0, 12, generic}}) &&
               check(amount + " и " + unit, "+2,50 руб./two и two ГБ/день", {{0, 12, generic}}) &&
               check(unit + " и " + amount, "two ГБ/день и +2,50 руб./two", {{19, 12, generic}}) &&
               check(grouped, grouped, {{0, 15, generic}}) &&
               check(grouped + " и " + unit, grouped + " и two ГБ/день", {{0, 15, generic}}) &&
               check(unit + " и " + grouped, "two ГБ/день и " + grouped, {{19, 15, generic}}) &&
               check(year, year, {{24, 17, generic}});
    }
    for (const auto& price : {amount, grouped}) {
        if (!check(price, price, {{0, price.size(), message}}))
            return false;
        for (const auto& left : {price, unit}) {
            const auto& right = left == unit ? price : unit;
            const auto input = left + " и " + right;
            if (!check(input,
                       input,
                       {{0, left.size(), message}, {left.size() + 4, right.size(), message}}))
                return false;
        }
    }
    return check(year, year, {{3, 12, generic}, {24, 17, message}}) &&
           check("Вес 2 кг/сутки. В 2024году.",
                 "Вес 2 кг/сутки. В 2024году.",
                 {{7, 17, message}, {29, 12, generic}});
}

bool money(const Check& check) {
    const auto message = check.mode == Mode::Segment ? mixed : generic;
    const auto four = check.mode == Mode::En ? "four" : "четыре";
    const std::string prefix = "Тариф ";
    for (const std::string sign : {"", "+", "-", "−"}) {
        for (const auto* number : {"2 ₽", "2 000 ₽", "2 001 003 ₽", "2 001,5 ₽"}) {
            const auto core = sign + number;
            for (const auto* tail : {"", "/4", " /4", " / 4", "#4", " #4", " # 4", "́", "́ж", "а"}) {
                const auto token = core + tail;
                const auto input = prefix + token;
                if (!check(input, input, {{11, token.size(), message}}))
                    return false;
            }
            for (const auto* tail : {"x", "́a"}) {
                const auto token = core + tail;
                const auto input = prefix + token;
                if (!check(input,
                           input,
                           {{11, token.size(), message}},
                           check.mode == Mode::Auto || check.mode == Mode::Segment))
                    return false;
            }
            const auto base = prefix + core;
            if (!check(base + ".", base + ".", {{11, core.size(), message}}) ||
                !check(base + "́ слово", base + "́ слово", {{11, core.size() + 2, message}}))
                return false;
            for (const auto* separator : {" ", "; "})
                if (!check(base + separator + "4",
                           base + separator + four,
                           {{11, core.size(), message}}))
                    return false;
        }
    }
    const auto first = check.mode == Mode::En ? "one" : "один";
    return check("Тариф\t−2  \t000 ₽; 4",
                 std::string("Тариф\t−2  \t000 ₽; ") + four,
                 {{11, 14, message}},
                 false,
                 prefix + "−2 000 ₽; " + four) &&
           check("Тариф 1 23 ₽", prefix + first + " 23 ₽", {{13, 6, message}}) &&
           check("Тариф 1. 200 ₽", prefix + first + ". 200 ₽", {{14, 7, message}});
}

bool intersections(const Check& check) {
    const auto message = check.mode == Mode::Segment ? mixed : generic;
    const bool automatic = check.mode == Mode::Auto;
    for (const std::string input : {"1$#x:-1", "1$#x:-1,$—x́"}) {
        const std::size_t length = input.size() == 7 ? 2 : 4;
        if (!check(input, input, {{5, length, colon}, {0, 4, generic}}))
            return false;
    }
    for (const std::string prefix : {"https://example.org/a/3 и ", "dev@example.org и "}) {
        const auto input = prefix + "2 000 ₽";
        if (!check(input, input, {{prefix.size(), 9, message}}, automatic))
            return false;
    }
    if (check.mode != Mode::Ru) {
        const std::string first = "$2.50/2 and 2 kg/day";
        const std::string second = "2 kg/day and $2.50/2";
        if (!check(first, first, {{0, 7, generic}, {12, 8, generic}}) ||
            !check(second, second, {{0, 8, generic}, {13, 7, generic}}) ||
            !check("2 001 kg/day", "2 001 kg/day", {{0, 12, generic}}) ||
            !check("2 001 kg", "two thousand one kilograms", {}))
            return false;
    }
    if (check.mode == Mode::En)
        return true;
    for (const std::string prefix : {"RTX-4090 — ", "V2.1.0 — "}) {
        const auto input = prefix + "1 250,50 руб.";
        if (!check(input, input, {{prefix.size(), 16, message}}, automatic))
            return false;
    }
    const std::string overlap = "Тест OpenAI после 2 kg/4 ₽";
    const std::string compound = "1 GB+2 руб./4";
    if (!check(overlap, overlap, {{27, 10, message}}, automatic || check.mode == Mode::Segment) ||
        !check(compound, compound, {{0, 16, message}}, automatic) ||
        !check("2e+3 рублей", "2e+3 рублей", {}, automatic) ||
        !check("2 001 руб.", "две тысячи один рубль.", {}))
        return false;
    for (const std::string token : {"2 001 руб./4", "2 001 кг/4", "2 001 кѓ", "1 001,1,234 руб."})
        if (!check(token, token, {{0, token.size(), message}}))
            return false;
    if (check.mode == Mode::Segment) {
        const std::string input = "E$xxE, #12-$12. Тест.";
        const auto unparsed = "Unable to parse mixed-language candidate";
        return check(input, input, {{10, 4, boundary}}) &&
               check("Report 2 001 руб.", "Report 2 001 руб.", {{7, 13, unparsed}}, true) &&
               check("Тариф 2 001 kg", "Тариф 2 001 kg", {{11, 8, unparsed}}, true) &&
               check("Тест English 1. 200 кг", "Тест English one. двести килограммов", {}, true);
    }
    return true;
}

bool calendar_and_technical_neighbors(const Check& check) {
    const bool segment = check.mode == Mode::Segment;
    const bool ru = check.mode == Mode::Ru;
    const bool en = check.mode == Mode::En;
    // An embedded governor remains literal, but its source run still owns
    // the later Russian noun warning. Mixed admission owns the digits only.
    const Diagnostic embedded =
        en        ? Diagnostic{17, 1, generic}
        : segment ? Diagnostic{4, 14, mixed}
                  : Diagnostic{1, 17, "Unable to inflect a protected noun continuation"};
    if (!check("xВ 2024 году9",
               en ? "xВ two thousand twenty four году9" : "xВ 2024 году9",
               {embedded},
               !ru && !en) ||
        !check("В 2024 году9",
               en ? "В two thousand twenty four году9" : "В 2024 году9",
               {{en ? 16u : 3u, en ? 1u : 14u, generic}}))
        return false;
    // A year governor consumes ASCII regex whitespace, whereas an independent
    // mixed measurement requires a narrower left delimiter. Keep both rules.
    if (!check("В\v\f2024\v\fгоду",
               en ? "В\v\ftwo thousand twenty four\v\fгоду"
                  : "В\v\fдве тысячи двадцать четвёртом\v\fгоду",
               {},
               false,
               en ? "В two thousand twenty four году" : "В две тысячи двадцать четвёртом году") ||
        !check("за\v\f2024\v\fгод.",
               en ? "за\v\ftwo thousand twenty four\v\fгод."
                  : "за\v\fдве тысячи двадцать четвёртый\v\fгод.",
               {},
               false,
               en ? "за two thousand twenty four год." : "за две тысячи двадцать четвёртый год.") ||
        !check("В\v\f2024\v\fгоду/4",
               en ? "В\v\ftwo thousand twenty four\v\fгоду/4" : "В\v\f2024\v\fгоду/4",
               {{en ? 19u : 4u, en ? 1u : 16u, generic}},
               false,
               en ? "В two thousand twenty four году/4" : "В 2024 году/4"))
        return false;
    const std::string standalone = "Тест English\v\f5kg";
    if (segment && (!check.expect(standalone, false, standalone, {{18, 3, boundary}}, true) ||
                    !check.expect(standalone, true, "Тест English five kilograms", {}, true)))
        return false;
    const auto message = segment ? mixed : generic;
    const std::string attached = "Тест 5 кг/-02.01.2020/2/4";
    if (!check(attached, attached, {{9, 22, message}}) ||
        !check("OpenAI:-02.01.2020/2; 4",
               ru ? "OpenAI:-02.01.2020/2; четыре" : "OpenAI:-02.01.2020/2; four",
               {{7, 13, colon}}))
        return false;
    if (!ru && (!check("January 2, 2024 kg/4",
                       "January second, two thousand twenty four kg/4",
                       {{19, 1, generic}}) ||
                !check("January 2, 2024/2 kg/4", "January 2, 2024/2 kg/4", {{0, 22, generic}}) ||
                !check("In 2024 kg/4", "In two thousand twenty four kg/4", {{11, 1, generic}}) ||
                !check("in 2024/2 kg/4", "in 2024/2 kg/4", {{3, 11, generic}})))
        return false;
    const std::string query = "http://x/1?cost=−2,50 руб./2a";
    if (check.mode == Mode::En)
        return check(query, query, {}) &&
               check("Дата 02.01.2020.", "Дата 02.01.2020.", {{9, 10, generic}});
    if (!check(query, query, {{16, 18, generic}}, !ru) ||
        !check("Дата 02.01.2020.", "Дата второе января две тысячи двадцатого года.", {}))
        return false;
    if (!segment)
        return true;
    const std::string hash = "OpenAI:#2,50 руб./2 и +2 руб./4";
    const std::string date = "Report January 2, 2024/2 кг";
    const std::string tail = "Report: −02.01.2020/2 и +2 руб./4";
    return check(hash, hash, {{8, 14, generic}, {26, 12, mixed}}, true) &&
           check(date, date, {{7, 22, mixed}}, true) &&
           check(tail, tail, {{27, 12, mixed}, {8, 18, generic}}, true) &&
           check("OpenAI: план 2,123 ₽; 4", "OpenAI: план 2,123 ₽; four", {{17, 9, mixed}}, true);
}

// Cases adapted from the independent review of 59437b5. Check warning
// messages in addition to the review probe's text and byte ranges. The
// rejected date-tail control already runs in calendar_and_technical_neighbors.
bool grouped_owner_boundaries(const Check& check) {
    bool ok = true;
    if (check.mode == Mode::Segment) {
        for (const std::string sign : {"−", "+", "-"}) {
            const auto amount = sign + "2 000 ₽";
            for (const std::string prefix : {"Тариф,", "Тариф, "}) {
                const auto input = prefix + amount;
                ok = check(input, input, {{prefix.size(), amount.size(), mixed}}) && ok;
            }
        }
        ok = check("Тариф:2 001 ₽", "Тариф:2 001 ₽", {{11, 9, mixed}}) && ok;
    }

    if (check.mode != Mode::Ru) {
        for (const std::string unit : {" 100 km/h", " 10 km/h", ", 100 km/h"}) {
            const auto begin = 15 + unit.find_first_of("0123456789");
            const auto length = 15 + unit.size() - begin;
            ok = check("January 2, 2024" + unit,
                       "January second, two thousand twenty four" + unit,
                       {{begin, length, generic}}) &&
                 ok;
        }
        ok = check("In 2024 100 km/h was the limit.",
                   "In two thousand twenty four 100 km/h was the limit.",
                   {{8, 8, generic}}) &&
             ok;
        ok = check("In 2024 100 km was the limit.",
                   "In two thousand twenty four one hundred kilometers was the limit.",
                   {}) &&
             ok;
    }

    if (check.mode == Mode::Segment) {
        struct ModelUnitCase {
            const char* prefix;
            const char* number;
            const char* reading;
            const char* spoken_prefix;
        };
        const ModelUnitCase examples[] = {
            {"Видеокарта RTX 4090 ",
             "256",
             "two hundred fifty six",
             "Видеокарта эр ти икс сорок девяносто "},
            {"Тест CUDA 12 ", "100", "one hundred", "Тест CUDA 12 "},
            {"Видеокарта RTX-4090 ", "256", "two hundred fifty six", "Видеокарта RTX-4090 "},
            {"Видеокарта RTX 4090 ", "25", "twenty five", "Видеокарта эр ти икс сорок девяносто "},
            {"Видеокарта RTX 4090 ",
             "1000",
             "one thousand",
             "Видеокарта эр ти икс сорок девяносто "},
        };
        for (const auto& example : examples) {
            const std::string prefix = example.prefix;
            const auto unit = std::string(example.reading) + " millimeters";
            ok = check(prefix + example.number + " mm",
                       prefix + unit,
                       {},
                       true,
                       {},
                       example.spoken_prefix + unit) &&
                 ok;
        }
    }
    if (check.mode == Mode::Ru) {
        for (const std::string amount : {"100 ₽", "100 000 ₽"}) {
            const auto input = "RTX 4090 " + amount;
            ok = check(input,
                       input,
                       {{9, amount.size(), generic}},
                       false,
                       {},
                       "эр ти икс сорок девяносто " + amount) &&
                 ok;
        }
    }
    return ok;
}

bool grouped_owner_neighbors(const Check& check) {
    const bool segment = check.mode == Mode::Segment;
    const bool english = check.mode == Mode::En;
    const auto message = segment ? mixed : generic;
    const auto four = english ? "four" : "четыре";
    const std::string prefix = "Тариф,";
    for (const std::string sign : {"", "+", "-", "−"}) {
        const auto plain = sign + "2 ₽";
        const auto group = sign + "2 000 ₽";
        if (!check(
                prefix + plain, prefix + plain, {{11, plain.size(), segment ? boundary : generic}}))
            return false;
        for (const std::string tail : {"", "́", "́ слово", "x", "ж", ".", "/4", " / 4"}) {
            const auto input = prefix + group + tail;
            const auto length = group.size() + (tail == "́ слово" ? 2
                                                : tail == "."    ? 0
                                                                 : tail.size());
            const bool ambiguous = tail == "x" && (segment || check.mode == Mode::Auto);
            if (!check(input, input, {{11, length, message}}, ambiguous))
                return false;
        }
        if (!check(prefix + group + "; 4",
                   prefix + group + "; " + four,
                   {{11, group.size(), message}}))
            return false;
    }

    if (!check("OpenAI:-2 000 ₽; 4",
               std::string("OpenAI:-2 000 ₽; ") + (check.mode == Mode::Ru ? "четыре" : "four"),
               {{7, 6, colon}}))
        return false;
    for (const std::string dash : {"-", "–"}) {
        const auto input = "OpenAI:-1 000" + dash + "2 000 kg/4";
        if (!check(input, input, {{7, 7 + dash.size(), colon}, {15 + dash.size(), 8, generic}}))
            return false;
    }
    for (const std::string separator : {",", ".", ":"}) {
        const auto input = "OpenAI:-1 000 ₽" + separator + "2 000 kg/4";
        if (!check(input, input, {{7, 6, colon}, {20, 8, generic}}))
            return false;
    }

    if (!english) {
        for (const std::string dash : {"-", "–", "—", " - ", " – ", " — "}) {
            const auto range = "1 000" + dash + "2 000 ₽";
            const auto input = "Цена " + range + "; 4 000 ₽.";
            if (!check(input, input, {{9, range.size(), message}, {11 + range.size(), 9, message}}))
                return false;
        }
        if (!check("Цена 1 000; 2 000 ₽; 4",
                   "Цена одна тысяча; 2 000 ₽; четыре",
                   {{16, 9, message}}) ||
            !check(
                "Цена 1 000 -2 000 ₽; 4", "Цена одна тысяча -2 000 ₽; четыре", {{15, 10, message}}))
            return false;
    }
    if (check.mode != Mode::Ru && (!check("January 2, 2024 100 000 km/h",
                                          "January second, two thousand twenty four 100 000 km/h",
                                          {{16, 12, generic}}) ||
                                   !check("February 29, 2023 100 000 km/h",
                                          "February 29, 2023 100 000 km/h",
                                          {{0, 17, generic}, {18, 12, generic}})))
        return false;
    return !segment ||
           (check("January 2, 2024 100 кг",
                  "January second, two thousand twenty four сто килограммов",
                  {},
                  true) &&
            check("Тест CUDA 12 100 000 ₽", "Тест CUDA 12 100 000 ₽", {{17, 11, mixed}}));
}

bool grouped_amount_after_numeric_separator(const Check& check) {
    if (check.mode != Mode::Segment)
        return true;
    for (const std::string sign : {"+", "-", "−"}) {
        const auto amount = sign + "2 000 ₽";
        const auto second = sign + "3 000 ₽";
        for (const std::string gap : {"", " "}) {
            for (const std::string separator : {",", ":"}) {
                const auto prefix = "Тариф №2" + separator + gap;
                if (!check(prefix + amount,
                           "Тариф №два" + separator + gap + amount,
                           {{prefix.size(), amount.size(), mixed}}))
                    return false;
            }
            const auto list = "Баланс:−2 000 ₽," + gap + second;
            if (!check(list, list, {{13, 8, colon}, {26 + gap.size(), second.size(), mixed}}))
                return false;
        }
    }
    return true;
}

bool overwide_grouped_measurements_and_amounts(const Check& check) {
    const auto unparsed = "Unable to parse mixed-language candidate";
    for (const std::string sign : {"", "+", "-", "−"}) {
        if (check.mode == Mode::Segment) {
            for (const std::string number : {"1234 567", "1 234 567"}) {
                for (const std::string ending : {" ₽", ",89 ₽"}) {
                    const auto amount = sign + number + ending;
                    const auto input = "Цена " + amount;
                    if (!check(input, input, {{9, amount.size(), mixed}}))
                        return false;
                }
                const auto unit = sign + number + " kg";
                const auto input = "Вес " + unit;
                const auto message = number == "1234 567" ? generic : unparsed;
                if (!check(input, input, {{7, unit.size(), message}}, true))
                    return false;
            }
        } else if (check.mode == Mode::Ru || check.mode == Mode::En) {
            const auto unit = sign + (check.mode == Mode::Ru ? "1234 567 кг" : "1234 567 kg");
            const auto input = (check.mode == Mode::Ru ? "Вес " : "Weight ") + unit;
            if (!check(input, input, {{7, unit.size(), generic}}))
                return false;
        }
    }

    // A wide first run is malformed only when it is followed by a group.
    // Retain genuine groups (one, two or three leading digits) and plain 1234.
    if (check.mode == Mode::Ru)
        return check("Вес 1234 кг", "Вес одна тысяча двести тридцать четыре килограмма", {}) &&
               check("Вес 1 234 кг", "Вес одна тысяча двести тридцать четыре килограмма", {}) &&
               check("Вес 12 345 кг", "Вес двенадцать тысяч триста сорок пять килограммов", {}) &&
               check("Вес 123 456 кг",
                     "Вес сто двадцать три тысячи четыреста пятьдесят шесть килограммов",
                     {});
    if (check.mode == Mode::En)
        return check(
                   "Weight 1234 kg", "Weight one thousand two hundred thirty four kilograms", {}) &&
               check("Weight 1 234 kg",
                     "Weight one thousand two hundred thirty four kilograms",
                     {}) &&
               check("Weight 12 345 kg",
                     "Weight twelve thousand three hundred forty five kilograms",
                     {}) &&
               check("Weight 123 456 kg",
                     "Weight one hundred twenty three thousand four hundred fifty six kilograms",
                     {});
    return true;
}

bool signed_colon_grouped_ranges(const Check& check) {
    const bool automatic = check.mode == Mode::Auto || check.mode == Mode::Segment;
    for (const std::string sign : {"+", "-", "−"}) {
        const auto amount = sign + "1 000 — 1 250 руб.";
        const auto price = "Price:" + amount;
        const auto first_head = (sign + "1 000 — 1").size();
        if (!check(
                price, price, {{6, first_head, colon}, {7 + first_head, 10, generic}}, automatic))
            return false;

        const auto left = sign + "2 000 GB/4";
        const std::string join = " — ";
        const std::string right = "1 250,50 руб.";
        const auto range = left + join + right;
        const auto label = "OpenAI:" + range;
        const auto second_head = left.size() + join.size() + 1;
        if (!check(
                label, label, {{7, second_head, colon}, {8 + second_head, 13, generic}}, automatic))
            return false;

        // A space immediately after the colon does not invoke that owner.
        if (check.mode == Mode::Segment) {
            const auto spaced_price = "Price: " + amount;
            const auto spaced_label = "OpenAI: " + range;
            if (!check(spaced_price,
                       spaced_price,
                       {{7, amount.size(), "Unable to parse mixed-language candidate"}},
                       true) ||
                !check(
                    spaced_label,
                    spaced_label,
                    {{8, left.size(), mixed}, {8 + left.size() + join.size(), right.size(), mixed}},
                    true))
                return false;
        }
    }

    const auto four = check.mode == Mode::Ru ? "четыре" : "four";
    for (const std::string dash : {" - ", " – ", " — "}) {
        const auto range = "-1 000" + dash + "2 000 kg/4";
        const auto prefix = "OpenAI:" + range + "; ";
        const auto head = 7 + dash.size();
        if (!check(prefix + "4", prefix + four, {{7, head, colon}, {8 + head, 8, generic}}))
            return false;
    }
    if (check.mode == Mode::Segment && !check("Price:-1 000 — 1 250 руб.,−3 000 ₽; 4",
                                              "Price:-1 000 — 1 250 руб.,−3 000 ₽; four",
                                              {{6, 12, colon}, {19, 11, generic}, {31, 12, mixed}},
                                              true))
        return false;

    for (const std::string number : {"250", "250́,50"}) {
        const auto suffix = number + " руб.";
        for (const std::string connector : {"/4", " /4", " # 4"}) {
            const auto input = "Price:-1 000 — 1 " + suffix + connector;
            if (!check(input,
                       input,
                       {{6, 12, colon}, {19, suffix.size() + connector.size(), generic}},
                       automatic))
                return false;
        }
        const auto phrase = "Price:-1 000 — 1 " + suffix + " далее ";
        if (!check(phrase + "4",
                   phrase + (check.mode == Mode::En ? "four" : "четыре"),
                   {{6, 12, colon}, {19, suffix.size() - 1, generic}},
                   automatic))
            return false;
    }

    return check("OpenAI:-1 000 — plain; 4",
                 std::string("OpenAI:-1 000 — plain; ") + four,
                 {{7, 6, colon}}) &&
           check("OpenAI:-1 000 — 20 101 000 ₽/4",
                 "OpenAI:-1 000 — 20 101 000 ₽/4",
                 {{7, 13, colon}, {21, 13, generic}}) &&
           check("Price:-1 000–1 250 руб.",
                 "Price:-1 000–1 250 руб.",
                 {{6, 10, colon}, {17, 10, generic}},
                 automatic) &&
           check("Price:+1234 567 kg", "Price:+1234 567 kg", {{6, 5, colon}, {12, 6, generic}});
}

bool fe735_boundary_regressions() {
    struct ExpectedWarning {
        WarningCode code;
        std::size_t offset;
        std::size_t length;
        std::string_view message;
    };
    const auto run = [](const std::string& input,
                        const TextFrontendOptions& options,
                        const std::string& expected,
                        const std::vector<ExpectedWarning>& expected_warnings) {
        const auto result = TextFrontend{}.process(input, options);
        if (result.original_text != input || result.normalized_text != expected ||
            result.pronunciation_text != expected ||
            result.warnings.size() != expected_warnings.size())
            return false;
        for (std::size_t i = 0; i < expected_warnings.size(); ++i) {
            const auto& actual = result.warnings[i];
            const auto& wanted = expected_warnings[i];
            if (actual.code != wanted.code || actual.offset != wanted.offset ||
                actual.length != wanted.length || actual.message != wanted.message)
                return false;
        }
        return true;
    };

    constexpr auto generic_message = "Unsupported numeric-like candidate preserved verbatim";
    constexpr auto unparsed_message = "Unable to parse mixed-language candidate";
    constexpr auto decimal_message = "Unable to parse Russian decimal";
    constexpr auto segmented_message =
        "Mixed Cyrillic/Latin input uses segmented candidate normalization";
    const auto ru = [](bool cleanup) {
        TextFrontendOptions options;
        options.language = Language::Russian;
        options.cleanup_spacing = cleanup;
        return options;
    };
    const auto segment = [](bool cleanup) {
        TextFrontendOptions options;
        options.language = Language::Auto;
        options.mixed_language_policy = MixedLanguagePolicy::SegmentCandidates;
        options.cleanup_spacing = cleanup;
        return options;
    };
    const auto unresolved = [](std::size_t offset, std::size_t length, std::string_view message) {
        return ExpectedWarning{WarningCode::UnresolvedNumber, offset, length, message};
    };
    const auto ambiguous = [&](std::size_t length) {
        return ExpectedWarning{WarningCode::AmbiguousNormalization, 0, length, segmented_message};
    };

    const std::string first = "January 2, 2024,12 345 ,1234 567 руб";
    const std::string second = "January 2, 2024,2 000 1234 567 руб.";
    const std::string lexical = "in 2024,12 345\t-1234 567 kg";
    const std::string slash = "January 2, 2024,2 000/−4 001 руб.";
    if (!run(first,
             ru(false),
             "January два, 2024,12 345 ,1234 567 руб",
             {unresolved(24, 15, generic_message), unresolved(11, 11, decimal_message)}) ||
        !run(second,
             ru(false),
             "January два, 2024,2 000 1234 567 руб.",
             {unresolved(22, 16, generic_message), unresolved(11, 10, decimal_message)}) ||
        !run(lexical,
             ru(false),
             lexical,
             {unresolved(15, 12, generic_message), unresolved(3, 11, decimal_message)}))
        return false;

    if (!run(first,
             segment(false),
             first,
             {ambiguous(first.size()),
              unresolved(0, 22, generic_message),
              unresolved(24, 15, unparsed_message)}) ||
        !run(second,
             segment(false),
             second,
             {ambiguous(second.size()),
              unresolved(0, 21, generic_message),
              unresolved(22, 16, unparsed_message)}) ||
        !run(lexical,
             segment(false),
             lexical,
             {unresolved(3, 11, generic_message), unresolved(15, 12, generic_message)}) ||
        !run(slash,
             segment(false),
             slash,
             {ambiguous(slash.size()),
              unresolved(0, 21, generic_message),
              unresolved(22, 16, unparsed_message)}))
        return false;

    return run(first,
               segment(true),
               "January 2, 2024,12 345,1234 567 руб",
               {ambiguous(first.size()),
                unresolved(0, 28, generic_message),
                unresolved(29, 10, unparsed_message)}) &&
           run(second,
               segment(true),
               second,
               {ambiguous(second.size()),
                unresolved(0, 21, generic_message),
                unresolved(22, 16, unparsed_message)}) &&
           run(lexical,
               segment(true),
               "in 2024,12 345 -1234 567 kg",
               {unresolved(3, 11, generic_message), unresolved(15, 12, generic_message)}) &&
           run(slash,
               segment(true),
               slash,
               {ambiguous(slash.size()),
                unresolved(0, 21, generic_message),
                unresolved(22, 16, unparsed_message)});
}

} // namespace

int main() {
    bool ok = true;
    for (const auto mode : {Mode::Ru, Mode::En, Mode::Auto, Mode::Segment}) {
        const Check check{mode, {}};
        ok = independent_decimal_fields(check) && ok;
        ok = fields_after_decimal(check) && ok;
        ok = currency_after_decimal(check) && ok;
        ok = dotted_measurements(check) && ok;
        ok = attached_numeric_fields(check) && ok;
        ok = numeric_ownership_after_late_protection(check) && ok;
        ok = dotted_measurement_context_space(check) && ok;
        ok = grouped_field_and_integer_continuation(check) && ok;
        ok = separate_operand_fields(check) && ok;
        ok = complete_grouped_operands(check) && ok;
        ok = governed_group_before_protection(check) && ok;
        ok = group_separators(check) && ok;
        ok = rejected_compounds(check) && ok;
        if (!nonbreaking_groups(check) || !order(check) || !money(check) || !intersections(check) ||
            !calendar_and_technical_neighbors(check))
            return 1;
        ok = grouped_owner_boundaries(check) && ok;
        ok = grouped_owner_neighbors(check) && ok;
        ok = grouped_amount_after_numeric_separator(check) && ok;
        ok = overwide_grouped_measurements_and_amounts(check) && ok;
        ok = signed_colon_grouped_ranges(check) && ok;
    }
    return ok && fe735_boundary_regressions() ? 0 : 1;
}
