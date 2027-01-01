#pragma once

#include "tts_front/core/mapped_text.hpp"
#include "tts_front/language/russian/numbers.hpp"
#include "tts_front/normalization/admission.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace tts_front::detail::russian {

CardinalCase price_case(const MappedText& context, std::size_t begin);

// Numeral-only rendering for an already agreed, scanner-bounded local noun.
std::optional<std::string> bounded_noun_number(std::string_view token,
                                               std::string_view noun,
                                               const MappedText& context,
                                               std::size_t begin);

std::vector<SourceRange> collect_typed_rejections(const MappedText& text,
                                                  TypedCandidates& candidates,
                                                  WarningSink& warnings,
                                                  const std::vector<SourceRange>& technical_ranges);

// Group heads whose extent is not final until protection has run, in source bytes.
SourceRangeIndex collect_compound_rejections(const MappedText& text,
                                             TypedCandidates& candidates,
                                             const std::vector<SourceRange>& dotted_measurements,
                                             NumericOwnership& ownership);

MappedText normalize(MappedText text,
                     WarningSink& warnings,
                     ProtectedSpans protected_spans,
                     const SourceRangeIndex& deferred_groups,
                     const NumericOwnership& ownership);

} // namespace tts_front::detail::russian
