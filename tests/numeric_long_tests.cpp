#include <iostream>
#include <string>
#include <tts_front.hpp>

namespace {

bool check(const std::string& kind, const std::string& mode, bool cleanup) {
    tts_front::TextFrontendOptions options;
    options.language = mode == "ru"   ? tts_front::Language::Russian
                       : mode == "en" ? tts_front::Language::English
                                      : tts_front::Language::Auto;
    if (mode == "segment")
        options.mixed_language_policy = tts_front::MixedLanguagePolicy::SegmentCandidates;
    options.cleanup_spacing = cleanup;
    if (kind == "spacing") {
        const std::string gap(100000, ' ');
        const auto check_spacing = [&](const std::string& input, const std::string& expected) {
            const auto result = tts_front::TextFrontend{}.process(input, options);
            return result.original_text == input && result.normalized_text == expected &&
                   result.pronunciation_text == expected && result.warnings.empty() &&
                   result.dictionary_replacements.empty() && result.automatic_rewrites.empty();
        };
        if (mode == "ru")
            return check_spacing("2024" + gap + "%", "две тысячи двадцать четыре процента") &&
                   check_spacing("В" + gap + "2024 году",
                                 "В" + (cleanup ? std::string(" ") : gap) +
                                     "две тысячи двадцать четвёртом году");
        return check_spacing("in" + gap + "2024", "in two thousand twenty four") &&
               check_spacing("January" + gap + "2, 2024",
                             "January second, two thousand twenty four");
    }
    const bool version = kind == "version";
    const bool tail = kind == "tail";
    const bool decimal = kind == "decimal";
    const bool governed = kind == "governed";
    const bool mixed = (tail || version || decimal) && (mode == "auto" || mode == "segment");
    const std::string prefix = version    ? "Report текст v1."
                               : tail     ? "Тест English "
                               : decimal  ? "Тест Test "
                               : governed ? "после "
                                          : "";
    std::string input = prefix;
    std::string expected = prefix;
    const auto count = decimal ? 8000u : (version ? 0u : 1u);
    if (decimal) {
        for (std::size_t i = 0; i < count; ++i) {
            if (i) {
                input += ' ';
                expected += ' ';
            }
            input += "1234,12 345;";
            // Baseline English rejects the decimal, but reads the next field.
            expected += mode == "en" ? "1234,12 three hundred forty five;" : "1234,12 345;";
        }
    } else {
        if (tail)
            input += "5 kg";
        input.append(100000, tail ? 'x' : '7');
        if (governed)
            input += '%';
        expected = input;
    }

    const auto result = tts_front::TextFrontend{}.process(input, options);
    if (result.original_text != input || result.normalized_text != expected ||
        result.pronunciation_text != expected || !result.dictionary_replacements.empty() ||
        !result.automatic_rewrites.empty() || result.warnings.size() != count + (mixed ? 1u : 0u))
        return false;
    if (mixed) {
        const auto& warning = result.warnings.front();
        if (warning.code != tts_front::WarningCode::AmbiguousNormalization || warning.offset != 0 ||
            warning.length != input.size() ||
            warning.message !=
                (mode == "segment"
                     ? "Mixed Cyrillic/Latin input uses segmented candidate normalization"
                     : "Mixed Cyrillic/Latin input uses dominant-language normalization"))
            return false;
    }
    const auto message = decimal && mode != "en"    ? "Unable to parse Russian decimal"
                         : governed && mode != "en" ? "Unable to inflect a compound numeric surface"
                         : tail && mode == "segment"
                             ? "Unsupported mixed-language numeric candidate"
                             : "Unsupported numeric-like candidate preserved verbatim";
    const auto length = decimal ? (mode == "en" ? 7u : 11u) : input.size() - prefix.size();
    for (std::size_t i = 0; i < count; ++i) {
        const auto& warning = result.warnings[i + (mixed ? 1 : 0)];
        if (warning.code != tts_front::WarningCode::UnresolvedNumber ||
            warning.offset != prefix.size() + 13 * i || warning.length != length ||
            warning.message != message)
            return false;
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3)
        return 2;
    const std::string kind(argv[1]), mode(argv[2]);
    if ((kind != "magnitude" && kind != "governed" && kind != "version" && kind != "tail" &&
         kind != "decimal" && kind != "spacing") ||
        (mode != "ru" && mode != "en" && mode != "auto" && mode != "segment"))
        return 2;
    for (bool cleanup : {false, true}) {
        if (!check(kind, mode, cleanup)) {
            std::cerr << "long numeric input mismatch: " << kind << ' ' << mode
                      << " cleanup=" << cleanup << '\n';
            return 1;
        }
    }
    return 0;
}
