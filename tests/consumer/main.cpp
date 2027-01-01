#include <algorithm>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <tts_front.hpp>
#include <vector>

namespace {

using namespace tts_front;

struct Rewrite {
    std::size_t offset;
    std::string_view input;
    std::string_view output;
};

// Replay deterministic edits in their shared source coordinates. Custom stress
// rendering can use the same intervals without treating word metadata as edits.
std::optional<std::string> replay_rewrites(const TextFrontendResult& result) {
    std::vector<Rewrite> rewrites;
    for (const auto& entry : result.dictionary_replacements)
        rewrites.push_back({entry.offset, entry.input, entry.output});
    for (const auto& entry : result.automatic_rewrites)
        rewrites.push_back({entry.offset, entry.input, entry.output});
    std::sort(rewrites.begin(), rewrites.end(), [](const Rewrite& left, const Rewrite& right) {
        return left.offset < right.offset;
    });

    const std::string_view source = result.normalized_text;
    std::string rendered;
    std::size_t cursor = 0;
    for (const auto& edit : rewrites) {
        if (edit.offset < cursor || edit.offset > source.size() || edit.input.empty() ||
            source.substr(edit.offset, edit.input.size()) != edit.input)
            return std::nullopt;
        rendered.append(source.substr(cursor, edit.offset - cursor));
        rendered.append(edit.output);
        cursor = edit.offset + edit.input.size();
    }
    rendered.append(source.substr(cursor));
    return rendered;
}

bool matches(const TextFrontendResult& result, std::string_view expected) {
    const auto replayed = replay_rewrites(result);
    if (replayed && *replayed == expected && result.pronunciation_text == expected &&
        result.warnings.empty())
        return true;
    std::cerr << "Unexpected installed-package result for " << result.original_text << ": "
              << result.pronunciation_text << '\n';
    return false;
}

bool technical_span(const TextFrontend& frontend,
                    const TextFrontendOptions& options,
                    std::string_view source,
                    std::string_view expected,
                    std::string_view covered_word) {
    const auto result = frontend.process(source, options);
    if (!matches(result, expected) || result.normalized_text != source ||
        result.automatic_rewrites.size() != 1 || result.words.size() != 2)
        return false;
    const auto& edit = result.automatic_rewrites.front();
    const auto& word = result.words.back();
    return edit.offset == 0 && edit.input == source && edit.output == expected &&
           word.surface == covered_word && word.pronunciation.empty() &&
           word.from_automatic_rewrite;
}

bool has_dictionary_stress(const TextFrontendResult& result,
                           std::string_view token,
                           std::size_t offset,
                           std::size_t vowel) {
    return std::any_of(result.words.begin(), result.words.end(), [&](const auto& word) {
        return word.surface == token && word.source_offset == offset && word.from_dictionary &&
               word.stressed_vowel == vowel;
    });
}

bool pronunciation_contract(const TextFrontend& frontend, bool diagnostics) {
    TextFrontendOptions options;
    options.language = Language::Russian;
    options.stress_mode = StressMode::DictionaryOnly;
    options.diagnostics = diagnostics;
    if (!technical_span(frontend, options, "RTX 4090", "эр ти икс сорок девяносто", "4090") ||
        !technical_span(frontend, options, "HTTP/2", "аш ти ти пи два", "2"))
        return false;

    PronunciationDictionary dictionary;
    if (!dictionary.add_token("замок", "замок", 0) || !dictionary.add_token("село", "город", 0) ||
        !dictionary.add_phrase("этот дом", "здание", 0))
        return false;
    options.dictionary = &dictionary;
    const auto sandwich = frontend.process("Да́.  замок RTX 4090, замок. Уже́?", options);
    constexpr std::string_view left = "Да́. замок ";
    constexpr std::string_view right_word = "Да́. замок RTX 4090, ";
    if (sandwich.original_text != "Да́.  замок RTX 4090, замок. Уже́?" ||
        sandwich.normalized_text != "Да́. замок RTX 4090, замок. Уже́?" ||
        !matches(sandwich, "Да́. замок эр ти икс сорок девяносто, замок. Уже́?") ||
        !sandwich.dictionary_replacements.empty() || sandwich.automatic_rewrites.size() != 1 ||
        sandwich.automatic_rewrites.front().offset != left.size() ||
        !has_dictionary_stress(sandwich, "замок", std::string_view("Да́. ").size(), 0) ||
        !has_dictionary_stress(sandwich, "замок", right_word.size(), 0))
        return false;
    const bool explanatory =
        std::any_of(sandwich.stress_decisions.begin(),
                    sandwich.stress_decisions.end(),
                    [](const auto& d) { return !d.from_dictionary && !d.stressed_vowel; });
    if (explanatory != diagnostics)
        return false;

    const auto combined = frontend.process("HTTP/2: село́, этот дом. Да́.", options);
    if (!matches(combined, "аш ти ти пи два: город, здание. Да́.") ||
        combined.dictionary_replacements.size() != 2 || combined.automatic_rewrites.size() != 1)
        return false;
    const auto& token = combined.dictionary_replacements[0];
    const auto& phrase = combined.dictionary_replacements[1];
    return token.offset == 8 && token.input == "село́" && token.output == "город" &&
           has_dictionary_stress(combined, "село́", 8, 0) &&
           phrase.offset == std::string_view("HTTP/2: село́, ").size() &&
           phrase.input == "этот дом" && phrase.output == "здание" &&
           std::any_of(combined.stress_decisions.begin(),
                       combined.stress_decisions.end(),
                       [](const auto& d) {
                           return d.word == "этот дом" && d.from_dictionary &&
                                  d.stressed_vowel == 0;
                       });
}

} // namespace

int main() {
    const TextFrontend frontend;
    TextFrontendOptions options;
    options.language = Language::English;
    const auto result = frontend.process("There are 2 voices.", options);
    if (result.normalized_text != "There are two voices.")
        return 1;
    for (bool diagnostics : {false, true}) {
        if (!pronunciation_contract(frontend, diagnostics)) {
            std::cerr << "Pronunciation contract failed with diagnostics=" << diagnostics << '\n';
            return 1;
        }
    }
    std::cout << result.normalized_text << "\n";
    return 0;
}
