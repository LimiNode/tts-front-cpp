#pragma once

#include "tts_front/core/numeric_scanner.hpp"
#include "tts_front/normalization/mixed_language.hpp"

#include <optional>
#include <regex>
#include <string_view>
#include <vector>

namespace tts_front::detail {

struct MixedQuantityPattern {
    std::string_view separators;
    std::string_view prefixes;
    const std::regex& units;
    // Language-owned suffixes may require codepoint boundaries rather
    // than byte regex delimiters. A result of zero means a recognized but
    // inadmissible suffix; nullopt leaves the existing unit grammar in charge.
    std::optional<std::size_t> (*unit_end)(std::string_view, std::size_t, MixedSearch) = nullptr;
};

std::vector<MixedCandidateMatch>
scan_mixed_quantities(std::string_view input, MixedQuantityPattern pattern, MixedSearch search);

struct MixedQuantity {
    NumericLiteral number;
    std::string_view unit; // empty for prefix currency
};

std::optional<MixedQuantity> parse_mixed_quantity(std::string_view input,
                                                  MixedQuantityPattern pattern);

} // namespace tts_front::detail
