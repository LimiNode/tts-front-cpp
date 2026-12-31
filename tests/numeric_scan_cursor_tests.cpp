#include "tts_front/core.hpp"

#include <array>
#include <iostream>
#include <random>
#include <regex>
#include <string>
#include <string_view>

namespace {

using namespace tts_front::detail;

bool check_generic(const std::string& input) {
    // Frozen small-input reference only. Never feed an unbounded run to it.
    static const std::regex baseline{R"((^|[^A-Za-z0-9_,.:])(-?\d+)(?![0-9]*[.,:][0-9]))"};
    std::size_t next = 0;
    for (std::sregex_iterator it(input.begin(), input.end(), baseline), end; it != end; ++it) {
        const auto token = next_generic_number(input, next);
        if (!token || token->offset != static_cast<std::size_t>(it->position(2)) ||
            token->length != static_cast<std::size_t>(it->length(2)))
            return false;
        next = token->offset + token->length;
    }
    return !next_generic_number(input, next);
}

bool check_decimal_fields() {
    // Both endpoints of the first fractional field see the same overwide
    // owner. A later short field must not borrow it, even on a reverse query.
    const std::string input = "1234,12 345; 123,12 345; 2024,2 000/−4 001 руб.";
    const Utf8Document document(input);
    const DecimalGroupIndex fields(document);
    const auto second = input.find("123,") + 7;
    const auto last = input.find("000");
    if (fields.contains(4) || !fields.contains(5) || !fields.contains(8) ||
        fields.contains(second) || !fields.contains(last) ||
        fields.continuation_end(last) != last + 3 || fields.continuation_end(second) != second ||
        fields.continuation_end(7) != 11 || fields.continuation_end(8) != 11)
        return false;
    const Utf8Document sentence("Склад 2024. 2 kg. И ещё 1234,2 000");
    const DecimalGroupIndex local(sentence);
    if (local.contains(sentence.bytes.find("2 kg")) || !local.contains(sentence.bytes.find("000")))
        return false;
    const Utf8Document fractional("345,1234 567; 2 kg");
    const DecimalGroupIndex wide(fractional);
    if (!wide.contains(9) || wide.contains(14))
        return false;
    const Utf8Document adjacent("1234.5678:9 001; 2");
    const DecimalGroupIndex nested(adjacent);
    if (nested.continuation_end(12) != 15 || nested.continuation_end(9) != 9)
        return false;
    for (const auto* field : {"12:30", "22.05.2024", "20%", "100%", "100,5", "1234", "-100"}) {
        const auto text = std::string("1234,56 ") + field;
        const DecimalGroupIndex separate{Utf8Document(text)};
        if (separate.contains(8) || separate.continuation_end(7) != 7)
            return false;
    }
    const Utf8Document shielded("1234,56 100 kg; -1234,2 000 192.168.1.1");
    SourceRangeIndex units, barriers;
    units.insert({8, 6});
    barriers.insert({shielded.bytes.find("192"), 11});
    const DecimalGroupIndex indexed(shielded, units, barriers);
    const auto owner = indexed.compound({16, 21, 23});
    return !indexed.contains(8) && !indexed.compound({0, 4, 7}) && owner && owner->offset == 16 &&
           owner->length == 11;
}

bool check_groups() {
    for (const std::string_view input :
         {"12:30 100 000", "2,5 100 000", "1234,56+2,5+2,5 100 000"}) {
        const auto token = next_grouped_literal(input, 0, DigitGrouping::Space);
        if (!token || token->offset != input.find("100 000") || token->length != 7)
            return false;
    }
    if (next_grouped_literal("1234,345,234", 0, DigitGrouping::Comma))
        return false;
    static const std::regex commas{R"((^|[^0-9])(-?\d{1,3}(?:,\d{3})+(?:\.\d+)?))"};
    static const std::regex spaces{R"((^|[^0-9])(-?\d{1,3}(?:\s+\d{3})+)(?![0-9]))"};
    for (auto shape : {DigitGrouping::Space, DigitGrouping::Comma}) {
        const auto& pattern = shape == DigitGrouping::Space ? spaces : commas;
        const std::string separator = shape == DigitGrouping::Space ? "\r\n\t " : ",";
        for (const auto prefix : {"", "-", "x", "2-", "-+", "−", "\u202f", "9 001"}) {
            for (const auto head : {"1", "12", "123", "1234"}) {
                for (const auto tail : {"", "5", ".1", ",234", " 5678", ",1234", "-1 000"}) {
                    const auto input = std::string(prefix) + head + separator + "345" + tail;
                    std::size_t next = 0;
                    for (std::sregex_iterator it(input.begin(), input.end(), pattern), end;
                         it != end;
                         ++it) {
                        const auto begin = static_cast<std::size_t>(it->position(2));
                        // The frozen grammar can match inside an overwide comma
                        // chain. No continuation of that chain can own a group.
                        if (shape == DigitGrouping::Comma && begin > 1 && input[begin - 1] == ',' &&
                            input[begin - 2] >= '0' && input[begin - 2] <= '9')
                            continue;
                        const auto token = next_grouped_literal(input, next, shape);
                        if (!token || token->offset != begin ||
                            token->length != static_cast<std::size_t>(it->length(2))) {
                            std::cerr << "grouped literal mismatch: " << input << '\n';
                            return false;
                        }
                        next = token->offset + token->length;
                    }
                    if (next_grouped_literal(input, next, shape))
                        return false;
                }
            }
        }
        std::string input = "1";
        for (std::size_t i = 0; i < 25000; ++i)
            input += separator + "234";
        if (grouped_literal_end(input, 0, shape) != input.size())
            return false;
    }
    return true;
}

bool check_edges() {
    const auto match = [](std::string_view input, std::string_view token) {
        const Utf8Document document(input);
        const auto begin = input.find(token);
        return scan_admission(document, document.span_from_bytes(begin, begin + token.size()))
            .complete();
    };
    if (!match("1. 2 задачи", "2") || match("1.2 задачи", "2") || match("2/3", "2") ||
        match("2/3", "3") || match("A-1", "1") || match("1́", "1") || match("2кг", "2") ||
        !match("2кг", "2кг") || !match("№2,−2 000 ₽", "№2") ||
        !match("−2\u202f000 кг", "−2\u202f000"))
        return false;
    const Utf8Document currency("−$1,234");
    const auto amount = scan_admission(
        currency, currency.span_from_codepoints(1, 3), CandidateSurfaceKind::Currency);
    const auto full = scan_admission(
        currency, currency.span_from_codepoints(1, 7), CandidateSurfaceKind::Currency);
    const Utf8Document contextual("a/2 kg; 4");
    const auto connected = scan_admission(
        contextual, contextual.span_from_codepoints(2, 6), CandidateSurfaceKind::Contextual);
    const Utf8Document date("-01.01.2020");
    const auto calendar =
        scan_admission(date, date.span_from_codepoints(1, 11), CandidateSurfaceKind::Date);
    return amount.fragment && !amount.complete() && full.complete() && full.begin == 0 &&
           full.end == 7 && connected.fragment && connected.begin == 1 && connected.end == 6 &&
           calendar.begin == 0 && calendar.end == 11;
}

bool equal(const CandidateSurface& a, const CandidateSurface& b) {
    return a.kind == b.kind && a.begin == b.begin && a.core_end == b.core_end && a.end == b.end &&
           a.has_combining == b.has_combining && a.numeric.digits_begin == b.numeric.digits_begin &&
           a.numeric.digits_end == b.numeric.digits_end && a.numeric.end == b.numeric.end &&
           a.numeric.continuation_end == b.numeric.continuation_end &&
           a.numeric.sign == b.numeric.sign && a.numeric.exponent == b.numeric.exponent &&
           a.numeric.malformed_combining == b.numeric.malformed_combining;
}

bool check(const std::string& input) {
    if (input.size() < 512 && !check_generic(input)) {
        std::cerr << "generic match parity: " << input << '\n';
        return false;
    }
    const Utf8Document document(input);
    NumericScanCursor tokens(document);
    for (std::size_t point = 0; point <= document.points.size(); ++point) {
        for (const bool lexical : {false, true, false}) {
            if (scan_numeric_continuation_points(document, point, lexical) !=
                scan_numeric_continuation_points(document, point, lexical, &tokens)) {
                std::cerr << "numeric continuation parity: lexical=" << lexical
                          << " point=" << point << " input=" << input << '\n';
                return false;
            }
        }
    }
    for (const auto kind : {CandidateSurfaceKind::Numeric,
                            CandidateSurfaceKind::Percent,
                            CandidateSurfaceKind::Currency,
                            CandidateSurfaceKind::Unit,
                            CandidateSurfaceKind::Date,
                            CandidateSurfaceKind::Contextual,
                            CandidateSurfaceKind::Technical,
                            CandidateSurfaceKind::SignedColon}) {
        NumericScanCursor surfaces(document), continuations(document);
        for (std::size_t point = 0; point < document.points.size(); ++point) {
            if (!equal(scan_candidate_surface(document, point, kind),
                       scan_candidate_surface(document, point, kind, &surfaces)) ||
                scan_candidate_continuation(document, point, kind) !=
                    scan_candidate_continuation(document, point, kind, &continuations)) {
                std::cerr << "cursor parity: kind=" << static_cast<int>(kind) << " point=" << point
                          << " input=" << input << '\n';
                return false;
            }
        }
    }
    return true;
}

} // namespace

int main() {
    const std::string magnitude(100000, '7');
    const auto signed_integer = next_generic_number(" (-" + magnitude + ")", 0);
    if (!signed_integer || signed_integer->offset != 2 || signed_integer->length != 100001 ||
        next_generic_number(magnitude + ".1", 0))
        return 1;
    const auto decimal = magnitude + "." + magnitude + "\t%";
    const auto token = next_numeric_literal(decimal, 0, ".");
    if (!token || token->integer_end != magnitude.size() || !token->decimal() ||
        percent_end(decimal, token->end) != decimal.size() ||
        percent_end(magnitude, magnitude.size()) != 0)
        return 1;
    if (!check_edges() || !check_decimal_fields() || !check_groups()) {
        std::cerr << "numeric match or typed prefix admission failed\n";
        return 1;
    }
    const Utf8Document sample("aё́\u00a0\u202f\U0001f600");
    for (const auto& point : sample.points) {
        const auto previous = previous_codepoint(sample.bytes, point.offset + point.length);
        if (previous.offset != point.offset || previous.length != point.length ||
            previous.value != point.value)
            return 1;
        for (auto byte = point.offset + 1; byte < point.offset + point.length; ++byte)
            if (previous_codepoint(sample.bytes, byte).length != 0)
                return 1;
    }
    if (!sample.valid || previous_codepoint(sample.bytes, 0).length != 0 ||
        previous_codepoint("\xc0\x80", 2).length != 0)
        return 1;
    constexpr std::string_view alphabet = "1ex+-.% ";
    std::size_t count = 1, cases = 0;
    for (std::size_t length = 0; length <= 5; ++length) {
        for (std::size_t encoded = 0; encoded < count; ++encoded) {
            auto digits = encoded;
            std::string input(length, ' ');
            for (auto& byte : input) {
                byte = alphabet[digits % alphabet.size()];
                digits /= alphabet.size();
            }
            if (!check(input))
                return 1;
            ++cases;
        }
        count *= alphabet.size();
    }
    constexpr std::array<std::string_view, 20> chunks = {"1", "12", "e",  "E", "+", "-", "−",
                                                         ".", ",",  ":",  "#", "$", "%", "/",
                                                         " ", "\t", "кг", "́",  "x", "—"};
    std::mt19937 random(108109);
    for (std::size_t row = 0; row != 5000; ++row) {
        std::string input;
        const auto size = 1 + random() % 40;
        for (std::size_t point = 0; point != size; ++point)
            input += chunks[random() % chunks.size()];
        if (!check(input))
            return 1;
        ++cases;
    }
    for (const auto tail : {"",
                            "́",
                            "́ слово",
                            " кѓ",
                            " кѓа",
                            " /4; 5",
                            ". — конец",
                            " 1 1 1 1",
                            " 12кг 34",
                            " /abć5",
                            " %123",
                            " /42. Next 4",
                            " /",
                            " %",
                            " / 1",
                            " % 2"}) {
        std::string input;
        for (std::size_t point = 0; point != 50; ++point)
            input += "1e+x1e+2x1x+";
        if (!check(input + tail))
            return 1;
        ++cases;
    }
    std::cout << "cursor parity: " << cases << " inputs, eight kinds, every codepoint\n";
    return 0;
}
