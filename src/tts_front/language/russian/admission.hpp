#pragma once

#include "tts_front/core/candidate_types.hpp"
#include "tts_front/core/numeric_scanner.hpp"
#include "tts_front/normalization/admission.hpp"

#include <optional>
#include <string_view>
#include <vector>

namespace tts_front::detail::russian {

const AdmissionRules& admission_rules();

// UTF-8 byte endpoints. A raw word with dots can be a refusal anchor
// without authorizing the corresponding replacement.
struct RubleSuffix {
    std::size_t raw_end;
    std::size_t core_end;
    std::size_t edit_end;
    std::size_t malformed_end;
    bool combining_suffix = false;
};

std::optional<RubleSuffix> scan_ruble_suffix(std::string_view input, std::size_t begin);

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
// Optional currency prefixes cannot bridge a prior technical or numeric owner.
// An owned anchor shielding the left token is not another refusal; it
// must never enter mixed admission or expand into its right neighbor.
std::vector<SourceRange> scan_unsupported_currency(const Utf8Document& document,
                                                   const SourceRangeIndex& owners = {},
                                                   SourceRangeIndex* complete_refusals = nullptr,
                                                   SourceRangeIndex* shields = nullptr);

// Raw grammar matches in source order, before shared admission or merging.
std::vector<SourceRange> scan_unsupported_currency_cores(const Utf8Document& document);

// Match the numeric core plus one supported measurement suffix without
// invoking a backtracking regex. The caller owns continuation admission.
std::vector<SourceRange> scan_admission_measurements(const Utf8Document& document,
                                                     bool include_dotted_context_space = false);

std::vector<SourceRange> scan_admission_currencies(const Utf8Document& document);

std::size_t scan_admission_measurement_at(const Utf8Document& document, std::size_t point);
std::size_t scan_admission_currency_at(const Utf8Document& document, std::size_t point);

} // namespace tts_front::detail::russian
