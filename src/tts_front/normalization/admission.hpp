#pragma once

#include "tts_front/core/normalization_support.hpp"
#include "tts_front/core/utf8.hpp"
#include "tts_front/core/utf8_document.hpp"

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace tts_front::detail {

using SurfaceClassifier =
    void (*)(std::string_view, const Utf8Document&, std::size_t, bool&, bool&);

enum class CandidateValidityState { NotApplicable, Supported, Malformed };
enum class CandidateSurfaceClass { Unknown, CommaGrouped, DottedDate, DottedPercentage };

struct CandidateStructure {
    std::size_t separators = 0;
    bool attached_lexical_suffix = false;
    bool has_dotted_decimal = false;
    bool has_percent = false;
};

struct CandidateValidity {
    CandidateValidityState state = CandidateValidityState::NotApplicable;
    CandidateSurfaceClass surface = CandidateSurfaceClass::Unknown;
};

using CandidateValidityClassifier = CandidateValidity (*)(std::string_view,
                                                          const CandidateStructure&);

struct AdmissionRules {
    SurfaceClassifier classify_surface = nullptr;
    CandidateValidityClassifier classify_candidate = nullptr;
};

bool numeric_match_has_valid_boundaries(const std::vector<Utf8CodePoint>& points,
                                        std::size_t begin,
                                        std::size_t end);
bool try_parse_long(std::string_view token, long long& value);
bool valid_date(int day, int month, int year);

enum class MixedRejection { Candidate, Boundary, Unparsed };

// All offsets refer to one unedited document. A rejection takes precedence
// over any proposed rewrite intersecting the same numeric surface.
struct TypedCandidates {
    TypedCandidates(std::string_view input, SourceRangeIndex signed_colon_ranges);
    const Utf8Document document;
    std::vector<SourceRange> groups;
    SourceRangeIndex grouping_barriers;
    SourceRangeIndex rejected;
    std::vector<SourceRange> typed_cores;
    std::vector<SourceEdit> replacements;

    void reject_mixed(SourceRange range, MixedRejection reason);
    void build_groups(const std::vector<SourceRange>& technical_barriers);
    void
    apply(MappedText& text, WarningSink& warnings, std::vector<ProtectedSpan>& protected_spans);

  private:
    SourceRangeIndex signed_colon_ranges;
    std::map<std::size_t, MixedRejection> mixed_reasons;
};

// Runs before mixed/local rewriting. Technical ranges are from the same
// unmodified text; protected URL/email/identifier surfaces are never inspected.
MappedText protect_signed_colon_candidates(MappedText text,
                                           WarningSink& warnings,
                                           const std::vector<SourceRange>& technical_ranges,
                                           SourceRangeIndex* admitted_ranges = nullptr);

MappedText protect_malformed_numeric_candidates(MappedText text,
                                                WarningSink& warnings,
                                                std::vector<ProtectedSpan>& protected_spans,
                                                const AdmissionRules& rules);
MappedText collapse_grouped_numbers(const MappedText& input);
} // namespace tts_front::detail
