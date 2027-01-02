#include "tts_front/language/mixed_numeric.hpp"

#include "tts_front/core/text/codepoint_classification.hpp"

#include <array>

namespace tts_front::detail {
namespace {

std::size_t unit_start(std::string_view input, std::size_t pos) {
    while (pos < input.size() && text::is_horizontal_space(input[pos]))
        ++pos;
    return pos;
}

// Preserve the original char-regex byte class on each standard library.
// Interpreting this as a Unicode word would change malformed spans. Only
// single bytes are matched, never a repeated expression on the input.
bool malformed_letter(unsigned char byte) {
    static const auto letters = [] {
        std::array<bool, 256> table{};
        const std::regex letter{R"([A-Za-zА-Яа-яЁё])"};
        for (std::size_t i = 0; i < table.size(); ++i) {
            const auto c = static_cast<char>(i);
            table[i] = std::regex_match(&c, &c + 1, letter);
        }
        return table;
    }();
    return letters[byte];
}

} // namespace

std::vector<MixedCandidateMatch>
scan_mixed_quantities(std::string_view input, MixedQuantityPattern pattern, MixedSearch search) {
    std::vector<MixedCandidateMatch> matches;
    std::size_t cursor = 0;
    std::match_results<std::string_view::const_iterator> suffix;
    while (const auto token =
               next_mixed_literal(input, cursor, pattern.separators, pattern.prefixes, search)) {
        auto end = token->end;
        bool typed_suffix = false;
        if (input[token->begin] != '$') {
            const auto unit = unit_start(input, end);
            const auto typed =
                pattern.unit_end ? pattern.unit_end(input, unit, search) : std::nullopt;
            if (typed) {
                if (*typed == 0) {
                    cursor = token->integer_end;
                    continue;
                }
                end = *typed;
                typed_suffix = true;
            } else if (std::regex_search(input.begin() + unit,
                                         input.end(),
                                         suffix,
                                         pattern.units,
                                         std::regex_constants::match_continuous)) {
                end = unit + suffix.length();
            } else {
                cursor = token->integer_end;
                continue;
            }
        }
        if (search == MixedSearch::Malformed && !typed_suffix) {
            while (end < input.size() && malformed_letter(static_cast<unsigned char>(input[end])))
                ++end;
        }
        matches.push_back({token->begin, end, input.substr(token->begin, end - token->begin)});
        cursor = end;
    }
    return matches;
}

std::optional<MixedQuantity> parse_mixed_quantity(std::string_view input,
                                                  MixedQuantityPattern pattern) {
    const bool currency =
        !input.empty() && input.front() == '$' && pattern.prefixes.find('$') != input.npos;
    const auto token = next_numeric_literal(input, currency ? 1 : 0, pattern.separators);
    if (!token || token->begin != (currency ? 1u : 0u))
        return std::nullopt;
    if (currency) {
        if (token->end != input.size() || input[token->begin] == '-')
            return std::nullopt;
        return MixedQuantity{*token, {}};
    }
    const auto unit = input.substr(unit_start(input, token->end));
    if (!std::regex_match(unit.begin(), unit.end(), pattern.units))
        return std::nullopt;
    return MixedQuantity{*token, unit};
}

} // namespace tts_front::detail
