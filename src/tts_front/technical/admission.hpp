#pragma once

#include "tts_front/core/normalization_support.hpp"
#include "tts_front/core/utf8_document.hpp"

#include <string_view>
#include <vector>

namespace tts_front::detail::technical {

MappedText protect(MappedText text, ProtectedSpans& protected_spans);
MappedText restore(MappedText text, const ProtectedSpans& protected_spans);
MappedText protect_numeric_candidates(MappedText text,
                                      WarningSink& warnings,
                                      ProtectedSpans& protected_spans,
                                      const SourceRangeIndex* fields = nullptr);

// Return merged ranges that technical shielding will protect. Language
// admission may use this preflight index to avoid diagnosing numeric-looking
// substrings inside URLs, e-mails, and identifiers.
// Optional admission barriers share the scan but leave numeric-owned generic
// scientific/hash continuations visible to the numeric admission endpoint.
std::vector<SourceRange>
scan_protected_ranges(const Utf8Document& document,
                      std::vector<SourceRange>* admission_barriers = nullptr);

} // namespace tts_front::detail::technical
