// Standalone differential probe. Build this same source against each checkout.
#include "tts_front/language.hpp"

#include <iostream>
#include <string>
#include <type_traits>

namespace {

using namespace tts_front::detail;

// Older trees take a byte view instead of a predecoded document.
template <class Scanner> auto malformed(Scanner scan, const Utf8Document& document) {
    if constexpr (std::is_invocable_v<Scanner, const Utf8Document&>)
        return scan(document);
    else
        return scan(document.bytes);
}

bool inspect(const std::string& input) {
    const Utf8Document document(input);
    if (!document.valid)
        return false;
    for (const auto* rules : {&english::mixed_language_rules(), &russian::mixed_language_rules()}) {
        for (const auto& matches :
             {rules->scan_candidates(input), malformed(rules->scan_malformed, document)}) {
            std::cout << '|';
            for (const auto& match : matches) {
                if (match.begin >= match.end || match.end > input.size() ||
                    match.value != input.substr(match.begin, match.end - match.begin))
                    return false;
                const auto spoken = rules->formatter(match.value);
                std::cout << match.begin << ':' << match.end << '=' << spoken.value_or("?") << ';';
            }
        }
    }
    std::cout << '\n';
    return true;
}

} // namespace

int main() {
    std::string hex;
    while (std::getline(std::cin, hex)) {
        if (hex.size() % 2 || hex.find_first_not_of("0123456789abcdef") != hex.npos)
            return 2;
        std::string input;
        for (std::size_t i = 0; i < hex.size(); i += 2)
            input += static_cast<char>(std::stoi(hex.substr(i, 2), nullptr, 16));
        if (!inspect(input))
            return 1;
    }
    return std::cin.eof() && std::cout ? 0 : 2;
}
