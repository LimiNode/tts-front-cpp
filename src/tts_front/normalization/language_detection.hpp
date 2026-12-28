#pragma once

#include "tts_front.hpp"
#include "tts_front/core/utf8_document.hpp"

namespace tts_front::detail {

Language detect_language(const Utf8Document& document, bool& has_cyrillic, bool& has_latin);

} // namespace tts_front::detail
