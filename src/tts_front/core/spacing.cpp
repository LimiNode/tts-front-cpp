#include "tts_front/core.hpp"

#include <utility>

namespace tts_front::detail {

void cleanup_spacing(MappedText& input, Utf8Document& document) {
    MappedText result;
    result.preserved_ranges = input.preserved_ranges;
    result.text.reserve(input.text.size());
    if (!document.valid)
        return;
    bool pending_space = false;
    std::size_t space_begin = 0;
    std::size_t run_cursor = 0;
    for (const auto& point : document.points) {
        if (text::is_context_space(point.value)) {
            if (!pending_space && !result.text.empty())
                space_begin = point.offset;
            pending_space = !result.text.empty();
            continue;
        }
        const bool punctuation = point.value == ',' || point.value == '.' || point.value == ';' ||
                                 point.value == ':' || point.value == '!' || point.value == '?';
        if (pending_space && !punctuation && !result.text.empty())
            result.append_generated(input, space_begin, point.offset, " ");
        pending_space = false;
        result.append_copy_with_cursor(
            input, point.offset, point.offset + point.length, run_cursor);
    }
    const bool changed = result.text != input.text;
    input = std::move(result);
    if (changed)
        document = Utf8Document(input.text);
    else
        document.bytes = input.text;
}

} // namespace tts_front::detail
