#include "tts_front/core.hpp"
#include "tts_front/core/text/codepoint_classification.hpp"
#include "tts_front/core/utf8.hpp"

#include <string>

namespace tts_front::detail {

std::vector<TokenSpan> token_spans(std::string_view text, const bool include_combining_marks) {
    return token_spans(Utf8Document(text), include_combining_marks);
}

std::vector<TokenSpan> token_spans(const Utf8Document& document,
                                   const bool include_combining_marks) {
    if (!document.valid)
        return {};
    const auto& points = document.points;
    std::vector<TokenSpan> spans;
    std::size_t begin = std::string::npos;
    std::size_t end = 0;
    for (std::size_t index = 0; index < points.size(); ++index) {
        const auto& point = points[index];
        const bool embedded_dot = point.value == '.' && index > 0 && index + 1 < points.size() &&
                                  text::is_digit(points[index - 1].value) &&
                                  text::is_digit(points[index + 1].value);
        if (text::is_word_codepoint(point.value) || embedded_dot ||
            (include_combining_marks && text::is_combining_mark(point.value))) {
            if (begin == std::string::npos)
                begin = point.offset;
            end = point.offset + point.length;
        } else if (begin != std::string::npos) {
            spans.push_back({begin, end});
            begin = std::string::npos;
        }
    }
    if (begin != std::string::npos)
        spans.push_back({begin, end});
    return spans;
}

} // namespace tts_front::detail
