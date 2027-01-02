#pragma once

#include <cstdint>

namespace tts_front::detail {

namespace text {

bool is_cyrillic(std::uint32_t cp);
bool is_latin(std::uint32_t cp);
bool is_digit(std::uint32_t cp);
bool is_letter(std::uint32_t cp);
bool is_combining_mark(std::uint32_t cp);
bool is_word_codepoint(std::uint32_t cp);
bool is_numeric_sign(std::uint32_t cp);
bool is_field_separator(std::uint32_t cp);
bool is_clause_separator(std::uint32_t cp);
bool is_numeric_separator(std::uint32_t cp);
bool is_range_connector(std::uint32_t cp);
bool is_currency_symbol(std::uint32_t cp);
bool is_numeric_connector(std::uint32_t cp);
bool is_multiplicative_operator(std::uint32_t cp);
bool is_supported_numeric_separator(std::uint32_t cp);
bool is_lexical_numeric_boundary(std::uint32_t cp);
bool is_horizontal_space(std::uint32_t cp);
bool is_nonbreaking_space(std::uint32_t cp);
bool is_group_space(std::uint32_t cp);
bool is_context_space(std::uint32_t cp);
bool is_ascii_punctuation(std::uint32_t cp);
bool is_opening_delimiter(std::uint32_t cp);

} // namespace text

} // namespace tts_front::detail
