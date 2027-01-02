#pragma once

#include "tts_front/core/normalization_support.hpp"
#include "tts_front/core/numeric_scanner.hpp"
#include "tts_front/core/utf8.hpp"
#include "tts_front/core/utf8_document.hpp"

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace tts_front::detail {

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

// Original source coordinates; projected once after typed/technical edits.
struct NumericOwnership {
    SourceRangeIndex fields;
    SourceRangeIndex pending_measurements;
};

bool try_parse_long(std::string_view token, long long& value);
bool valid_date(int day, int month, int year);

enum class MixedRejection { Candidate, Boundary, Unparsed };

// All offsets refer to one unedited document. A rejection takes precedence
// over any proposed rewrite intersecting the same numeric surface.
struct TypedCandidates {
    TypedCandidates(Utf8Document input,
                    SourceRangeIndex signed_colon_ranges,
                    const std::vector<SourceRange>& technical);
    TypedCandidates(const TypedCandidates&) = delete;
    TypedCandidates& operator=(const TypedCandidates&) = delete;
    const Utf8Document document;
    // Earlier owners constrain optional prefix expansion, not grouping.
    SourceRangeIndex prior_owners;
    DecimalGroupIndex decimals;
    std::vector<SourceRange> groups;
    SourceRangeIndex grouping_barriers;
    SourceRangeIndex rejected;
    // Language matches before grouping; complete field extents afterwards.
    SourceRangeIndex typed_cores;
    std::vector<SourceEdit> replacements;
    // A contextual reading needs its lexical anchor as well as the digits.
    // Only the digits and their separator are rendered.
    struct ContextReading {
        std::size_t anchor;
        SourceEdit edit;
    };
    std::vector<ContextReading> contextual_readings;

    void reject_mixed(SourceRange range, MixedRejection reason, bool complete_refusal = false);
    void reject_complete(SourceRange range);
    void reject_marked(SourceRange range);
    bool has_proposed_edit(SourceRange range) const;
    void reject_local(SourceRange range, const char* message);
    void build_groups(const std::vector<SourceRange>& technical_barriers,
                      SurfaceClassifier classify);
    void apply(MappedText& text, WarningSink& warnings, ProtectedSpans& protected_spans);

  private:
    SourceRangeIndex signed_colon_ranges;
    SourceRangeIndex marked;
    SourceRangeIndex complete_refusals;
    std::map<std::size_t, MixedRejection> mixed_reasons;
    std::map<std::size_t, const char*> local_reasons;
};

// Runs before mixed/local rewriting. Technical ranges are from the same
// unmodified text; protected URL/email/identifier surfaces are never inspected.
void protect_signed_colon_candidates(const MappedText& text,
                                     const Utf8Document& document,
                                     WarningSink& warnings,
                                     const std::vector<SourceRange>& technical_ranges,
                                     SourceRangeIndex* admitted_ranges = nullptr);

MappedText protect_malformed_numeric_candidates(MappedText text,
                                                WarningSink& warnings,
                                                ProtectedSpans& protected_spans,
                                                const AdmissionRules& rules,
                                                const NumericOwnership* ownership = nullptr);
std::string compact_group(std::string_view input, DigitGrouping grouping);
std::vector<SourceEdit>
grouped_number_edits(const MappedText& input, const Utf8Document& document, DigitGrouping grouping);
} // namespace tts_front::detail
