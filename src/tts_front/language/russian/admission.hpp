#pragma once

#include "tts_front/core/candidate_types.hpp"
#include "tts_front/core/normalization_support.hpp"
#include "tts_front/core/numeric_scanner.hpp"
#include "tts_front/normalization/admission.hpp"

#include <optional>
#include <string_view>
#include <vector>

namespace tts_front::detail::russian {

const AdmissionRules& admission_rules();

struct GenitiveSurfaceAdmission {
    std::size_t end = 0;
    CandidateSurfaceKind kind = CandidateSurfaceKind::Contextual;
};

// The start is a codepoint index; the returned endpoint is a source byte offset.
GenitiveSurfaceAdmission classify_genitive_surface(const Utf8Document& document,
                                                   std::size_t point,
                                                   bool malformed_combining);

// Language-owned boundary for decomposed known suffix surfaces such as `м́`.
// The returned range is a complete source byte span, including continuations.
std::optional<SourceRange> scan_combining_suffix(const Utf8Document& document,
                                                 const CandidateSurface& surface,
                                                 bool include_numeric_continuations = false,
                                                 NumericScanCursor* cursor = nullptr);

// Scan unsupported Russian currency surfaces once for all language paths.
// The returned spans include typed continuations, but stop before an
// independent following number (for example, `+2,50 руб. 3`).
std::vector<SourceRange> scan_unsupported_currency(const Utf8Document& document);

// Raw grammar matches in source order, before shared admission or merging.
std::vector<SourceRange> scan_unsupported_currency_cores(const Utf8Document& document);

// Match the numeric core plus one supported measurement suffix without
// invoking a backtracking regex. The caller owns continuation admission.
std::vector<SourceRange> scan_admission_measurements(const Utf8Document& document);

std::vector<SourceRange> scan_admission_currencies(const Utf8Document& document);

std::size_t scan_admission_measurement_at(const Utf8Document& document, std::size_t point);
std::size_t scan_admission_currency_at(const Utf8Document& document, std::size_t point);

MappedText protect_combining_suffix_candidates(MappedText text,
                                               WarningSink& warnings,
                                               std::vector<ProtectedSpan>& protected_spans);

} // namespace tts_front::detail::russian
