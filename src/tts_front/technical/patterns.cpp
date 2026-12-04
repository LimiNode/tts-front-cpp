#include "tts_front/technical.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <vector>

namespace tts_front::detail::technical {

namespace {

bool letter(unsigned char byte) {
    return (byte >= 'A' && byte <= 'Z') || (byte >= 'a' && byte <= 'z');
}

bool digit(unsigned char byte) {
    return byte >= '0' && byte <= '9';
}

bool word(unsigned char byte) {
    return letter(byte) || digit(byte) || byte == '_';
}

bool space(unsigned char byte) {
    return byte == ' ' || byte == '\t' || byte == '\r' || byte == '\n' || byte == '\f' ||
           byte == '\v';
}

bool boundary(std::string_view value, std::size_t end) {
    return end == value.size() || !word(value[end]);
}

bool delimiter(char byte) {
    return byte == '-' || byte == '+' || byte == '$';
}

bool identifier_byte(unsigned char byte) {
    return word(byte) || byte == '+' || byte == '.' || byte == '$' || byte == '#' || byte == '-';
}

std::size_t digits_end(std::string_view value, std::size_t begin) {
    while (begin < value.size() && digit(value[begin]))
        ++begin;
    return begin;
}

// A numeric component can backtrack to an earlier dot, but never into a digit
// run: every byte inside that run is a word byte. Retain the last legal end.
std::size_t dotted_end(std::string_view value, std::size_t begin, bool version, bool bounded) {
    auto cursor = digits_end(value, begin);
    if (cursor == begin)
        return 0;
    std::size_t finish = !version && (!bounded || boundary(value, cursor)) ? cursor : 0;
    while (cursor < value.size() && value[cursor] == '.') {
        const auto next = digits_end(value, cursor + 1);
        if (next == cursor + 1)
            break;
        cursor = next;
        if (!bounded || boundary(value, cursor))
            finish = cursor;
        if (!version)
            break;
    }
    return finish;
}

std::size_t ipv4_end(std::string_view value, std::size_t begin, bool bounded) {
    auto cursor = begin;
    for (int component = 0; component != 4; ++component) {
        const auto start = cursor;
        while (cursor < value.size() && cursor - start < 3 && digit(value[cursor]))
            ++cursor;
        if (cursor == start)
            return 0;
        if (component != 3) {
            if (cursor == value.size() || value[cursor] != '.')
                return 0;
            ++cursor;
        }
    }
    return !bounded || boundary(value, cursor) ? cursor : 0;
}

std::size_t gpu_end(std::string_view value, std::size_t begin, bool bounded) {
    for (const std::string_view prefix : {"RTX", "CUDA", "GPU", "API"}) {
        if (value.substr(begin, prefix.size()) != prefix)
            continue;
        auto cursor = begin + prefix.size();
        const auto start = cursor;
        while (cursor < value.size() && space(value[cursor]))
            ++cursor;
        return cursor == start ? 0 : dotted_end(value, cursor, false, bounded);
    }
    return 0;
}

// Cache one maximal identifier run. Failed starts within it reuse its endpoint
// and last eligible delimiter instead of repeating a suffix search.
struct IdentifierRun {
    std::size_t end = 0;
    std::size_t finish = 0;
    std::size_t last_delimiter = 0;
    std::size_t spaced_finish = 0;

    void reset(std::string_view value, std::size_t begin) {
        end = begin;
        while (end < value.size() && identifier_byte(value[end]))
            ++end;
        finish = end;
        while (finish > begin && value[finish - 1] == '+')
            --finish;
        last_delimiter = begin;
        for (auto point = begin; point + 1 < finish; ++point)
            if (delimiter(value[point]))
                last_delimiter = point;
        spaced_finish = 0;
        if (end > begin && delimiter(value[end - 1])) {
            auto cursor = end;
            while (cursor < value.size() && (value[cursor] == ' ' || value[cursor] == '\t'))
                ++cursor;
            const auto start = cursor;
            while (cursor < value.size() && identifier_byte(value[cursor]) && value[cursor] != '+')
                ++cursor;
            if (cursor > start)
                spaced_finish = cursor;
        }
    }

    std::size_t match(std::size_t begin, bool spaced) const {
        if (spaced && spaced_finish != 0 && end > begin + 1)
            return spaced_finish;
        return last_delimiter > begin ? finish : 0;
    }
};

std::vector<SourceRange> scan_email(std::string_view value, bool utf8_email) {
    std::vector<SourceRange> ranges;

    const auto local = [&](unsigned char byte) {
        return word(byte) || byte == '.' || byte == '%' || byte == '+' || byte == '-' ||
               (utf8_email && (byte == ',' || byte >= 0x80));
    };
    // Preserve both catalog byte grammars, including the UTF-8 rule's ASCII
    // word boundary, without recursive backtracking over long local parts.
    for (std::size_t begin = 0; begin < value.size();) {
        const bool starts = utf8_email
                                ? letter(value[begin]) && (begin == 0 || !word(value[begin - 1]))
                                : local(value[begin]);
        if (!starts) {
            ++begin;
            continue;
        }
        auto at = begin + 1;
        while (at < value.size() && local(value[at]))
            ++at;
        if (at == value.size() || value[at] != '@') {
            begin = at;
            continue;
        }
        auto cursor = at + 1;
        std::size_t finish = 0;
        while (cursor < value.size()) {
            const auto byte = value[cursor];
            if (byte == '.') {
                auto letters_end = cursor + 1;
                while (letters_end < value.size() && letter(value[letters_end]))
                    ++letters_end;
                if (cursor > at + 1 && letters_end - cursor > 2)
                    finish = letters_end;
                cursor = letters_end;
            } else if (letter(byte) || digit(byte) || byte == '-') {
                ++cursor;
            } else {
                break;
            }
        }
        if (finish != 0) {
            ranges.push_back({begin, finish - begin});
            begin = finish;
        } else {
            begin = at + 1;
        }
    }
    return ranges;
}

} // namespace

std::vector<SourceRange> scan_pattern_ranges(std::string_view value, Pattern pattern) {
    if (pattern == Pattern::Email || pattern == Pattern::Utf8Email)
        return scan_email(value, pattern == Pattern::Utf8Email);
    std::vector<SourceRange> ranges;
    IdentifierRun identifier;
    for (std::size_t begin = 0; begin < value.size();) {
        std::size_t finish = 0;
        const bool at_boundary = begin == 0 || !word(value[begin - 1]);
        const auto tail = value.substr(begin);
        switch (pattern) {
        case Pattern::Url: {
            const auto prefix = tail.substr(0, 7) == "http://"    ? 7
                                : tail.substr(0, 8) == "https://" ? 8
                                                                  : 0;
            if (prefix != 0) {
                auto cursor = begin + prefix;
                while (cursor < value.size() && !space(value[cursor]))
                    ++cursor;
                if (cursor > begin + prefix)
                    finish = cursor;
            }
            break;
        }
        case Pattern::Ipv4:
            if (at_boundary)
                finish = ipv4_end(value, begin, true);
            break;
        case Pattern::Version:
            if (at_boundary && (value[begin] == 'v' || value[begin] == 'V'))
                finish = dotted_end(value, begin + 1, true, true);
            break;
        case Pattern::Http:
            if (at_boundary && tail.substr(0, 5) == "HTTP/")
                finish = dotted_end(value, begin + 5, false, true);
            break;
        case Pattern::Gpu:
            if (at_boundary)
                finish = gpu_end(value, begin, true);
            break;
        case Pattern::Cpp:
            if (tail.substr(0, 3) == "C++")
                finish = begin + 3;
            break;
        case Pattern::Csharp:
            if (tail.substr(0, 2) == "C#")
                finish = begin + 2;
            break;
        case Pattern::Identifier:
        case Pattern::NumericPercent: {
            const bool admission = pattern == Pattern::NumericPercent;
            if (admission) {
                if (value[begin] == 'v' || value[begin] == 'V')
                    finish = dotted_end(value, begin + 1, true, false);
                if (finish == 0 && tail.substr(0, 5) == "HTTP/")
                    finish = dotted_end(value, begin + 5, false, false);
                if (finish == 0 && tail.substr(0, 2) == "C#")
                    finish = dotted_end(value, begin + 2, false, false);
                if (finish == 0)
                    finish = gpu_end(value, begin, false);
                if (finish == 0)
                    finish = ipv4_end(value, begin, false);
            }
            if (finish == 0 && value[begin] == '#' && begin + 1 < value.size() &&
                digit(value[begin + 1]))
                finish = digits_end(value, begin + 1);
            if (finish == 0 && letter(value[begin])) {
                if (begin >= identifier.end)
                    identifier.reset(value, begin);
                finish = identifier.match(begin, admission);
                if (admission && finish != 0) {
                    const auto relative_dollar =
                        value.substr(begin + 1, identifier.end - begin - 1).find('$');
                    if (relative_dollar != std::string_view::npos) {
                        const auto dollar = begin + 1 + relative_dollar;
                        auto cursor = dollar + 1;
                        if (cursor < value.size() &&
                            (value[cursor] == '+' || value[cursor] == '-')) {
                            ++cursor;
                            while (cursor < value.size() &&
                                   (value[cursor] == ' ' || value[cursor] == '\t'))
                                ++cursor;
                        }
                        const auto end = digits_end(value, cursor);
                        if (end != cursor)
                            finish = end;
                    }
                }
            }
            break;
        }
        case Pattern::Email:
        case Pattern::Utf8Email:
            break;
        }
        if (finish != 0) {
            ranges.push_back({begin, finish - begin});
            begin = finish;
        } else {
            ++begin;
        }
    }
    return ranges;
}

bool has_known_identifier_prefix(std::string_view value) {
    constexpr std::array<std::string_view, 5> prefixes = {"RTX", "CUDA", "GPU", "API", "C++"};
    for (const auto prefix : prefixes) {
        if (value.rfind(prefix, 0) == 0)
            return true;
    }
    return false;
}

std::vector<SourceRange> scan_pronunciation_candidates(std::string_view value) {
    std::vector<SourceRange> candidates;
    std::vector<SourceRange> opaque_ranges;
    const auto collect_opaque = [&](Pattern pattern) {
        const auto ranges = scan_pattern_ranges(value, pattern);
        opaque_ranges.insert(opaque_ranges.end(), ranges.begin(), ranges.end());
    };
    collect_opaque(Pattern::Url);
    collect_opaque(Pattern::Utf8Email);
    collect_opaque(Pattern::Email);
    const auto append_exact = [&](Pattern pattern, std::string_view expected) {
        for (const auto& range : scan_pattern_ranges(value, pattern)) {
            const auto offset = range.offset;
            const auto length = range.length;
            const auto overlaps_opaque = std::any_of(
                opaque_ranges.begin(), opaque_ranges.end(), [&](const SourceRange& range) {
                    return range.offset < offset + length && offset < range.offset + range.length;
                });
            if (overlaps_opaque)
                continue;
            if (value.substr(offset, length) != expected)
                continue;
            const auto before = offset == 0 ? '\0' : value[offset - 1];
            const auto after = offset + length == value.size() ? '\0' : value[offset + length];
            const auto is_word_byte = [](char byte) {
                return std::isalnum(static_cast<unsigned char>(byte)) != 0 || byte == '_';
            };
            if (is_word_byte(before) || is_word_byte(after))
                continue;
            if (expected == "RTX 4090" && offset + length < value.size()) {
                auto suffix = offset + length;
                while (suffix < value.size() &&
                       std::isspace(static_cast<unsigned char>(value[suffix])) != 0)
                    ++suffix;
                if (value.substr(suffix, 2) == "Ti" &&
                    (suffix + 2 == value.size() || !is_word_byte(value[suffix + 2])))
                    continue;
            }
            candidates.push_back({offset, length});
        }
    };
    append_exact(Pattern::Gpu, "RTX 4090");
    append_exact(Pattern::Cpp, "C++");
    append_exact(Pattern::Http, "HTTP/2");
    std::sort(candidates.begin(),
              candidates.end(),
              [](const SourceRange& left, const SourceRange& right) {
                  return left.offset < right.offset ||
                         (left.offset == right.offset && left.length > right.length);
              });
    return candidates;
}

} // namespace tts_front::detail::technical
