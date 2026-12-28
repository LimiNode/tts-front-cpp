#include <iostream>
#include <string>
#include <tts_front.hpp>

int main(int argc, char** argv) {
    if (argc != 3)
        return 2;
    const std::string kind(argv[1]), mode(argv[2]);
    if ((kind != "plain" && kind != "mixed" && kind != "marked" && kind != "numbers" &&
         kind != "slash" && kind != "percent" && kind != "digits" && kind != "word" &&
         kind != "digit_prefix" && kind != "sentence" && kind != "complete" &&
         kind != "complete_mixed" && kind != "complete_mark") ||
        (mode != "ru" && mode != "en" && mode != "auto" && mode != "segment"))
        return 2;
    const std::string prefix =
        kind == "mixed" || kind == "marked" || kind == "complete_mixed" ? "Уже́ English " : "";
    std::string input(prefix);
    const bool complete = kind == "complete" || kind == "complete_mixed";
    const bool exponent = complete || kind == "complete_mark";
    const auto count = exponent ? 20000u : (kind == "plain" || !prefix.empty() ? 25000u : 16000u);
    for (std::size_t i = 0; i != count; ++i)
        input += exponent ? "1e+2x" : "1e+x";
    if (kind == "complete_mark")
        input += "́";
    else if (kind == "marked")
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
        if (result.warnings.size() != (complete ? count : 1u) + (ambiguous ? 1u : 0u))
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
        if (complete) {
            // Each pair of complete exponents owns two distinct diagnostics.
            // A final combining mark instead makes the entire chain atomic.
            for (std::size_t i = 0; i != count; ++i) {
                const auto& part = result.warnings[i + (ambiguous ? 1 : 0)];
                const auto offset = prefix.size() + (i / 2) * 10 + (i % 2 ? 7 : 0);
                if (part.code != tts_front::WarningCode::UnresolvedNumber ||
                    part.offset != offset || part.length != (i % 2 ? 2u : 6u) ||
                    part.message != "Unsupported numeric-like candidate preserved verbatim")
                    return 1;
            }
            continue;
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
