#include "tts_front.hpp"
#include "tts_front/core/numeric_scanner.hpp"
#include "tts_front/core/utf8_document.hpp"

#include <cstdlib>
#include <iostream>
#include <set>
#include <string>
#include <tuple>
#include <vector>

using namespace tts_front;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::cerr << "CHECK failed: " << #condition << " at line " << __LINE__ << '\n';        \
            return false;                                                                          \
        }                                                                                          \
    } while (false)

namespace {

bool check_result(const TextFrontendResult& result,
                  const std::string& input,
                  const std::string& expected,
                  const std::size_t offset,
                  const std::size_t length,
                  const bool ambiguous) {
    if (result.normalized_text != expected)
        std::cerr << input << " -> " << result.normalized_text << " expected " << expected << '\n';
    CHECK(result.original_text == input);
    CHECK(result.normalized_text == expected);
    CHECK(result.pronunciation_text == expected);
    CHECK(result.warnings.size() == (ambiguous ? 2u : 1u));
    if (ambiguous) {
        CHECK(result.warnings[0].code == WarningCode::AmbiguousNormalization);
        CHECK(result.warnings[0].offset == 0);
        CHECK(result.warnings[0].length == input.size());
    }
    const auto& warning = result.warnings.back();
    CHECK(warning.code == WarningCode::UnresolvedNumber);
    CHECK(warning.offset == offset);
    if (warning.length != length)
        std::cerr << input << " span " << warning.offset << ':' << warning.length << " expected "
                  << offset << ':' << length << '\n';
    CHECK(warning.length == length);
    const detail::Utf8Document document(input);
    CHECK(document.valid);
    for (const auto* value : {&result.normalized_text, &result.pronunciation_text}) {
        CHECK(value->find('\x01') == std::string::npos);
        CHECK(value->find('\x02') == std::string::npos);
    }
    std::set<std::tuple<WarningCode, std::size_t, std::size_t>> keys;
    for (const auto& diagnostic : result.warnings) {
        CHECK(keys.emplace(diagnostic.code, diagnostic.offset, diagnostic.length).second);
        CHECK(diagnostic.offset <= input.size());
        CHECK(diagnostic.length <= input.size() - diagnostic.offset);
        for (const auto boundary : {diagnostic.offset, diagnostic.offset + diagnostic.length}) {
            const auto point = detail::codepoint_index_at_or_after(document, boundary);
            CHECK(boundary == input.size() ||
                  (point < document.points.size() && document.points[point].offset == boundary));
        }
    }
    return true;
}

bool signed_matrix() {
    TextFrontend frontend;
    struct Tail {
        const char* input;
        const char* candidate;
        const char* english;
        const char* russian;
    };
    const Tail tails[] = {
        {"", "", "", ""},
        {"́", "́", "́", "́"},
        {"́ слово", "́", "́ слово", "́ слово"},
        {"x", "x", "x", "x"},
        {"я", "я", "я", "я"},
        {",", "", ",", ","},
        {".", "", ".", "."},
        {"/4", "/4", "/4", "/4"},
        {" /4", " /4", " /4", " /4"},
        {"#4", "#4", "#4", "#4"},
        {" #4", " #4", " #4", " #4"},
        {" # 4", " # 4", " # 4", " # 4"},
        {"%", "%", "%", "%"},
        {"-", "-", "-", "-"},
        {" #", " #", " #", " #"},
        {" 4", "", " four", " четыре"},
        {"; 1 книга", "", "; one книга", "; одна книга"},
        {" — «план». 1 книга", "", " — «план». one книга", " — «план». одна книга"},
        {"\n1 книга", "", " one книга", " одна книга"}};
    for (const auto* mode : {"ru", "en", "auto", "segment"}) {
        const auto label = std::string(mode);
        TextFrontendOptions options;
        options.language = label == "ru"   ? Language::Russian
                           : label == "en" ? Language::English
                                           : Language::Auto;
        options.mixed_language_policy = label == "segment" ? MixedLanguagePolicy::SegmentCandidates
                                                           : MixedLanguagePolicy::DominantLanguage;
        for (const auto* sign : {"+", "-", "−"}) {
            for (const auto* core : {"2 задачи", "2 002 задачи", "$2 задачи"}) {
                const auto candidate = std::string(sign) + core;
                for (const auto& tail : tails) {
                    const auto input = "OpenAI:" + candidate + tail.input;
                    const auto expected =
                        "OpenAI:" + candidate + (label == "en" ? tail.english : tail.russian);
                    CHECK(check_result(frontend.process(input, options),
                                       input,
                                       expected,
                                       7,
                                       candidate.size() + std::string(tail.candidate).size(),
                                       label == "auto" || label == "segment"));
                }
            }
            // Currency sign after the symbol, scientific and decimal/time cores
            // remain single signed candidates as well.
            for (const auto& candidate : {std::string("$") + sign + "2 задачи /4",
                                          std::string(sign) + "2e+3 задачи #4",
                                          std::string(sign) + "2.5 задачи /4",
                                          std::string(sign) + "2,5 задачи /4",
                                          std::string(sign) + "1:02 задачи /4"}) {
                const auto input = "OpenAI:" + candidate;
                CHECK(check_result(frontend.process(input, options),
                                   input,
                                   input,
                                   7,
                                   candidate.size(),
                                   label == "auto" || label == "segment"));
            }
        }
    }
    return true;
}

bool boundaries() {
    TextFrontend frontend;
    for (const auto* input : {"id2:−2 задачи", "OpenAI2:-2 задачи", "строка2:−2 задачи"}) {
        const detail::Utf8Document document(input);
        const auto colon = std::string(input).find(':');
        const auto point = detail::codepoint_index_at_or_after(document, colon + 1);
        CHECK(detail::scan_signed_colon_prefix(document, point).has_value());
    }
    for (const auto* input : {"12:-2", "1:+2", "1:−2 задачи", "1.2:-2", "1.2a:-2 задачи"}) {
        const detail::Utf8Document document(input);
        const auto colon = std::string(input).find(':');
        const auto point = detail::codepoint_index_at_or_after(document, colon + 1);
        CHECK(!detail::scan_signed_colon_prefix(document, point));
    }
    for (const auto language : {Language::Russian, Language::English, Language::Auto}) {
        for (const auto policy :
             {MixedLanguagePolicy::DominantLanguage, MixedLanguagePolicy::SegmentCandidates}) {
            TextFrontendOptions options;
            options.language = language;
            options.mixed_language_policy = policy;
            const bool english = language != Language::Russian;
            const auto next = english ? std::string("four") : std::string("четыре");
            for (const auto* protected_word :
                 {"HTTP/2", "RTX-4090", "https://example.org/4", "dev@example.org", "foo-bar4"}) {
                const auto input = std::string("OpenAI:-2 ") + protected_word + " 4";
                const auto expected = std::string("OpenAI:-2 ") + protected_word + ' ' + next;
                // A technical neighbor is an opaque independent token, not a noun.
                const auto result = frontend.process(input, options);
                CHECK(result.normalized_text == expected);
                const auto pronunciation =
                    std::string(protected_word) == "HTTP/2"
                        ? std::string("OpenAI:-2 ") +
                              (english ? "H-T-T-P two " : "аш ти ти пи два ") + next
                        : expected;
                CHECK(result.pronunciation_text == pronunciation);
                CHECK(result.original_text == input);
                CHECK(result.warnings.size() == 1);
                CHECK(result.warnings.back().code == WarningCode::UnresolvedNumber);
                CHECK(result.warnings.back().offset == 7);
                CHECK(result.warnings.back().length == 2);
            }
            const auto numeric = frontend.process("1.2:-2", options);
            CHECK(numeric.normalized_text == "1.2:-2");
            CHECK(numeric.pronunciation_text == "1.2:-2");
            CHECK(numeric.warnings.size() == 1);
            CHECK(numeric.warnings[0].offset == 0);
            CHECK(numeric.warnings[0].length == 6);
            CHECK(numeric.warnings[0].code == WarningCode::UnresolvedNumber);
            const auto url = frontend.process("https://example.org/id:-2/4", options);
            CHECK(url.normalized_text == "https://example.org/id:-2/4");
            CHECK(url.pronunciation_text == "https://example.org/id:-2/4");
            CHECK(url.warnings.empty());
            PronunciationDictionary dictionary;
            CHECK(dictionary.add_token("задачи", "дела"));
            options.dictionary = &dictionary;
            const auto overridden = frontend.process("OpenAI:−2 задачи", options);
            CHECK(overridden.normalized_text == "OpenAI:−2 задачи");
            CHECK(overridden.pronunciation_text == "OpenAI:−2 дела");
            CHECK(overridden.dictionary_replacements.size() == 1);
            CHECK(overridden.warnings.back().offset == 7);
            CHECK(overridden.warnings.back().length == 17);
            options.dictionary = nullptr;
            options.normalize = false;
            const auto disabled = frontend.process("OpenAI:−2 задачи", options);
            CHECK(disabled.normalized_text == "OpenAI:−2 задачи");
            CHECK(disabled.warnings.size() == (language == Language::Auto ? 1u : 0u));
        }
    }
    return true;
}

bool punctuation_boundaries() {
    TextFrontend frontend;
    struct Case {
        const char* input;
        const char* russian;
        const char* english;
        std::size_t offset;
        std::size_t length;
        bool mixed;
        bool auto_russian;
    };
    const Case cases[] = {
        {"OpenAI:-2; 3", "OpenAI:-2; три", "OpenAI:-2; three", 7, 2, false, false},
        {"OpenAI:-2! 3", "OpenAI:-2! три", "OpenAI:-2! three", 7, 2, false, false},
        {"OpenAI:-2? 3", "OpenAI:-2? три", "OpenAI:-2? three", 7, 2, false, false},
        {"OpenAI:-2) 3", "OpenAI:-2) три", "OpenAI:-2) three", 7, 2, false, false},
        {"OpenAI:-2 — текст", "OpenAI:-2 — текст", "OpenAI:-2 — текст", 7, 2, true, true},
        {"OpenAI:-2 — осталось 3 задачи.",
         "OpenAI:-2 — осталось три задачи.",
         "OpenAI:-2 — осталось three задачи.",
         7,
         2,
         true,
         true},
        {"Итого:-2; далее 3 задачи.",
         "Итого:-2; далее три задачи.",
         "Итого:-2; далее three задачи.",
         11,
         2,
         false,
         true},
        {"OpenAI:-2 задачи%; 4",
         "OpenAI:-2 задачи%; четыре",
         "OpenAI:-2 задачи%; four",
         7,
         15,
         true,
         true},
        {"OpenAI:-2 задачи%", "OpenAI:-2 задачи%", "OpenAI:-2 задачи%", 7, 16, true, true},
    };
    for (const auto mode :
         {std::string("ru"), std::string("en"), std::string("auto"), std::string("segment")}) {
        TextFrontendOptions options;
        options.language = mode == "ru"   ? Language::Russian
                           : mode == "en" ? Language::English
                                          : Language::Auto;
        options.mixed_language_policy = mode == "segment" ? MixedLanguagePolicy::SegmentCandidates
                                                          : MixedLanguagePolicy::DominantLanguage;
        for (const auto& test : cases) {
            const auto result = frontend.process(test.input, options);
            const auto expected = mode == "ru" ? test.russian
                                  : mode == "en"
                                      ? test.english
                                      : (test.auto_russian ? test.russian : test.english);
            CHECK(result.original_text == test.input);
            CHECK(result.normalized_text == expected);
            CHECK(result.pronunciation_text == expected);
            const auto expected_warning_count =
                (test.mixed && (mode == "auto" || mode == "segment")) ? 2u : 1u;
            CHECK(result.warnings.size() == expected_warning_count);
            if (expected_warning_count == 2)
                CHECK(result.warnings[0].code == WarningCode::AmbiguousNormalization);
            const auto& warning = result.warnings.back();
            CHECK(warning.code == WarningCode::UnresolvedNumber);
            CHECK(warning.offset == test.offset);
            CHECK(warning.length == test.length);
            CHECK(warning.offset + warning.length <= std::string(test.input).size());
        }
    }
    return true;
}

bool typed_scanner_boundaries() {
    TextFrontend frontend;
    const auto check_modes = [&](const std::string& input,
                                 const std::string& russian,
                                 const std::string& english,
                                 const std::size_t length,
                                 const bool mixed,
                                 const bool auto_russian) {
        for (const auto mode :
             {std::string("ru"), std::string("en"), std::string("auto"), std::string("segment")}) {
            TextFrontendOptions options;
            options.language = mode == "ru"   ? Language::Russian
                               : mode == "en" ? Language::English
                                              : Language::Auto;
            options.mixed_language_policy = mode == "segment"
                                                ? MixedLanguagePolicy::SegmentCandidates
                                                : MixedLanguagePolicy::DominantLanguage;
            const auto expected = mode == "ru"   ? russian
                                  : mode == "en" ? english
                                                 : (auto_russian ? russian : english);
            CHECK(check_result(frontend.process(input, options),
                               input,
                               expected,
                               7,
                               length,
                               mixed && (mode == "auto" || mode == "segment")));
        }
        return true;
    };

    for (const std::string sign : {"+", "-", "−"}) {
        const auto core = sign + "2e+";
        CHECK(check_modes("OpenAI:" + core + "; 3",
                          "OpenAI:" + core + "; три",
                          "OpenAI:" + core + "; three",
                          core.size(),
                          false,
                          false));
        for (const std::string dash : {"—", "–"}) {
            const auto attached_dash = sign + "2" + dash + "текст";
            CHECK(check_modes("OpenAI:" + attached_dash,
                              "OpenAI:" + attached_dash,
                              "OpenAI:" + attached_dash,
                              sign.size() + 1,
                              true,
                              true));
            const auto noun_dash = sign + "2 задачи" + dash + "текст";
            CHECK(check_modes("OpenAI:" + noun_dash,
                              "OpenAI:" + noun_dash,
                              "OpenAI:" + noun_dash,
                              (sign + "2 задачи").size(),
                              true,
                              true));
        }
        const auto hyphenated = sign + "2-foo";
        CHECK(check_modes("OpenAI:" + hyphenated,
                          "OpenAI:" + hyphenated,
                          "OpenAI:" + hyphenated,
                          hyphenated.size(),
                          false,
                          false));
        const auto marked_dash = sign + "2́ — текст 3 задачи.";
        CHECK(check_modes("OpenAI:" + marked_dash,
                          "OpenAI:" + sign + "2́ — текст три задачи.",
                          "OpenAI:" + sign + "2́ — текст three задачи.",
                          sign.size() + std::string("2́").size(),
                          true,
                          true));
        const auto marked_attached_dash = sign + "2́—текст 3 задачи.";
        CHECK(check_modes("OpenAI:" + marked_attached_dash,
                          "OpenAI:" + sign + "2́—текст три задачи.",
                          "OpenAI:" + sign + "2́—текст three задачи.",
                          sign.size() + std::string("2́").size(),
                          true,
                          true));
        const auto grouped = sign + "2 002 003 задачи";
        CHECK(check_modes("OpenAI:" + grouped + "; 4",
                          "OpenAI:" + grouped + "; четыре",
                          "OpenAI:" + grouped + "; four",
                          grouped.size(),
                          true,
                          true));
        CHECK(check_modes("OpenAI:" + grouped + " 4",
                          "OpenAI:" + grouped + " четыре",
                          "OpenAI:" + grouped + " four",
                          grouped.size(),
                          true,
                          true));
        for (const auto& currency : {sign + "$2 002 003 задачи", "$" + sign + "2 002 003 задачи"})
            CHECK(check_modes("OpenAI:" + currency + "; 4",
                              "OpenAI:" + currency + "; четыре",
                              "OpenAI:" + currency + "; four",
                              currency.size(),
                              true,
                              true));
    }
    // Observed unsigned neighbor, not a new signed-colon contract.
    for (const auto mode : {0, 1, 2, 3}) {
        TextFrontendOptions options;
        options.language = mode == 0   ? Language::Russian
                           : mode == 1 ? Language::English
                                       : Language::Auto;
        if (mode == 3)
            options.mixed_language_policy = MixedLanguagePolicy::SegmentCandidates;
        const auto result = frontend.process("OpenAI:2; 3", options);
        const auto expected = mode == 0 ? "OpenAI:2; три" : "OpenAI:2; three";
        CHECK(result.original_text == "OpenAI:2; 3");
        CHECK(result.normalized_text == expected);
        CHECK(result.pronunciation_text == expected);
        CHECK(result.warnings.empty());
    }
    return true;
}

bool grouped_mark_boundaries() {
    TextFrontend frontend;
    struct Tail {
        const char* input;
        const char* candidate;
        const char* russian;
        const char* english;
        bool mixed;
    };
    const Tail tails[] = {
        {" задачи; 4", " задачи", "; четыре", "; four", true},
        {" задачи! 4", " задачи", "! четыре", "! four", true},
        {" задачи — «текст» 4", " задачи", " — «текст» четыре", " — «текст» four", true},
        {" задачи", " задачи", "", "", true},
        {"; 4", "", "; четыре", "; four", false},
        {" задачи /4; 5", " задачи /4", "; пять", "; five", true},
        {" задачи́ слово 4", " задачи́", " слово четыре", " слово four", true},
        {"x 4", "x", " четыре", " four", false},
        {"я; 4 задачи", "я", "; четыре задачи", "; four задачи", true},
    };
    for (const std::string mode : {"ru", "en", "auto", "segment"}) {
        TextFrontendOptions options;
        options.language = mode == "ru"   ? Language::Russian
                           : mode == "en" ? Language::English
                                          : Language::Auto;
        options.mixed_language_policy = mode == "segment" ? MixedLanguagePolicy::SegmentCandidates
                                                          : MixedLanguagePolicy::DominantLanguage;
        for (const std::string sign : {"+", "-", "−"}) {
            for (const auto& prefix : {sign, sign + "$", "$" + sign}) {
                for (const std::string core : {"2 002 003",
                                               "2́ 002 003",
                                               "2 002́ 003",
                                               "2 002 003́",
                                               "2́́ 002 003",
                                               "2 002́́ 003",
                                               "2 002 003́́",
                                               "2 002́ 003 004"}) {
                    for (const auto& tail : tails) {
                        const auto candidate = prefix + core + tail.candidate;
                        const auto input = "OpenAI:" + prefix + core + tail.input;
                        const bool russian = mode == "ru" || (mode != "en" && tail.mixed);
                        const auto expected =
                            "OpenAI:" + candidate + (russian ? tail.russian : tail.english);
                        CHECK(check_result(frontend.process(input, options),
                                           input,
                                           expected,
                                           7,
                                           candidate.size(),
                                           tail.mixed && (mode == "auto" || mode == "segment")));
                    }
                }
                // A lexical continuation ends grouping, unlike a bare mark.
                // The following number is then independent, not another group.
                for (const std::string suffix : {"x", "я"}) {
                    const auto candidate = prefix + "2 002́" + suffix;
                    const auto input = "OpenAI:" + candidate + " 003 задачи; 4";
                    const auto expected =
                        "OpenAI:" + candidate +
                        (mode == "en"                         ? " three задачи; four"
                         : mode == "segment" && suffix == "x" ? " три задачи; four"
                                                              : " три задачи; четыре");
                    CHECK(check_result(frontend.process(input, options),
                                       input,
                                       expected,
                                       7,
                                       candidate.size(),
                                       mode == "auto" || mode == "segment"));
                }
            }
        }
    }
    return true;
}

} // namespace

int main() {
    return signed_matrix() && boundaries() && punctuation_boundaries() &&
                   typed_scanner_boundaries() && grouped_mark_boundaries()
               ? EXIT_SUCCESS
               : EXIT_FAILURE;
}
