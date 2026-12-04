#pragma once

#include "tts_front/core/source_span.hpp"

#include <cstddef>
#include <string_view>
#include <vector>

namespace tts_front::detail::technical {

enum class Pattern {
    Url,
    Email,
    Utf8Email,
    Ipv4,
    Version,
    Http,
    Gpu,
    Cpp,
    Csharp,
    Identifier,
    NumericPercent
};

// Preserve the catalog's byte grammars and leftmost, greedy, non-overlapping
// ranges without recursive regex execution or rescanning failed identifier tails.
std::vector<SourceRange> scan_pattern_ranges(std::string_view value, Pattern pattern);

bool has_known_identifier_prefix(std::string_view value);

// Return only whole technical surfaces with an approved spoken rewrite.
// The caller supplies the language-specific pronunciation policy.
std::vector<SourceRange> scan_pronunciation_candidates(std::string_view value);

} // namespace tts_front::detail::technical
