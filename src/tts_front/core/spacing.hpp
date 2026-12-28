#pragma once

#include "tts_front/core/mapped_text.hpp"
#include "tts_front/core/utf8_document.hpp"

namespace tts_front::detail {

void cleanup_spacing(MappedText& input, Utf8Document& document);

} // namespace tts_front::detail
