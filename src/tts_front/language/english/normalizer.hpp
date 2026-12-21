#pragma once

#include "tts_front/core/mapped_text.hpp"
#include "tts_front/normalization/admission.hpp"

namespace tts_front::detail::english {

void collect_calendar_grouping_barriers(const MappedText& text, TypedCandidates& candidates);
void collect_typed_rejections(const MappedText& text, TypedCandidates& candidates);

MappedText
normalize(MappedText text, WarningSink& warnings, std::vector<ProtectedSpan> protected_spans);

} // namespace tts_front::detail::english
