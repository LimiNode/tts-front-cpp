#include "tts_front/normalization.hpp"
#include "tts_front/normalization/admission.hpp"

#include <algorithm>
#include <cctype>
#include <string>

namespace tts_front::detail {

std::string compact_group(std::string_view input, DigitGrouping grouping) {
    std::string number(input);
    number.erase(std::remove_if(number.begin(),
                                number.end(),
                                [grouping](unsigned char c) {
                                    return grouping == DigitGrouping::Space ? std::isspace(c) != 0
                                                                            : c == ',';
                                }),
                 number.end());
    return number;
}

std::vector<SourceEdit> grouped_number_edits(const MappedText& input,
                                             const Utf8Document& document,
                                             DigitGrouping grouping) {
    if (!document.valid)
        return {};
    std::vector<SourceEdit> edits;
    std::size_t cursor = 0;
    while (const auto token = next_grouped_literal(input.text, cursor, grouping)) {
        const auto begin = token->offset;
        const auto match = begin == 0 ? 0 : begin - 1;
        cursor = begin + token->length;
        // The delimiter belongs to admission for both shapes. Only the
        // whitespace pass also includes it in the preserved-range check.
        const auto protected_begin = grouping == DigitGrouping::Space ? match : begin;
        if (overlaps_preserved_range(input, protected_begin, cursor) ||
            !scan_admission(document, document.span_from_bytes(match, cursor)).complete())
            continue;
        const auto group = document.bytes.substr(begin, token->length);
        edits.push_back({begin, cursor, compact_group(group, grouping)});
    }
    return edits;
}

} // namespace tts_front::detail
