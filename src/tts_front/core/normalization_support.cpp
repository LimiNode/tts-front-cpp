#include "tts_front/core.hpp"

#include <algorithm>
#include <utility>

namespace tts_front::detail {

WarningSink::WarningSink(std::vector<TextWarning>& warning_output, SourceRangeIndex ranges)
    : warnings(warning_output), preserved_ranges(std::move(ranges)) {
    diagnostic_keys.reserve(warnings.size());
    for (const auto& warning : warnings)
        diagnostic_keys.insert({warning.code, warning.offset, warning.length});
}

std::size_t WarningSink::DiagnosticKeyHash::operator()(const DiagnosticKey& key) const {
    const auto code = static_cast<std::size_t>(key.code);
    std::size_t hash = code + static_cast<std::size_t>(0x9e3779b9U);
    hash ^= key.offset + (hash << 6U) + (hash >> 2U);
    hash ^= key.length + (hash << 6U) + (hash >> 2U);
    return hash;
}

void WarningSink::add_range(WarningCode code,
                            std::string message,
                            std::size_t offset,
                            std::size_t length) {
    if (!diagnostic_keys.insert({code, offset, length}).second)
        return;
    warnings.push_back({code, std::move(message), offset, length});
}

void WarningSink::preserve(const SourceRange source) {
    if (source.length != 0) {
        preserved_ranges.insert(source);
    }
}

void WarningSink::add(WarningCode code, std::string message, SourceRange source) {
    preserve(source);
    add_range(code, std::move(message), source.offset, source.length);
}

void WarningSink::replace_warning(const WarningCode code,
                                  const SourceRange old_source,
                                  std::string message,
                                  const SourceRange source) {
    diagnostic_keys.erase({code, old_source.offset, old_source.length});
    warnings.erase(std::remove_if(warnings.begin(),
                                  warnings.end(),
                                  [&](const TextWarning& warning) {
                                      return warning.code == code &&
                                             warning.offset == old_source.offset &&
                                             warning.length == old_source.length;
                                  }),
                   warnings.end());
    add(code, std::move(message), source);
}

void add_protected_candidate(const MappedText& text,
                             const NumericCandidate& candidate,
                             WarningSink& warnings,
                             ProtectedSpans& protected_spans,
                             std::vector<SourceEdit>& edits) {
    const auto begin = candidate.span.byte_begin;
    const auto end = candidate.span.byte_end;
    if (begin >= end)
        return;
    if (!edits.empty() && begin < edits.back().end)
        return;
    warnings.add(
        WarningCode::UnresolvedNumber, unsupported_numeric_message, text.source_range(begin, end));
    const auto marker = protected_spans.add(text.text, text.text.substr(begin, end - begin));
    edits.push_back({begin, end, marker});
}

std::string ProtectedSpans::add(std::string_view input, std::string value) {
    constexpr std::string_view prefix = "\x01tts_front_protected_";
    if (spans.empty()) {
        auto begin = input.find(prefix);
        while (begin != input.npos) {
            auto end = begin + prefix.size();
            while (end < input.size() && input[end] >= 'a' && input[end] <= 'z')
                ++end;
            if (end < input.size() && input[end] == '\x02')
                reserved.emplace(input.substr(begin, end + 1 - begin));
            begin = input.find(prefix, end);
        }
    }
    std::string marker;
    do {
        marker = prefix;
        auto id = next++;
        do {
            marker.push_back(static_cast<char>('a' + id % 26));
            id /= 26;
        } while (id != 0);
        marker.push_back('\x02');
    } while (reserved.count(marker) != 0);
    spans.push_back({marker, std::move(value)});
    return marker;
}

SourceEdit ProtectedSpans::protect_reading(const MappedText& input, SourceEdit edit) {
    if (!edit.replacement.empty()) {
        const auto first =
            utf8_sequence_length(static_cast<unsigned char>(edit.replacement.front()));
        if (text::is_letter(previous_codepoint(edit.replacement, first).value))
            word_starts.insert(input.source_range(edit.begin, edit.end).offset);
    }
    edit.replacement = add(input.text, std::move(edit.replacement));
    return edit;
}

bool ProtectedSpans::word_at(const MappedText& input, Utf8CodePoint point) const {
    return text::is_letter(point.value) ||
           (point.value == 0x01 && !word_starts.empty() &&
            word_starts.count(input.source_range(point.offset, point.offset + 1).offset));
}

bool overlaps_preserved_range(const MappedText& text, std::size_t begin, std::size_t end) {
    if (!text.preserved_ranges || begin >= end)
        return false;
    return text.preserved_ranges->overlaps(text.source_range(begin, end));
}

} // namespace tts_front::detail
