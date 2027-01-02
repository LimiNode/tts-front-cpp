#include "tts_front/core/normalization_support.hpp"
#include "tts_front/core/numeric_scanner.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <string>
#include <string_view>
#include <tts_front.hpp>
#include <vector>

namespace {

// Isolate removal cost: tokenization can hide a quadratic replacement loop
// in the fitted slope of the public RU workload.
bool replace_warnings(std::size_t count) {
    constexpr auto code = tts_front::WarningCode::UnresolvedNumber;
    std::vector<tts_front::TextWarning> warnings;
    tts_front::detail::WarningSink sink(warnings);
    for (std::size_t i = 0; i != count; ++i)
        sink.add(code, "old", {7 * i + 4, 1});
    for (std::size_t i = 0; i != count; ++i)
        sink.replace_warning(code, {7 * i + 4, 1}, "whole", {7 * i, 5});
    sink.compact_replacements();
    if (warnings.size() != count)
        return false;
    for (std::size_t i = 0; i != count; ++i) {
        const auto& warning = warnings[i];
        if (warning.code != code || warning.offset != 7 * i || warning.length != 5 ||
            warning.message != "whole")
            return false;
    }
    return true;
}

bool is_field_workload(std::string_view kind) {
    return kind == "adjacent-fields" || kind == "signed-fields" || kind == "clock-group" ||
           kind == "chain-group" || kind == "terminal-group" || kind == "lexical-pair" ||
           kind == "lexical-latin";
}

double
sample(std::size_t count, std::string_view kind, std::string_view mode, bool profile_only = false) {
    const bool complete = kind == "complete" || kind == "complete_mixed";
    const bool decimal = kind == "decimal";
    const bool calendar = kind == "calendar";
    const bool field_workload = is_field_workload(kind);
    const bool triples = kind == "untyped-triples";
    const bool currency = kind == "currency-depth";
    const bool chain = triples || currency || kind == "operand-depth" || kind == "shared-tails";
    const bool adjacent_fields = kind == "adjacent-fields";
    const bool replacement = kind == "replacement";
    const bool version = kind == "version";
    const bool tail = kind == "tail";
    const bool governed = kind == "governed";
    const std::string prefix = triples                        ? "АБ"
                               : chain                        ? "Сумма "
                               : version                      ? "Report текст v1."
                               : tail                         ? "Тест English "
                               : governed                     ? "после "
                               : decimal && mode == "segment" ? "Тест Test "
                               : kind == "mixed" || kind == "marked" || kind == "complete_mixed"
                                   ? "Уже́ English "
                                   : "";
    std::string input(prefix);
    std::string expected;
    constexpr std::string_view adjacent = "Сумма 1234,56 100,10 руб.; Вес 1234,56 100.5 кг;";
    constexpr std::string_view adjacent_reading =
        "Сумма одна тысяча двести тридцать четыре целых пятьдесят шесть сотых "
        "сто рублей десять копеек; Вес одна тысяча двести тридцать четыре "
        "целых пятьдесят шесть сотых 100.5 кг;";
    constexpr std::string_view signed_fields = "Сумма 1234,56+2,5; Сумма 1234,56−12:30;";
    constexpr std::string_view calendar_reading =
        "одна тысяча двести тридцать четыре целых пятьдесят шесть сотых "
        "двадцать второе мая две тысячи двадцать четвёртого года";
    auto cell = calendar ? "1234,56 22.05.2024" : adjacent_fields ? adjacent : signed_fields;
    auto reading = calendar ? calendar_reading : adjacent_fields ? adjacent_reading : cell;
    std::array<std::string_view, 2> refused =
        adjacent_fields ? std::array<std::string_view, 2>{"100.5 кг", ""}
                        : std::array<std::string_view, 2>{"1234,56+2,5", "1234,56−12:30"};
    auto refusals_per_cell = adjacent_fields ? 1u : 2u;
    if (kind == "clock-group") {
        cell = "В 12:30 100 000 человек; 4.";
        reading = "В двенадцать часов тридцать минут сто тысяч человек; четыре.";
        refusals_per_cell = 0;
    } else if (kind == "chain-group") {
        cell = "Сумма 1234,56+2,5+2,5 100 000 руб.; 4.";
        reading = "Сумма 1234,56+2,5+2,5 сто тысяч рублей; четыре.";
        refused = {"1234,56+2,5+2,5", ""};
        refusals_per_cell = 1;
    } else if (kind == "terminal-group") {
        cell = "Сумма 1234,56+2+100 000; 4.";
        reading = "Сумма 1234,56+2+100 000; четыре.";
        refused = {"1234,56+2+100 000", ""};
        refusals_per_cell = 1;
    } else if (kind == "lexical-pair") {
        cell = "Цена АБ+7,1 100.5 кг; 4.";
        reading = "Цена АБ+7,1 100.5 кг; четыре.";
        refused = {"+7,1", "100.5 кг"};
    } else if (kind == "lexical-latin") {
        cell = "Цена AB+7,1 100.5 кг; 4.";
        reading = "Цена AB+7,1 100.5 кг; четыре.";
        refused = {"+7,1", "100.5 кг"};
    }
    const std::array offsets = {cell.find(refused[0]), cell.find(refused[1])};
    if (chain) {
        // One growing expression, not a row of fixed-size sentences. In
        // shared-tails every wide decimal can reach the same last group.
        input += triples ? "-7,1 1" : currency ? "2 руб.×1 250" : "1234,56+2";
        for (std::size_t i = 0; i != count; ++i)
            input += triples                  ? " 200"
                     : currency               ? "+2*-3+100 000"
                     : kind == "shared-tails" ? "+1234,56+100 000"
                                              : "+100 000";
        expected = input + (mode == "en" ? "; four" : "; четыре");
        input += "; 4";
    } else if (version || governed || kind == "magnitude") {
        input.append(count, '7');
        if (governed)
            input += "%";
    } else if (tail) {
        input += "5 kg";
        input.append(count, 'x');
    } else if (calendar || field_workload) {
        for (std::size_t i = 0; i != count; ++i) {
            if (i) {
                input += ' ';
                expected += ' ';
            }
            input += cell;
            expected += reading;
        }
    } else if (decimal) {
        for (std::size_t i = 0; i != count; ++i)
            input += i == 0 ? "1234,12 345;" : " 1234,12 345;";
    } else if (replacement) {
        for (std::size_t i = 0; i != count; ++i)
            input += i == 0 ? "24×7." : " 24×7.";
    } else {
        for (std::size_t i = 0; i != count; ++i)
            input += complete ? "1e+2x" : (kind == "interleaved" ? "1e+x1e+2x" : "1e+x");
    }
    if (kind == "marked")
        input += " кѓ";
    else if (kind == "numbers") {
        for (std::size_t i = 0; i != count; ++i)
            input += " 1";
    } else if (kind == "slash" || kind == "percent" || kind == "digits") {
        input += kind == "percent" ? " %" : " /";
        input.append(count, kind == "digits" ? '1' : 'x');
    } else if (kind == "word" || kind == "interleaved")
        input += " " + std::string(count, 'x');
    tts_front::TextFrontendOptions options;
    options.language = mode == "ru"   ? tts_front::Language::Russian
                       : mode == "en" ? tts_front::Language::English
                                      : tts_front::Language::Auto;
    if (mode == "segment")
        options.mixed_language_policy = tts_front::MixedLanguagePolicy::SegmentCandidates;
    const tts_front::TextFrontend frontend;
    const auto run = [&] {
        if (mode == "sink")
            return replace_warnings(count);
        if (mode == "scanner") {
            using namespace tts_front::detail;
            const Utf8Document document(input);
            NumericScanCursor cursor(document);
            std::size_t invalid = 0;
            for (std::size_t i = 0; i < document.points.size(); ++i) {
                if (!is_numeric_surface_start(document, i))
                    continue;
                const auto candidate =
                    scan_candidate_surface(document, i, CandidateSurfaceKind::Contextual, &cursor);
                if (candidate.numeric.exponent == ExponentState::InvalidContinuation) {
                    if (candidate.end != document.points.size())
                        return false;
                    ++invalid;
                }
            }
            return invalid == count;
        }
        const auto result = frontend.process(input, options);
        if (chain) {
            const bool mixed = currency && mode == "segment";
            if (result.original_text != input || result.normalized_text != expected ||
                result.pronunciation_text != expected ||
                result.warnings.size() != (mixed ? 2u : 1u))
                return false;
            if (mixed &&
                (result.warnings.front().code != tts_front::WarningCode::AmbiguousNormalization ||
                 result.warnings.front().offset != 0 ||
                 result.warnings.front().length != input.size()))
                return false;
            const auto& warning = result.warnings.back();
            return warning.code == tts_front::WarningCode::UnresolvedNumber &&
                   warning.offset == prefix.size() &&
                   warning.length == input.find(';') - prefix.size() &&
                   warning.message == (mixed ? "Unsupported mixed-language numeric candidate"
                                       : mode == "en" || triples || currency
                                           ? "Unsupported numeric-like candidate preserved verbatim"
                                           : "Unable to parse Russian decimal");
        }
        if (field_workload) {
            if (profile_only)
                return result.original_text == input;
            if (result.original_text != input || result.normalized_text != expected ||
                result.pronunciation_text != expected ||
                result.warnings.size() != count * refusals_per_cell)
                return false;
            for (std::size_t i = 0; i < count; ++i)
                for (std::size_t j = 0; j < refusals_per_cell; ++j) {
                    // The early technical pass records all Latin left fields
                    // before the structural pass records the measurements.
                    const auto index =
                        kind == "lexical-latin" ? j * count + i : i * refusals_per_cell + j;
                    const auto& warning = result.warnings[index];
                    if (warning.code != tts_front::WarningCode::UnresolvedNumber ||
                        warning.offset != i * (cell.size() + 1) + offsets[j] ||
                        warning.length != refused[j].size())
                        return false;
                }
            return true;
        }
        if (calendar)
            return result.original_text == input && result.normalized_text == expected &&
                   result.pronunciation_text == expected && result.warnings.empty();
        const bool mixed = !prefix.empty() && (mode == "auto" || mode == "segment");
        const auto numeric_count = complete || decimal || replacement ? count : (version ? 0u : 1u);
        if (result.original_text != input || result.normalized_text != input ||
            result.pronunciation_text != input ||
            result.warnings.size() != numeric_count + (mixed ? 1u : 0u))
            return false;
        if (mixed &&
            (result.warnings.front().code != tts_front::WarningCode::AmbiguousNormalization ||
             result.warnings.front().offset != 0 || result.warnings.front().length != input.size()))
            return false;
        for (std::size_t i = 0; i != numeric_count; ++i) {
            const auto& warning = result.warnings[i + (mixed ? 1 : 0)];
            if (replacement) {
                if (warning.code != tts_front::WarningCode::UnresolvedNumber ||
                    warning.offset != 7 * i || warning.length != 5 ||
                    warning.message != "Unable to inflect a protected noun continuation")
                    return false;
                continue;
            }
            const auto delta = complete ? (i / 2) * 10 + (i % 2 ? 7 : 0) : i * 13;
            const auto length = complete  ? (i % 2 ? 2u : 6u)
                                : decimal ? 11u
                                          : input.size() - prefix.size();
            const auto message = decimal    ? "Unable to parse Russian decimal"
                                 : governed ? "Unable to inflect a compound numeric surface"
                                 : (kind == "marked" || tail) && mode == "segment"
                                     ? "Unsupported mixed-language numeric candidate"
                                     : "Unsupported numeric-like candidate preserved verbatim";
            if (warning.code != tts_front::WarningCode::UnresolvedNumber ||
                warning.offset != prefix.size() + delta || warning.length != length ||
                warning.message != message)
                return false;
        }
        return true;
    };
    std::array<double, 3> samples{};
    for (auto& time : samples) {
        const auto start = std::chrono::steady_clock::now();
        std::size_t repetitions = 0;
        double elapsed = 0;
        do {
            if (!run())
                return -1;
            ++repetitions;
            elapsed =
                std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        } while (elapsed < 0.035);
        time = elapsed / repetitions;
    }
    std::sort(samples.begin(), samples.end());
    return samples[1];
}

} // namespace

int main(int argc, char** argv) {
    // Measure the exact same inputs before the fixes, without counting that run as a gate.
    const bool profile_only =
        argc == 4 && std::string_view(argv[3]) == "--profile-only" && is_field_workload(argv[1]);
    if (argc != 1 && argc != 3 && !profile_only)
        return 2;
    using Sizes = std::array<std::size_t, 5>;
    constexpr Sizes standard = {1000, 2000, 4000, 8000, 16000};
    constexpr Sizes complete = {1250, 2500, 5000, 10000, 20000};
    constexpr Sizes magnitudes = {6250, 12500, 25000, 50000, 100000};
    constexpr Sizes decimals = {500, 1000, 2000, 4000, 8000};
    constexpr Sizes depths = {512, 1024, 2048, 4096, 8192};
    using Modes = std::array<std::string_view, 5>;
    constexpr Modes pipeline = {"ru", "en", "auto", "segment", ""};
    constexpr Modes both = {"ru", "en", "auto", "segment", "scanner"};
    struct Workload {
        std::string_view kind;
        Sizes counts;
        Modes modes;
    };
    constexpr Workload loads[] = {
        {"plain", standard, pipeline},
        {"mixed", standard, pipeline},
        {"marked", standard, pipeline},
        {"numbers", standard, both},
        {"slash", standard, both},
        {"percent", standard, both},
        {"digits", standard, both},
        {"word", standard, pipeline},
        {"interleaved", standard, {"scanner"}},
        {"complete", complete, {"ru", "en", "auto"}},
        {"complete_mixed", complete, {"segment"}},
        {"decimal", decimals, {"ru", "segment"}},
        {"calendar", decimals, {"ru"}},
        {"adjacent-fields", decimals, {"ru"}},
        {"signed-fields", decimals, {"ru"}},
        {"clock-group", decimals, {"ru"}},
        {"chain-group", decimals, {"ru"}},
        {"terminal-group", decimals, {"ru"}},
        {"operand-depth", depths, pipeline},
        {"currency-depth", depths, {"ru", "segment"}},
        {"shared-tails", depths, {"ru"}},
        {"untyped-triples", depths, {"ru"}},
        {"lexical-pair", decimals, {"ru"}},
        {"lexical-latin", decimals, {"ru"}},
        {"replacement", {5000, 10000, 20000, 40000, 80000}, {"ru"}},
        {"replacement", {800, 1600, 3200, 6400, 12800}, {"sink"}},
        {"magnitude", magnitudes, {"en"}},
        {"governed", magnitudes, {"ru"}},
        {"version", magnitudes, {"segment"}},
        {"tail", magnitudes, {"segment"}},
    };
    bool passed = true;
    bool selected = false;
    for (const auto& load : loads) {
        const auto kind = load.kind;
        const auto& counts = load.counts;
        for (const auto mode : load.modes) {
            if (mode.empty())
                continue;
            if (argc >= 3 && (kind != argv[1] || mode != argv[2]))
                continue;
            selected = true;
            std::array<double, standard.size()> times{};
            for (std::size_t i = counts.size(); i-- > 0;) {
                times[i] = sample(counts[i], kind, mode, profile_only);
                if (times[i] <= 0) {
                    std::cerr << "unexpected full-pipeline result " << kind << ' ' << mode << '\n';
                    return 1;
                }
            }
            double slope = 0;
            for (std::size_t i = 0; i != counts.size(); ++i) {
                std::cout << kind << ' ' << mode << " count=" << counts[i]
                          << " seconds=" << times[i] << '\n';
                slope += (static_cast<double>(i) - 2.0) * std::log(times[i]) / 10.0;
            }
            const auto doubling = std::exp(slope);
            std::cout << kind << ' ' << mode << " fitted doubling=" << doubling << "x\n";
            if (profile_only)
                std::cout << "profile only; numeric result not validated\n";
            if (kind == "plain" && mode == "ru") {
                const auto elapsed = sample(25000, kind, mode);
                if (elapsed <= 0)
                    return 1;
                std::cout << "plain ru 100000 bytes seconds=" << elapsed << '\n';
            }
            if (!profile_only && doubling > 3.25)
                passed = false;
        }
    }
    if (!selected)
        return 2;
    return passed ? 0 : 1;
}
