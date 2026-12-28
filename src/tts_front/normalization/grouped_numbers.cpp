#include "tts_front/normalization.hpp"
#include "tts_front/normalization/admission.hpp"

#include <algorithm>
#include <cctype>
#include <string>

namespace tts_front::detail {

MappedText collapse_grouped_numbers(const MappedText& input, DigitGrouping grouping) {
    const Utf8Document document(input.text);
    if (!document.valid)
        return input;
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
        auto number = input.text.substr(begin, token->length);
        number.erase(std::remove_if(number.begin(),
                                    number.end(),
                                    [grouping](unsigned char c) {
                                        return grouping == DigitGrouping::Space
                                                   ? std::isspace(c) != 0
                                                   : c == ',';
                                    }),
                     number.end());
        edits.push_back({begin, cursor, std::move(number)});
    }
    return apply_source_edits(input, std::move(edits));
}

} // namespace tts_front::detail
