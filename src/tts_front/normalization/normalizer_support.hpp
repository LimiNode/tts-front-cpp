#pragma once

#include "tts_front/core/mapped_text.hpp"
#include "tts_front/core/numeric_scanner.hpp"
#include "tts_front/normalization/admission.hpp"

#include <algorithm>
#include <iterator>
#include <regex>
#include <utility>

namespace tts_front::detail {

template <typename Formatter>
MappedText
replace_matches(const MappedText& input, const std::regex& pattern, Formatter formatter) {
    MappedText output;
    output.preserved_ranges = input.preserved_ranges;
    std::size_t cursor = 0;
    std::size_t run_cursor = 0;
    for (std::sregex_iterator it(input.text.begin(), input.text.end(), pattern), end; it != end;
         ++it) {
        const auto begin = static_cast<std::size_t>(it->position());
        const auto finish = begin + static_cast<std::size_t>(it->length());
        output.append_copy_with_cursor(input, cursor, begin, run_cursor);
        const auto source = input.source_range(begin, finish);
        const bool is_preserved =
            input.preserved_ranges != nullptr && input.preserved_ranges->overlaps(source);
        if (is_preserved) {
            output.append_copy_with_cursor(input, begin, finish, run_cursor);
            cursor = finish;
            continue;
        }
        output.append_generated(input, begin, finish, formatter(*it, input));
        cursor = finish;
    }
    output.append_copy_with_cursor(input, cursor, input.text.size(), run_cursor);
    return output;
}

template <typename Formatter>
MappedText replace_numeric_matches(const MappedText& input,
                                   const Utf8Document& document,
                                   const std::regex& pattern,
                                   Formatter formatter) {
    if (!document.valid)
        return input;
    return replace_matches(input, pattern, [&](const std::smatch& match, const MappedText& source) {
        const auto begin = static_cast<std::size_t>(match.position());
        const auto end = begin + static_cast<std::size_t>(match.length());
        if (!scan_admission(document, document.span_from_bytes(begin, end)).complete())
            return match.str();
        return formatter(match, source);
    });
}

template <typename Formatter>
MappedText
replace_numeric_matches(const MappedText& input, const std::regex& pattern, Formatter formatter) {
    return replace_numeric_matches(input, Utf8Document(input.text), pattern, std::move(formatter));
}

void add_warning(WarningSink& warnings,
                 WarningCode code,
                 std::string message,
                 const MappedText& text,
                 const std::smatch& match);

void add_warning(WarningSink& warnings,
                 WarningCode code,
                 std::string message,
                 const MappedText& text,
                 const std::smatch& match,
                 std::size_t group);

void add_warning_span(WarningSink& warnings,
                      WarningCode code,
                      std::string message,
                      const MappedText& text,
                      const std::smatch& match,
                      std::size_t begin_group,
                      std::size_t end_group);

void add_warning_without_suffix(WarningSink& warnings,
                                WarningCode code,
                                std::string message,
                                const MappedText& text,
                                const std::smatch& match,
                                std::size_t suffix_group);

} // namespace tts_front::detail
