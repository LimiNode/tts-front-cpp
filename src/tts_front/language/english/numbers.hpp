#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace tts_front::detail::english {

std::string number(long long value);
std::string year(long long value);
std::string number_for_token(std::string_view token, long long value);
const char* ordinal_suffix(long long value);
std::string ordinal(long long value);
std::string digits(std::string_view value);
// For admitted units, only integral +/-1 takes the singular.
std::string measurement(std::string_view token,
                        long long value,
                        std::string_view fraction,
                        std::string_view unit);
// Unsigned dollar fields with zero, one or two fractional digits.
std::optional<std::string> dollar_amount(std::string_view token, std::string_view fraction);

} // namespace tts_front::detail::english
