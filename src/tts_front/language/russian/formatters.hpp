#pragma once

#include "tts_front/language/russian/numbers.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace tts_front::detail::russian {

enum class YearCase { Locative, Genitive, Accusative };

std::string genitive_number(long long value);
std::string ordinal_day(int day);
std::string ordinal_day_genitive(int day);
// Calendar-year ordinals. Locative and accusative are masculine to agree
// with "год"; the contextual formatters support years 1000 through 9999.
std::string year_ordinal(int value, YearCase grammatical_case);
std::string year_locative(int year);
std::string year_genitive(int year);
std::string year_accusative(int year);
std::string decimal(long long integer, std::string_view fraction);
std::string decimal_genitive(long long integer, std::string_view fraction);
// Admitted measurements use singular genitive for decimals and the
// ordinary one/few/many agreement for integers.
std::string measurement_unit(std::string_view unit, long long value, bool fractional);
// The scanner has already admitted a ruble amount with zero, one or two
// fractional digits. Only the local governor selects the grammatical case.
std::string ruble_amount(std::string_view integer_token,
                         long long integer,
                         std::string_view fraction,
                         CardinalCase form);

} // namespace tts_front::detail::russian
