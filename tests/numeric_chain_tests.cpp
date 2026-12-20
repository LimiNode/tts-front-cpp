#include <iostream>
#include <string>
#include <tts_front.hpp>

int main(int argc, char** argv) {
    if (argc != 3)
        return 2;
    const std::string kind(argv[1]), mode(argv[2]);
    if ((kind != "plain" && kind != "mixed" && kind != "marked" && kind != "numbers" &&
         kind != "slash" && kind != "percent" && kind != "digits" && kind != "word" &&
         kind != "digit_prefix" && kind != "sentence") ||
        (mode != "ru" && mode != "en" && mode != "auto" && mode != "segment"))
        return 2;
    const std::string prefix = kind == "mixed" || kind == "marked" ? "Уже́ English " : "";
    std::string input(prefix);
    const auto count = kind == "plain" || !prefix.empty() ? 25000u : 16000u;
    for (std::size_t i = 0; i != count; ++i)
        input += "1e+x";
    if (kind == "marked")
        input += " кѓ";
    else if (kind == "numbers") {
        for (std::size_t i = 0; i != count; ++i)
            input += " 1";
    } else if (kind == "digit_prefix") {
        input += " /12";
        input.append(count, 'x');
    } else if (kind == "slash" || kind == "percent" || kind == "digits" || kind == "sentence") {
        input += kind == "percent" ? " %" : " /";
        input.append(count, kind == "digits" ? '1' : 'x');
    } else if (kind == "word")
        input += " " + std::string(count, 'x');
    const auto warning_length = input.size() - prefix.size();
    auto expected = input;
    if (kind == "sentence") {
        input += ". Next 4";
        expected += mode == "ru" ? ". Next четыре" : ". Next four";
    }

    for (const auto cleanup : {false, true}) {
        tts_front::TextFrontendOptions options;
        options.language = mode == "ru"   ? tts_front::Language::Russian
                           : mode == "en" ? tts_front::Language::English
                                          : tts_front::Language::Auto;
        if (mode == "segment")
            options.mixed_language_policy = tts_front::MixedLanguagePolicy::SegmentCandidates;
        options.cleanup_spacing = cleanup;
        const auto result = tts_front::TextFrontend{}.process(input, options);
        if (result.original_text != input || result.normalized_text != expected ||
            result.pronunciation_text != expected || !result.dictionary_replacements.empty() ||
            !result.automatic_rewrites.empty() ||
            result.normalized_text.find_first_of("\x01\x02") != std::string::npos ||
            result.pronunciation_text.find_first_of("\x01\x02") != std::string::npos)
            return 1;
        const bool ambiguous = !prefix.empty() && (mode == "auto" || mode == "segment");
        if (result.warnings.size() != (ambiguous ? 2u : 1u))
            return 1;
        if (ambiguous) {
            const auto& warning = result.warnings.front();
            if (warning.code != tts_front::WarningCode::AmbiguousNormalization ||
                warning.offset != 0 || warning.length != input.size() ||
                warning.message !=
                    (mode == "segment"
                         ? "Mixed Cyrillic/Latin input uses segmented candidate normalization"
                         : "Mixed Cyrillic/Latin input uses dominant-language normalization"))
                return 1;
        }
        const auto& warning = result.warnings.back();
        if (warning.code != tts_front::WarningCode::UnresolvedNumber ||
            warning.offset != prefix.size() || warning.length != warning_length ||
            warning.message != (kind == "marked" && mode == "segment"
                                    ? "Unsupported mixed-language numeric candidate"
                                    : "Unsupported numeric-like candidate preserved verbatim"))
            return 1;
    }
    std::cout << "full pipeline: " << kind << ' ' << mode << ", " << input.size() << " bytes\n";
    return 0;
}
