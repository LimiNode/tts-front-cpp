#include "technical_pattern_reference.hpp"
#include "tts_front/technical.hpp"

#include <algorithm>
#include <iostream>
#include <random>
#include <string>
#include <tts_front.hpp>
#include <vector>

namespace {

using namespace tts_front;
using namespace tts_front::detail;

bool differential(const std::string& input) {
    for (const auto& rule : technical_reference::rules()) {
        std::vector<SourceRange> expected;
        for (std::sregex_iterator it(input.begin(), input.end(), rule.regex), end; it != end; ++it)
            expected.push_back(
                {static_cast<std::size_t>(it->position()), static_cast<std::size_t>(it->length())});
        const auto actual = technical::scan_pattern_ranges(input, rule.kind);
        if (actual.size() != expected.size() ||
            !std::equal(
                actual.begin(), actual.end(), expected.begin(), [](const auto& a, const auto& b) {
                    return a.offset == b.offset && a.length == b.length;
                })) {
            std::cerr << "Differential mismatch, rule=" << static_cast<int>(rule.kind)
                      << " input=" << input << '\n';
            for (const auto& range : expected)
                std::cerr << " expected " << range.offset << ':' << range.length;
            for (const auto& range : actual)
                std::cerr << " actual " << range.offset << ':' << range.length;
            std::cerr << '\n';
            return false;
        }
    }
    return true;
}

bool bounded_parity() {
    std::size_t inputs = 0;
    const auto check = [&](const std::string& input) {
        ++inputs;
        return differential(input);
    };
    constexpr std::string_view alphabet = "a1+-$#._";
    std::size_t count = 1;
    for (std::size_t length = 0; length <= 5; ++length) {
        for (std::size_t encoded = 0; encoded < count; ++encoded) {
            auto digits = encoded;
            std::string input(length, ' ');
            for (auto& byte : input) {
                byte = alphabet[digits % alphabet.size()];
                digits /= alphabet.size();
            }
            if (!check(input))
                return false;
        }
        count *= alphabet.size();
    }
    for (const auto* prefix : {"", "a", "_", "ж", "́", " ", "\n", "+"})
        for (const auto* core :
             {"http://x",      "https://x/a?b", "HTTP/2.0", "C++",       "C#1.2",
              "v1.2.3",        "V1.23x",        "RTX 4090", "CUDA\t1.2", "API\n2",
              "1.23.456.7890", "x$+ 1a",        "x$-\t1",   "a-- b",     "a++ b",
              "a$b$2",         "#1a+b",         "a++",      "a-",        "#11#2"})
            for (const auto* tail : {"",
                                     "a",
                                     "_",
                                     "ж",
                                     "́",
                                     "...",
                                     "/4",
                                     "; C++",
                                     "! HTTP/2",
                                     "- 2",
                                     "$+ 2",
                                     "%",
                                     "\r\n"})
                if (!check(std::string(prefix) + core + tail))
                    return false;

    // Exercise byte-oriented whitespace and word boundaries, including NUL and
    // non-ASCII bytes. Public UTF-8 validation is tested separately.
    for (unsigned int byte = 0; byte != 256; ++byte) {
        const std::string neighbor(1, static_cast<char>(byte));
        for (const auto* core : {"https://x", "v1.2", "HTTP/2", "RTX 1", "a-b", "a@b.co"})
            if (!check(neighbor + core) || !check(core + neighbor) ||
                !check(std::string(core) + neighbor + "C++"))
                return false;
        if (!check("RTX" + neighbor + "1") || !check("a$+" + neighbor + "1") ||
            !check("https://x" + neighbor + "/y"))
            return false;
    }

    std::mt19937 random(0x103);
    const std::vector<std::string> pieces{"a", "1",     "+",  "-",   "$",   "#", ".",
                                          "_", " ",     "\t", "\n",  "@",   "/", "v",
                                          "V", "HTTP/", "C#", "RTX", "API", "ж", "́"};
    for (int row = 0; row != 10000; ++row) {
        std::string input;
        const auto size = random() % 30;
        for (std::size_t point = 0; point != size; ++point)
            input += pieces[random() % pieces.size()];
        if (!check(input))
            return false;
    }
    std::cout << inputs << " inputs, " << inputs * technical_reference::rules().size()
              << " exact range comparisons\n";
    return true;
}

bool long_scanners() {
    using technical::Pattern;
    const std::string letters(100000, 'a');
    const std::string digits(100000, '1');
    for (const auto kind : {Pattern::Identifier, Pattern::NumericPercent})
        if (!technical::scan_pattern_ranges(letters, kind).empty())
            return false;
    const std::vector<std::pair<Pattern, std::string>> cases{
        {Pattern::Url, "https://example.com/" + letters},
        {Pattern::Version, "v1." + digits},
        {Pattern::Http, "HTTP/" + digits},
        {Pattern::Gpu, "RTX" + std::string(100000, ' ') + "1"},
        {Pattern::Identifier, "a-" + letters},
        {Pattern::Identifier, "#" + digits},
        {Pattern::NumericPercent, "a$+ " + digits}};
    for (const auto& row : cases) {
        const auto actual = technical::scan_pattern_ranges(row.second, row.first);
        if (actual.size() != 1 || actual.front().offset != 0 ||
            actual.front().length != row.second.size())
            return false;
    }
    return true;
}

bool frontend_long(const std::string& kind, const std::string& mode) {
    const std::size_t size = 100000;
    const auto input = kind == "url"          ? "https://example.com/" + std::string(size, 'a')
                       : kind == "version"    ? "v1." + std::string(size, '1')
                       : kind == "identifier" ? "a-" + std::string(size, 'a')
                       : kind == "invalid_identifier" ? std::string(size, 'a') + "+"
                       : kind == "mixed_url"
                           ? "Проверь result: https://example.com/" + std::string(size, 'a')
                       : kind == "mixed_identifier" ? "Тест test: a-" + std::string(size, 'a')
                                                    : std::string(size, 'a');
    TextFrontendOptions options;
    if (mode == "ru")
        options.language = Language::Russian;
    else if (mode == "en")
        options.language = Language::English;
    else if (mode == "auto")
        options.language = Language::Auto;
    else if (mode == "segment") {
        options.language = Language::Auto;
        options.mixed_language_policy = MixedLanguagePolicy::SegmentCandidates;
    } else {
        return false;
    }
    const auto result = TextFrontend{}.process(input, options);
    if (result.original_text != input || result.normalized_text != input ||
        result.pronunciation_text != input || !result.dictionary_replacements.empty() ||
        !result.automatic_rewrites.empty() || !result.stress_decisions.empty())
        return false;
    const bool mixed = kind == "mixed_url" || kind == "mixed_identifier";
    const bool segmented = mode == "segment";
    if (!mixed || (mode != "auto" && !segmented))
        return result.warnings.empty();
    if (result.warnings.size() != 1 ||
        result.warnings.front().code != WarningCode::AmbiguousNormalization ||
        result.warnings.front().offset != 0 || result.warnings.front().length != input.size())
        return false;
    const auto expected_message =
        segmented ? "Mixed Cyrillic/Latin input uses segmented candidate normalization"
                  : "Mixed Cyrillic/Latin input uses dominant-language normalization";
    return result.warnings.front().message == expected_message;
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 1)
        return bounded_parity() && long_scanners() ? 0 : 1;
    if (argc != 3)
        return 2;
    const auto known_kind = [](const std::string& value) {
        return value == "letters" || value == "url" || value == "version" ||
               value == "identifier" || value == "invalid_identifier" || value == "mixed_url" ||
               value == "mixed_identifier";
    };
    const auto known_mode = [](const std::string& value) {
        return value == "ru" || value == "en" || value == "auto" || value == "segment";
    };
    if (!known_kind(argv[1]) || !known_mode(argv[2]))
        return 2;
    return frontend_long(argv[1], argv[2]) ? 0 : 1;
}
