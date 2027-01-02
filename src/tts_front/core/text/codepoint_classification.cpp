#include "tts_front/core.hpp"

#include <cctype>

namespace tts_front::detail::text {

bool is_cyrillic(std::uint32_t cp) {
    return cp >= 0x0400 && cp <= 0x052f;
}

bool is_latin(std::uint32_t cp) {
    return (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z') || (cp >= 0x00c0 && cp <= 0x024f);
}

bool is_digit(std::uint32_t cp) {
    return cp >= '0' && cp <= '9';
}

bool is_letter(std::uint32_t cp) {
    return is_cyrillic(cp) || is_latin(cp);
}

bool is_combining_mark(std::uint32_t cp) {
    return (cp >= 0x0300 && cp <= 0x036f) || (cp >= 0x1ab0 && cp <= 0x1aff) ||
           (cp >= 0x1dc0 && cp <= 0x1dff) || (cp >= 0x20d0 && cp <= 0x20ff) ||
           (cp >= 0xfe20 && cp <= 0xfe2f);
}

bool is_word_codepoint(std::uint32_t cp) {
    return is_letter(cp) || is_digit(cp) || cp == '+' || cp == '#' || cp == '_';
}

bool is_numeric_sign(std::uint32_t cp) {
    return cp == '+' || cp == '-' || cp == 0x2212;
}

bool is_field_separator(std::uint32_t cp) {
    return cp == '.' || cp == ',' || cp == ':';
}

bool is_clause_separator(std::uint32_t cp) {
    return cp == ';' || cp == '!' || cp == '?';
}

bool is_numeric_separator(std::uint32_t cp) {
    return is_supported_numeric_separator(cp) || is_numeric_sign(cp) || cp == '/' || cp == '=' ||
           is_range_connector(cp);
}

bool is_range_connector(std::uint32_t cp) {
    return (cp >= 0x2010 && cp <= 0x2015) || cp == 0x2212;
}

bool is_currency_symbol(std::uint32_t cp) {
    return cp == '$' || cp == 0x20ac || cp == 0xa3 || cp == 0xa5 || cp == 0x20bd;
}

bool is_numeric_connector(std::uint32_t cp) {
    return is_numeric_separator(cp) ||
           (cp < 0x80 && std::ispunct(static_cast<unsigned char>(cp)) != 0);
}

bool is_multiplicative_operator(std::uint32_t cp) {
    return cp == 0x00d7 || cp == 0x00f7;
}

bool is_supported_numeric_separator(std::uint32_t cp) {
    return is_field_separator(cp) || cp == '%';
}

bool is_lexical_numeric_boundary(std::uint32_t cp) {
    return is_letter(cp) || is_combining_mark(cp) || is_digit(cp) || cp == '_';
}

bool is_horizontal_space(std::uint32_t cp) {
    return cp == ' ' || cp == '\t';
}

bool is_nonbreaking_space(const std::uint32_t cp) {
    return cp == 0x00a0 || cp == 0x202f;
}

bool is_group_space(std::uint32_t cp) {
    return is_horizontal_space(cp) || is_nonbreaking_space(cp);
}

bool is_context_space(std::uint32_t cp) {
    return is_group_space(cp) || (cp >= '\n' && cp <= '\r');
}

bool is_ascii_punctuation(std::uint32_t cp) {
    return cp < 0x80 && std::ispunct(static_cast<unsigned char>(cp)) != 0;
}

bool is_opening_delimiter(std::uint32_t cp) {
    return cp == '(' || cp == '[' || cp == '{' || cp == '"' || cp == '\'' || cp == 0x00ab ||
           cp == 0x2039 || cp == 0x2018 || cp == 0x201a || cp == 0x201c || cp == 0x201e;
}

} // namespace tts_front::detail::text
