#include <array>
#include <fstream>
#include <iostream>
#include <random>
#include <string>
#include <string_view>
#include <tts_front.hpp>

namespace {

void bytes(std::ostream& out, std::string_view value) {
    constexpr char hex[] = "0123456789abcdef";
    for (const unsigned char byte : value)
        out << hex[byte >> 4] << hex[byte & 15];
    out << '|';
}

void optional(std::ostream& out, std::optional<std::size_t> value) {
    if (value)
        out << *value;
    else
        out << '-';
    out << '|';
}

void result(std::ostream& out, const tts_front::TextFrontendResult& value) {
    bytes(out, value.original_text);
    bytes(out, value.normalized_text);
    bytes(out, value.pronunciation_text);
    out << value.has_uncertainty() << '|' << value.warnings.size() << '|';
    for (const auto& warning : value.warnings) {
        out << tts_front::to_string(warning.code) << '|' << warning.offset << '|' << warning.length
            << '|';
        bytes(out, warning.message);
    }
    out << value.words.size() << '|';
    for (const auto& word : value.words) {
        bytes(out, word.surface);
        bytes(out, word.pronunciation);
        out << word.source_offset << '|';
        optional(out, word.dictionary_replacement);
        optional(out, word.stressed_vowel);
        out << word.from_dictionary << '|' << word.from_automatic_rewrite << '|';
    }
    out << value.dictionary_replacements.size() << '|';
    for (const auto& replacement : value.dictionary_replacements) {
        bytes(out, replacement.input);
        bytes(out, replacement.output);
        out << replacement.offset << '|';
    }
    out << value.automatic_rewrites.size() << '|';
    for (const auto& rewrite : value.automatic_rewrites) {
        bytes(out, rewrite.input);
        bytes(out, rewrite.output);
        bytes(out, rewrite.reason);
        out << rewrite.offset << '|' << rewrite.automatic << '|';
    }
    out << value.stress_decisions.size() << '|';
    for (const auto& stress : value.stress_decisions) {
        bytes(out, stress.word);
        optional(out, stress.stressed_vowel);
        out << stress.from_dictionary << '|';
        bytes(out, stress.reason);
    }
    out << '\n';
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2 && argc != 3)
        return 2;
    std::ofstream out(argv[1], std::ios::binary);
    if (!out)
        return 2;
    tts_front::TextFrontend frontend;
    tts_front::PronunciationDictionary dictionary;
    if (!dictionary.add_token("OpenAI", "Оупенэй-ай", 1) ||
        !dictionary.add_token("план", "план", 0) || !dictionary.add_phrase("HTTP/2", "CUSTOMHTTP"))
        return 2;
    std::size_t rows = 0;
    const auto probe = [&](const char* family, const std::string& input) {
        for (const auto cleanup : {false, true}) {
            for (std::size_t mode = 0; mode < 4; ++mode) {
                tts_front::TextFrontendOptions options;
                options.language = mode == 0   ? tts_front::Language::Russian
                                   : mode == 1 ? tts_front::Language::English
                                               : tts_front::Language::Auto;
                if (mode == 3)
                    options.mixed_language_policy =
                        tts_front::MixedLanguagePolicy::SegmentCandidates;
                options.cleanup_spacing = cleanup;
                if (argc == 2) {
                    options.dictionary = &dictionary;
                    options.expand_initialisms = true;
                }
                options.diagnostics = true;
                out << family << '|' << mode << '|' << cleanup << '|';
                try {
                    result(out, frontend.process(input, options));
                } catch (const std::exception& error) {
                    bytes(out, input);
                    out << "exception|";
                    bytes(out, error.what());
                    out << '\n';
                }
                ++rows;
            }
        }
    };

    // Optional ordered hex input from generate_typed_ownership_probes.py.
    // Keep diagnostics enabled, without the built-in replay's dictionary or initialisms.
    if (argc == 3) {
        std::ifstream inputs(argv[2], std::ios::binary);
        std::string hex;
        constexpr std::string_view digits = "0123456789abcdef";
        while (std::getline(inputs, hex)) {
            // Only the record delimiter is platform-specific. Payload CR/LF are hex pairs.
            if (!inputs.eof() && !hex.empty() && hex.back() == '\r')
                hex.pop_back();
            if (hex.size() % 2 != 0)
                return 2;
            std::string input;
            for (std::size_t i = 0; i < hex.size(); i += 2) {
                const auto high = digits.find(hex[i]);
                const auto low = digits.find(hex[i + 1]);
                if (high == digits.npos || low == digits.npos)
                    return 2;
                input += static_cast<char>(high * 16 + low);
            }
            probe("replay", input);
        }
        std::cerr << "rows=" << rows << '\n';
        return inputs.eof() && rows && out ? 0 : 1;
    }

    constexpr std::array units = {
        "километров", "километра", "километр", "км",          "килограммов",
        "килограмма", "килограмм", "кг",       "kg",          "сантиметров",
        "сантиметра", "сантиметр", "см",       "миллиметров", "миллиметра",
        "миллиметр",  "мм",        "ГБ",       "МБ",          "GB",
        "MB",         "м"};
    constexpr std::array signs = {"", "-", "+", "−"};
    for (const auto* unit : units) {
        for (const auto* sign : signs) {
            const auto quantity = std::string(sign) + "2 " + unit;
            for (const auto* tail : {"", "foo", "а", "́", "́а", "́ слово", " /4", "; 4 попытки"}) {
                probe("measurement", quantity + tail);
                probe("measurement-mixed", "OpenAI: план " + quantity + tail);
            }
            probe("measurement-decimal", std::string(sign) + "2,5\n" + unit + ".");
            probe("measurement-decimal-mixed",
                  "OpenAI: после " + std::string(sign) + "2.5 " + unit + " 4 попытки");
        }
    }

    struct CurrencyShape {
        const char* number;
        const char* space;
        const char* tail;
    };
    constexpr std::array shapes = {CurrencyShape{"2", "", ""},
                                   CurrencyShape{"2", " ", "."},
                                   CurrencyShape{"2", "\t", ".x"},
                                   CurrencyShape{"2", "\n", "..x"},
                                   CurrencyShape{"2", "\r", "...x"},
                                   CurrencyShape{"2", "\v", "́"},
                                   CurrencyShape{"2", "\f", "́а"},
                                   CurrencyShape{"2", " ", "а"},
                                   CurrencyShape{"2", " \t\r\n\v\f", "́ слово"},
                                   CurrencyShape{"2", " ", "́x"},
                                   CurrencyShape{"2,5", " ", " /4"},
                                   CurrencyShape{"2.5", " ", "/4"},
                                   CurrencyShape{"2,123", " ", "; 4"},
                                   CurrencyShape{"2.123", " ", " 4"},
                                   CurrencyShape{"1 001", " ", ""},
                                   CurrencyShape{"1 001 001", " ", ""},
                                   CurrencyShape{"1 001,5", "\n", ""},
                                   CurrencyShape{"1  001,5", " ", ""},
                                   CurrencyShape{"1\t001,5", " ", ""},
                                   CurrencyShape{"1\t 001,5", " ", ""},
                                   CurrencyShape{"1 001,1,234", " ", "."},
                                   CurrencyShape{"12 1001,5", " ", ""},
                                   CurrencyShape{"1234 001,5", " ", ""},
                                   CurrencyShape{"2e+3", " ", ""},
                                   CurrencyShape{"1e+x2", " ", ""},
                                   CurrencyShape{"1e+x1e+x2", " ", "#4"}};
    for (const auto* symbol : {"рублей", "рубля", "рубль", "руб", "₽", "руд"}) {
        for (const auto* sign : signs) {
            for (const auto& shape : shapes) {
                const auto quantity =
                    std::string(sign) + shape.number + shape.space + symbol + shape.tail;
                probe("currency", quantity);
                probe("currency-mixed", "OpenAI: план " + quantity);
            }
        }
    }

    for (const auto* text : {"1 001 ₽",
                             "1 001 001 ₽",
                             "1 001,1,234 руб.",
                             "1 001,5 ₽",
                             "+2\nруб.",
                             "2\n₽",
                             "1 234,5\nруб.",
                             "2 мfoo",
                             "2 м2",
                             "2 мзадача",
                             "2 кѓа",
                             "2 руб.́",
                             "2 руб...́а",
                             "2 руб́ x",
                             "2 рубé",
                             "2 рубЖ",
                             "2 кг 4 руб....? +3 ₽; 5 попыток",
                             "после 2 попыток. после 4 попыток.",
                             "после 2 кѓ /4; из -5 руб.́ /4",
                             "OpenAI после 2 кгfoo; из 5 руб. /4",
                             "1e+x1e+x1e+x2 руб., 4 кг",
                             "OpenAI 1e+x1e+x2 ₽; после 4 попыток",
                             "OpenAI после 2 кг. 4 руб.; из 5 ₽ — конец",
                             "OpenAI 2 кгя; 4 руб... /5",
                             "2 документы; план 5 руб.",
                             "OpenAI пояснил: RTX 4090, HTTP/2 и 1 001 ₽; план C++.",
                             "OpenAI: +2 кѓ; C++ 2 руб.. /4",
                             "после 1 001,1,234 руб. — RTX 4090, C++",
                             "OpenAI: C++ — 2 ₽; из 4 кѓ /5"})
        probe("focus", text);

    for (const auto* prefix : {"", "План ", "OpenAI план ", "Уже́ English ", "после ", "OpenAI:"}) {
        for (const auto* sign : signs) {
            for (const auto* core : {"1e+x", "1e+2x", "1x+", "0001e+x", "2,5e+x", "2.5e+x"}) {
                for (const auto* tail : {"",
                                         "́",
                                         " кѓ",
                                         " кѓа",
                                         " руб.́",
                                         " /4",
                                         "; 5 попыток",
                                         " — (готово)",
                                         "%",
                                         "́ ordinary",
                                         "́ слово"}) {
                    std::string input(prefix);
                    input += sign;
                    for (int repeat = 0; repeat != 4; ++repeat)
                        input += core;
                    probe("numeric-chain", input + tail);
                }
            }
        }
    }
    std::mt19937 random(109108);
    constexpr std::array<std::string_view, 21> chunks = {"1", "12", "e",  "E", "+", "-", "−",
                                                         ".", ",",  ":",  "#", "$", "%", "/",
                                                         " ", "\t", "кг", "́",  "x", "—", ";"};
    for (std::size_t row = 0; row != 500; ++row) {
        std::string input = row % 2 == 0 ? "OpenAI план " : "";
        const auto size = 1 + random() % 30;
        for (std::size_t point = 0; point != size; ++point)
            input += chunks[random() % chunks.size()];
        probe("numeric-random", input);
    }
    std::cerr << "rows=" << rows << '\n';
    return out ? 0 : 1;
}
