#include <string>
#include <tts_front.hpp>

namespace {

bool unchanged(const std::string& input, tts_front::TextFrontendOptions options) {
    const auto result = tts_front::TextFrontend{}.process(input, options);
    return result.original_text == input && result.normalized_text == input &&
           result.pronunciation_text == input && result.dictionary_replacements.empty() &&
           result.automatic_rewrites.empty() && result.warnings.empty();
}

} // namespace

int main() {
    const std::string version = "v1." + std::string(100000, '1');
    tts_front::TextFrontendOptions russian;
    russian.language = tts_front::Language::Russian;
    if (!unchanged(version, russian))
        return 1;

    constexpr struct {
        const char* input;
        const char* expected;
        std::size_t offset;
        std::size_t length;
    } cases[] = {
        {"1 250,50 руб.", "1 250,50 руб.", 0, 16},
        {"1 001 ₽", "1 001 ₽", 0, 9},
        {"1 001 001 ₽", "1 001 001 ₽", 0, 13},
        {"1 001,1,234 руб.", "1 001,1,234 руб.", 0, 19},
        {"+1руб+1руб", "+1руб+1руб", 0, 16},
        {"+1руб+2 руб./4; 5 попыток", "+1руб+2 руб./4; пять попыток", 0, 20},
        {"1кг/1кг/1кг", "1кг/1кг/1кг", 0, 17},
        {"1кг / 2кг / 3кг", "1кг / 2кг / 3кг", 0, 21},
        {"0001руб+0001руб", "0001руб+0001руб", 0, 21},
        {"2 кѓа", "2 кѓа", 0, 10},
        {"+2 кгfoo", "+2 кгfoo", 1, 9},
    };
    const auto check = [&](const char* input,
                           const char* expected,
                           const std::size_t offset,
                           const std::size_t length) {
        const auto result = tts_front::TextFrontend{}.process(input, russian);
        return result.original_text == input && result.normalized_text == expected &&
               result.pronunciation_text == expected && result.warnings.size() == 1 &&
               result.warnings.front().code == tts_front::WarningCode::UnresolvedNumber &&
               result.warnings.front().offset == offset &&
               result.warnings.front().length == length &&
               result.warnings.front().message ==
                   "Unsupported numeric-like candidate preserved verbatim";
    };
    for (const auto cleanup : {false, true}) {
        russian.cleanup_spacing = cleanup;
        for (const auto& test : cases)
            if (!check(test.input, test.expected, test.offset, test.length))
                return 2;
    }
    russian.cleanup_spacing = false;
    if (!check("2\n₽", "2\n₽", 0, 5))
        return 3;
    const std::string nbsp = std::string("\xD0\xBF\xD0\xBE\xD1\x81\xD0\xBB\xD0\xB5 2\xE2\x80\xAF") +
                             "000 \xD1\x80\xD1\x83\xD0\xB1\xD0\xBB\xD0\xB5\xD0\xB9";
    const std::string nbsp_currency =
        std::string("\xD0\xB4\xD0\xBE 2\xC2\xA0") + "000 \xD1\x80\xD1\x83\xD0\xB1.";
    for (const auto& test : {std::pair{nbsp, std::pair<std::size_t, std::size_t>{11, 7}},
                             std::pair{nbsp_currency, std::pair<std::size_t, std::size_t>{5, 6}}}) {
        const auto result = tts_front::TextFrontend{}.process(test.first, russian);
        if (result.original_text != test.first || result.normalized_text != test.first ||
            result.pronunciation_text != test.first || result.warnings.size() != 1 ||
            result.warnings.front().code != tts_front::WarningCode::UnresolvedNumber ||
            result.warnings.front().offset != test.second.first ||
            result.warnings.front().length != test.second.second)
            return 4;
    }
    return 0;
}
