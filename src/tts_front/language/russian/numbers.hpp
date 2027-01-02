#pragma once

#include <string>
#include <string_view>

namespace tts_front::detail::russian {

enum class CardinalCase { Nominative, Accusative };

std::string number(long long value);
std::string feminine_number(long long value, CardinalCase form = CardinalCase::Nominative);
std::string number_for_token(std::string_view token,
                             long long value,
                             CardinalCase form = CardinalCase::Nominative);
std::string plural_form(long long value, const char* one, const char* few, const char* many);

} // namespace tts_front::detail::russian
