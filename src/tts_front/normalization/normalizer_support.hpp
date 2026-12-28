#pragma once

#include "tts_front/core/mapped_text.hpp"
#include "tts_front/core/numeric_scanner.hpp"
#include "tts_front/normalization/admission.hpp"

#include <algorithm>
#include <iterator>
#include <optional>
#include <regex>
#include <utility>

namespace tts_front::detail {

// A pass only needs a codepoint index when it finds an unprotected match.
// The view and its index must not outlive the pass's immutable input.
class MatchDocument {
  public:
    explicit MatchDocument(const MappedText& input) : bytes(input.text) {}

    const Utf8Document& get() {
        if (!decoded)
            decoded.emplace(bytes);
        return *decoded;
    }

  private:
    std::string_view bytes;
    std::optional<Utf8Document> decoded;
};

struct Quantity {
    NumericLiteral number;
    std::size_t unit_begin;
    std::size_t unit_end;
    std::size_t end;

    std::string original(const std::string& input) const {
        return input.substr(number.begin, end - number.begin);
    }

    std::string unit(const std::string& input) const {
        return input.substr(unit_begin, unit_end - unit_begin);
    }

    std::string delimiter(const std::string& input) const {
        return input.substr(unit_end, end - unit_end);
    }
};

struct QuantityPattern {
    std::string_view separators;
    const std::regex& suffix;
    bool require_fraction = false;
};

// Suffixes capture a bounded unit followed by its consumed delimiter. No
// regex sees an unbounded magnitude or has to retry at its interior digits.
template <typename Visitor>
void scan_quantities(const std::string& input, QuantityPattern pattern, Visitor visit) {
    std::size_t cursor = 0;
    std::smatch suffix;
    while (const auto token = next_numeric_literal(input, cursor, pattern.separators)) {
        cursor = token->integer_end;
        if (pattern.require_fraction && !token->decimal())
            continue;
        const auto unit = skip_numeric_space(input, token->end);
        if (!std::regex_search(input.begin() + unit,
                               input.end(),
                               suffix,
                               pattern.suffix,
                               std::regex_constants::match_continuous))
            continue;
        cursor = unit + suffix.length();
        visit(Quantity{*token, unit, unit + suffix.length(1), cursor});
    }
}

template <typename Formatter>
MappedText replace_quantities(const MappedText& input, QuantityPattern pattern, Formatter format) {
    std::vector<SourceEdit> edits;
    scan_quantities(input.text, pattern, [&](const Quantity& match) {
        if (!overlaps_preserved_range(input, match.number.begin, match.end))
            edits.push_back({match.number.begin, match.end, format(match)});
    });
    return apply_source_edits(input, std::move(edits));
}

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
MappedText
replace_numeric_matches(const MappedText& input, const std::regex& pattern, Formatter formatter) {
    MatchDocument pass(input);
    return replace_matches(input, pattern, [&](const std::smatch& match, const MappedText& source) {
        const auto begin = static_cast<std::size_t>(match.position());
        const auto end = begin + static_cast<std::size_t>(match.length());
        const auto& document = pass.get();
        if (!document.valid ||
            !scan_admission(document, document.span_from_bytes(begin, end)).complete())
            return match.str();
        return formatter(match, source);
    });
}

template <typename Formatter>
MappedText
replace_percentages(const MappedText& input, std::string_view separators, Formatter format) {
    MatchDocument pass(input);
    std::vector<SourceEdit> edits;
    std::size_t cursor = 0;
    while (const auto token = next_numeric_literal(input.text, cursor, separators)) {
        const auto end = percent_end(input.text, token->end);
        cursor = end ? end : token->integer_end;
        if (!end || overlaps_preserved_range(input, token->begin, end))
            continue;
        const auto& document = pass.get();
        if (!document.valid)
            return input;
        const auto admission =
            scan_admission(document, document.span_from_bytes(token->begin, end));
        edits.push_back({token->begin,
                         end,
                         admission.complete()
                             ? format(*token, end)
                             : input.text.substr(token->begin, end - token->begin)});
    }
    return apply_source_edits(input, std::move(edits));
}

template <typename Formatter>
MappedText replace_generic_numbers(const MappedText& input, Formatter format) {
    MatchDocument pass(input);
    std::vector<SourceEdit> edits;
    std::size_t cursor = 0;
    while (const auto token = next_generic_number(input.text, cursor)) {
        const auto begin = token->offset;
        const auto match = begin == 0 ? 0 : begin - 1;
        cursor = begin + token->length;
        if (overlaps_preserved_range(input, match, cursor))
            continue;
        const auto& document = pass.get();
        if (!document.valid)
            return input;
        // The delimiter belongs to the source mapping, not the warning.
        const auto admission = scan_admission(document, document.span_from_bytes(match, cursor));
        auto replacement = admission.complete()
                               ? input.text.substr(match, begin - match) + format(document, *token)
                               : input.text.substr(match, cursor - match);
        edits.push_back({match, cursor, std::move(replacement)});
    }
    return apply_source_edits(input, std::move(edits));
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
