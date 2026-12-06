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

    const std::string rub = "\xD1\x80\xD1\x83\xD0\xB1";
    const auto unsupported = tts_front::TextFrontend{}.process("1 250,50 " + rub + ".", russian);
    if (unsupported.normalized_text != unsupported.original_text ||
        unsupported.warnings.size() != 1 ||
        unsupported.warnings.front().code != tts_front::WarningCode::UnresolvedNumber ||
        unsupported.warnings.front().offset != 0 ||
        unsupported.warnings.front().length != unsupported.original_text.size())
        return 2;
    return 0;
}
