#include "tts_front/language/english.hpp"
#include "tts_front/language/english/numbers.hpp"
#include "tts_front/language/english/patterns.hpp"
#include "tts_front/language/mixed_numeric.hpp"
#include "tts_front/normalization/admission.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tts_front::detail::english {
namespace {

MixedQuantityPattern candidate_pattern() {
    return {".", "$", patterns().mixed_suffix};
}

MixedQuantityPattern malformed_pattern() {
    return {".", "$+", patterns().malformed_suffix};
}

std::optional<std::string> format(std::string_view candidate, const MappedText&, std::size_t) {
    const auto match = parse_mixed_quantity(candidate, candidate_pattern());
    if (!match)
        return std::nullopt;
    const auto& token = match->number;
    const auto integer_text = token.integer(candidate);
    const auto fraction = token.fraction(candidate);
    if (match->unit.empty())
        return dollar_amount(integer_text, fraction);
    long long value = 0;
    if (!try_parse_long(integer_text, value))
        return std::nullopt;
    return measurement(integer_text, value, fraction, match->unit);
}

std::optional<std::string>
format_number(std::string_view candidate, std::string_view, const MappedText&, std::size_t) {
    long long value = 0;
    if (!try_parse_long(candidate, value))
        return std::nullopt;
    return number_for_token(candidate, value);
}

std::vector<MixedCandidateMatch> scan_candidate_matches(std::string_view text) {
    return scan_mixed_quantities(text, candidate_pattern(), MixedSearch::Candidate);
}

std::vector<MixedCandidateMatch> scan_malformed_matches(const Utf8Document& document,
                                                        const SourceRangeIndex&) {
    return scan_mixed_quantities(document.bytes, malformed_pattern(), MixedSearch::Malformed);
}

} // namespace

const MixedLanguageRules& mixed_language_rules() {
    static const MixedLanguageRules rules{
        &scan_candidate_matches, &scan_malformed_matches, &format, &format_number};
    return rules;
}

} // namespace tts_front::detail::english
