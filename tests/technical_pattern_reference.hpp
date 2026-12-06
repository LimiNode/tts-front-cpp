#pragma once

#include "tts_front/technical/patterns.hpp"

#include <array>
#include <regex>
#include <stdexcept>

namespace technical_reference {

using tts_front::detail::technical::Pattern;

struct Rule {
    Pattern kind;
    std::regex regex;
};

// Literal byte grammars from v0.2.7, 6e3b100737e36b48761f2ea85eabb7524b7e4d1c.
// Retained only as an independent bounded-input differential oracle (2026-12-04).
inline const std::array<Rule, 11>& rules() {
    static const std::array<Rule, 11> value{
        {{Pattern::Url, std::regex{R"(https?://[^\s]+)"}},
         {Pattern::Email, std::regex{R"([A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,})"}},
         {Pattern::Utf8Email,
          std::regex{R"(\b[A-Za-z][A-Za-z0-9.,_%+\-\x80-\xFF]*@[A-Za-z0-9.-]+\.[A-Za-z]{2,})"}},
         {Pattern::Ipv4, std::regex{R"(\b\d{1,3}(?:\.\d{1,3}){3}\b)"}},
         {Pattern::Version, std::regex{R"(\b[vV]\d+(?:\.\d+)+\b)"}},
         {Pattern::Http, std::regex{R"(\bHTTP/\d+(?:\.\d+)?\b)"}},
         {Pattern::Gpu, std::regex{R"(\b(?:RTX|CUDA|GPU|API)\s+\d+(?:\.\d+)?\b)"}},
         {Pattern::Cpp, std::regex{R"(C\+\+)"}},
         {Pattern::Csharp, std::regex{R"(C#)"}},
         {Pattern::Identifier,
          std::regex{R"((?:#[0-9]+)|(?:[A-Za-z][A-Za-z0-9+._$#-]*[-+$][A-Za-z0-9._$#-]+))"}},
         {Pattern::NumericPercent,
          std::regex{
              R"(((?:[vV]\d+(?:\.\d+)+|HTTP/\d+(?:\.\d+)?|C#\d+(?:\.\d+)?|(?:RTX|CUDA|GPU|API)\s+\d+(?:\.\d+)?|\d{1,3}(?:\.\d{1,3}){3}|#[0-9]+|[A-Za-z][A-Za-z0-9+._#-]*\$(?:[+-][ \t]*)?\d+|[A-Za-z][A-Za-z0-9+._$#-]*[-+$][ \t]*[A-Za-z0-9._$#-]+)))"}}}};
    return value;
}

inline const std::regex& regex(Pattern kind) {
    for (const auto& rule : rules())
        if (rule.kind == kind)
            return rule.regex;
    throw std::logic_error("Unknown reference pattern");
}

} // namespace technical_reference
