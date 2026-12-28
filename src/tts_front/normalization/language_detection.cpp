#include "tts_front/core/text/codepoint_classification.hpp"
#include "tts_front/normalization.hpp"

namespace tts_front::detail {

Language detect_language(const Utf8Document& document, bool& has_cyrillic, bool& has_latin) {
    std::size_t cyrillic_count = 0;
    std::size_t latin_count = 0;
    for (const auto& point : document.points) {
        cyrillic_count += text::is_cyrillic(point.value) ? 1 : 0;
        latin_count += text::is_latin(point.value) ? 1 : 0;
    }
    has_cyrillic = cyrillic_count != 0;
    has_latin = latin_count != 0;
    return has_cyrillic ? Language::Russian : Language::English;
}

} // namespace tts_front::detail
