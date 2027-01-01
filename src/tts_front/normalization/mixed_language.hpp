#pragma once

#include "tts_front.hpp"
#include "tts_front/core/mapped_text.hpp"
#include "tts_front/normalization/admission.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tts_front::detail {

struct TechnicalRangeIndex {
    std::vector<SourceRange> ranges;
    std::vector<SourceRange> admission_barriers;
};

struct LocalLanguageRun {
    std::size_t begin = 0;
    std::size_t end = 0;
    std::size_t segment = 0;
    std::optional<Language> language;
};

struct LocalLanguageOwnerIndex {
    std::vector<std::size_t> segment_starts;
    std::vector<LocalLanguageRun> runs;
};

struct MixedCandidateMatch {
    std::size_t begin = 0;
    std::size_t end = 0;
    std::string_view value;
    bool complete_refusal = false;
};

using MixedCandidateScanner = std::vector<MixedCandidateMatch> (*)(std::string_view);
using MixedCandidateFormatter = std::optional<std::string> (*)(std::string_view candidate,
                                                               const MappedText& context,
                                                               std::size_t begin);
using MixedNumberFormatter = std::optional<std::string> (*)(std::string_view token,
                                                            std::string_view noun,
                                                            const MappedText& context,
                                                            std::size_t begin);

struct MixedLanguageRules {
    MixedCandidateScanner scan_candidates;
    std::vector<MixedCandidateMatch> (*scan_malformed)(const Utf8Document&,
                                                       const SourceRangeIndex&);
    MixedCandidateFormatter formatter;
    MixedNumberFormatter number_formatter;
};

TechnicalRangeIndex build_technical_range_index(const Utf8Document& document);

/// Build bounded lexical runs once for local technical-token ownership.
LocalLanguageOwnerIndex
build_local_language_owner_index(const Utf8Document& document,
                                 const TechnicalRangeIndex& technical_index);

/// Detect the dominant language while excluding recognized technical spans.
Language detect_mixed_language(const Utf8Document& document,
                               bool& has_cyrillic,
                               bool& has_latin,
                               const TechnicalRangeIndex& technical_index);

/// Find the nearest owner in the candidate's bounded lexical segment.
/// Technical ranges and punctuation/newline boundaries are excluded.
std::optional<Language> detect_local_language(std::size_t begin,
                                              std::size_t end,
                                              const LocalLanguageOwnerIndex& owner_index);

/// Discover malformed candidates on the original text, before group expansion.
void collect_mixed_rejections(const MappedText& text,
                              TypedCandidates& candidates,
                              const MixedLanguageRules& dominant,
                              const MixedLanguageRules& foreign,
                              const TechnicalRangeIndex& technical_index);

/// Plan local/foreign rewrites using the groups bounded by prior owners.
void collect_mixed_replacements(const MappedText& text,
                                TypedCandidates& candidates,
                                const MixedLanguageRules& dominant,
                                const MixedLanguageRules& foreign,
                                Language dominant_language,
                                bool enable_local_ownership,
                                const TechnicalRangeIndex& technical_index);

} // namespace tts_front::detail
