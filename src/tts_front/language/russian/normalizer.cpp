#include "tts_front/core/numeric_scanner.hpp"
#include "tts_front/core/text/codepoint_classification.hpp"
#include "tts_front/core/utf8.hpp"
#include "tts_front/core/utf8_document.hpp"
#include "tts_front/language/russian.hpp"
#include "tts_front/language/russian/admission.hpp"
#include "tts_front/language/russian/formatters.hpp"
#include "tts_front/language/russian/numbers.hpp"
#include "tts_front/language/russian/patterns.hpp"
#include "tts_front/normalization/normalizer_support.hpp"
#include "tts_front/technical/admission.hpp"

#include <algorithm>
#include <cstdlib>
#include <initializer_list>
#include <regex>
#include <string>
#include <string_view>

namespace tts_front::detail::russian {
namespace {

enum class PrefixMatch { Literal, Folded, StandaloneFolded };

bool has_contextual_prefix(const MappedText& source,
                           const std::size_t position,
                           const std::initializer_list<std::string_view> suffixes,
                           const PrefixMatch mode = PrefixMatch::Literal) {
    const auto& text = source.text;
    auto end = position;
    while (end > 0) {
        const auto previous = previous_codepoint(text, end);
        if (!text::is_context_space(previous.value))
            break;
        end = previous.offset;
    }
    const auto has_suffix = [&](const std::string_view suffix) {
        auto boundary = end;
        if (mode != PrefixMatch::Literal) {
            // Match only the governor, not a whole prefix; stress stays in the source.
            const auto lower = [](const std::uint32_t value) {
                return value >= 0x0410 && value <= 0x042f ? value + 0x20 : value;
            };
            for (auto index = suffix.size(); index > 0;) {
                const auto expected = previous_codepoint(suffix, index);
                auto actual = previous_codepoint(text, boundary);
                while (actual.value == 0x0301) {
                    boundary = actual.offset;
                    actual = previous_codepoint(text, boundary);
                }
                if (lower(actual.value) != expected.value)
                    return false;
                boundary = actual.offset;
                index = expected.offset;
            }
        } else {
            if (end < suffix.size() ||
                text.compare(end - suffix.size(), suffix.size(), suffix) != 0)
                return false;
            boundary -= suffix.size();
        }
        if (boundary > 0 && text[boundary - 1] == '\x02') {
            const auto marker = source.run_at(boundary - 1);
            if (marker != source.runs.end() && marker->output_end == boundary &&
                !marker->direct_copy && marker->source.length != 0)
                return false;
        }
        auto previous = previous_codepoint(text, boundary);
        while (text::is_combining_mark(previous.value))
            previous = previous_codepoint(text, previous.offset);
        if (mode == PrefixMatch::StandaloneFolded &&
            (end == position || previous.value == '-' || text::is_range_connector(previous.value)))
            return false;
        return !text::is_lexical_numeric_boundary(previous.value);
    };
    return std::any_of(suffixes.begin(), suffixes.end(), has_suffix);
}

bool has_genitive_prefix(const MappedText& source, const std::size_t position) {
    return has_contextual_prefix(source, position, {"после", "После", "из", "Из"});
}

std::size_t unsupported_genitive_end(const Utf8Document& document, const std::size_t begin) {
    const auto point = codepoint_index_at_or_after(document, begin);
    if (!document.valid || point >= document.points.size())
        return 0;
    const auto candidate = scan_candidate_surface(document, point, CandidateSurfaceKind::Numeric);
    if (!candidate.valid())
        return 0;

    const auto combining = scan_combining_suffix(
        document, scan_candidate_surface(document, point, CandidateSurfaceKind::Contextual));
    if (combining)
        return combining->offset + combining->length;

    const auto special =
        russian::classify_genitive_surface(document, point, candidate.has_combining);
    const auto special_end = special.end;
    auto end = candidate.end;
    if (special_end > 0)
        end = std::max(end, codepoint_index_at_or_after(document, special_end));
    auto admission = candidate;
    admission.end = end;
    const auto full_end = scan_admission(document, admission, special.kind).end;

    bool has_cyrillic_suffix = false;
    bool has_foreign_suffix = false;
    for (auto suffix = candidate.numeric.end; suffix < candidate.end; ++suffix) {
        const auto value = document.points[suffix].value;
        if (text::is_horizontal_space(value) || text::is_combining_mark(value))
            continue;
        if (text::is_cyrillic(value))
            has_cyrillic_suffix = true;
        else
            has_foreign_suffix = true;
    }
    if (!candidate.numeric.malformed_combining && special_end == 0 && full_end == candidate.end &&
        has_cyrillic_suffix && !has_foreign_suffix)
        return 0;

    if (special_end == 0 && full_end == candidate.numeric.end &&
        candidate.end == candidate.numeric.end)
        return 0;
    return full_end > point ? document.span_from_codepoints(point, full_end).byte_end : 0;
}

MappedText replace_ruble_amounts(const MappedText& input, bool fractional, WarningSink& warnings) {
    std::vector<SourceEdit> edits;
    MatchDocument pass(input);
    std::size_t cursor = 0;
    while (const auto token = next_numeric_literal(input.text, cursor, fractional ? "," : "")) {
        cursor = token->integer_end;
        if (fractional && !token->decimal())
            continue;
        const auto suffix =
            scan_ruble_suffix(input.text, skip_numeric_space(input.text, token->end));
        if (!suffix || !suffix->core_end)
            continue;
        cursor = suffix->edit_end;
        if (overlaps_preserved_range(input, token->begin, suffix->edit_end) ||
            has_genitive_prefix(input, token->begin))
            continue;

        const auto& document = pass.get();
        if (!document.valid ||
            !scan_admission(document, document.span_from_bytes(token->begin, suffix->core_end))
                 .complete())
            continue;
        const auto integer_token = token->integer(input.text);
        const auto fraction = token->fraction(input.text);
        long long value = 0;
        if (!try_parse_long(integer_token, value) || fraction.size() > 2) {
            warnings.add(WarningCode::UnresolvedNumber,
                         fractional ? "Unable to parse Russian decimal currency"
                                    : "Unable to parse Russian currency",
                         input.source_range(token->begin, suffix->edit_end));
            continue;
        }
        edits.push_back(
            {token->begin,
             suffix->edit_end,
             ruble_amount(integer_token, value, fraction, price_case(input, token->begin))});
    }
    return apply_source_edits(input, std::move(edits));
}

struct GovernedNumber {
    std::size_t prefix;
    NumericLiteral number;
};

std::vector<GovernedNumber> governed_numbers(const std::string& input,
                                             const std::regex& governor,
                                             std::string_view separators) {
    std::vector<GovernedNumber> matches;
    for (std::sregex_iterator it(input.begin(), input.end(), governor), end; it != end; ++it) {
        const auto prefix = static_cast<std::size_t>(it->position());
        const auto space = prefix + it->length();
        const auto begin = skip_numeric_space(input, space);
        if (space == begin || begin >= input.size())
            continue;
        const auto digits = begin + (input[begin] == '-' ? 1 : 0);
        if (digits >= input.size() || !text::is_digit(input[digits]))
            continue;
        matches.push_back({prefix, *next_numeric_literal(input, begin, separators)});
    }
    return matches;
}

bool genitive_requires_noun_gender(const long long value) {
    const auto absolute = std::llabs(value);
    return absolute == 1 || (absolute % 10 == 1 && absolute % 100 != 11);
}

bool unsupported_genitive_value(const long long value) {
    return genitive_requires_noun_gender(value) || std::llabs(value) > 999;
}

constexpr auto grouped_genitive_message = "Unable to inflect compound genitive";

bool unsupported_genitive_group(std::string_view compact) {
    long long value = 0;
    return !try_parse_long(compact, value) || unsupported_genitive_value(value);
}

std::string
number_or_original(const std::string& token, WarningSink& warnings, SourceRange source) {
    long long value = 0;
    if (!try_parse_long(token, value)) {
        warnings.add(WarningCode::UnresolvedNumber, "Unable to parse number", source);
        return token;
    }
    return number_for_token(token, value);
}

bool try_parse_context_year(const std::string& token, long long& year) {
    return token.size() == 4 &&
           std::all_of(token.begin(),
                       token.end(),
                       [](const unsigned char byte) { return byte >= '0' && byte <= '9'; }) &&
           try_parse_long(token, year) && year >= 1000 && year <= 9999;
}

enum class YearForm { Locative, Accusative, Range };

struct ContextYear {
    YearForm form;
    std::size_t begin;
    std::size_t year;
    std::size_t year_end;
    std::size_t second;
    std::size_t end;
    bool attached;
};

std::vector<ContextYear> context_years(const std::string& input) {
    std::vector<ContextYear> matches;
    const auto year_end = [&](std::size_t begin) -> std::size_t {
        std::smatch year;
        if (!std::regex_search(input.begin() + begin,
                               input.end(),
                               year,
                               patterns().signed_year,
                               std::regex_constants::match_continuous))
            return begin;
        return begin + year.length();
    };
    for (std::sregex_iterator it(input.begin(), input.end(), patterns().year_governor), end;
         it != end;
         ++it) {
        const auto begin = static_cast<std::size_t>(it->position());
        const auto space = begin + it->length();
        const auto first = skip_numeric_space(input, space);
        if (first == space)
            continue;
        const auto first_end = year_end(first);
        if (first == first_end)
            continue;
        const auto governor = it->str();
        const auto form = governor == "В" || governor == "в"   ? YearForm::Locative
                          : governor == "С" || governor == "с" ? YearForm::Range
                                                               : YearForm::Accusative;
        auto noun = skip_numeric_space(input, first_end);
        const bool attached = noun == first_end;
        std::size_t second = 0;
        if (form == YearForm::Range) {
            constexpr std::string_view to = "по";
            if (attached || input.compare(noun, to.size(), to) != 0)
                continue;
            const auto after_to = noun + to.size();
            second = skip_numeric_space(input, after_to);
            if (second == after_to)
                continue;
            const auto second_end = year_end(second);
            if (second_end == second)
                continue;
            noun = skip_numeric_space(input, second_end);
            if (noun == second_end)
                continue;
        }
        const std::string_view word = form == YearForm::Locative && !attached ? "году" : "год";
        if (input.compare(noun, word.size(), word) != 0)
            continue;
        auto finish = noun + word.size();
        if (attached && form == YearForm::Locative) {
            for (const std::string_view ending : {"у", "а"}) {
                if (input.compare(finish, ending.size(), ending) == 0) {
                    finish += ending.size();
                    break;
                }
            }
        }
        matches.push_back({form, begin, first, first_end, second, finish, attached});
    }
    return matches;
}

void collect_leading_zero_years(const MappedText& text,
                                const Utf8Document& document,
                                const std::vector<SourceRange>& technical_ranges,
                                const std::vector<ContextYear>& years,
                                SourceRangeIndex& rejected) {
    const auto overlaps_technical = [&](std::size_t begin, std::size_t end) {
        const auto first = std::lower_bound(technical_ranges.begin(),
                                            technical_ranges.end(),
                                            begin,
                                            [](SourceRange range, std::size_t offset) {
                                                return range.offset + range.length <= offset;
                                            });
        return first != technical_ranges.end() && first->offset < end;
    };
    for (const auto& range : years) {
        if (range.form != YearForm::Range ||
            (text.text[range.year] != '0' && text.text[range.second] != '0') ||
            overlaps_technical(range.year, range.end) ||
            overlaps_preserved_range(text, range.year, range.end))
            continue;
        rejected.insert({range.year, range.end - range.year});
    }
    std::optional<AdmissionCursor> cursor;
    for (std::size_t point = 0; point < document.points.size(); ++point) {
        if (!is_numeric_surface_start(document, point))
            continue;

        const auto prefix = scan_numeric_prefix(document, point);
        if (prefix.digits_end - prefix.digits_begin != 4 ||
            document.points[prefix.digits_begin].value != '0')
            continue;

        if (!cursor)
            cursor.emplace(document);
        const auto candidate =
            scan_candidate_surface(document, point, CandidateSurfaceKind::Contextual, &*cursor);
        auto admission_candidate = candidate;
        admission_candidate.core_end = candidate.numeric.end;
        admission_candidate.end = candidate.numeric.end;
        const auto admission = scan_admission(
            document, admission_candidate, CandidateSurfaceKind::Contextual, &*cursor);
        const auto end = std::max(candidate.numeric.end, admission.end);
        if (end <= point)
            continue;
        const auto byte_end = document.span_from_codepoints(0, end).byte_end;
        const auto begin = document.points[point].offset;
        if (overlaps_technical(begin, byte_end))
            continue;
        if (overlaps_preserved_range(text, begin, byte_end))
            continue;
        rejected.insert({begin, byte_end - begin});
    }
}

std::vector<SourceRange>
collect_typed_continuations(const MappedText& text,
                            const Utf8Document& document,
                            const std::vector<SourceRange>& technical_ranges,
                            const std::vector<ContextYear>& years,
                            WarningSink& warnings,
                            TypedCandidates& candidates) {
    auto& rejected = candidates.rejected;
    std::vector<SourceRange> dotted_measurements;
    const auto protect_core = [&](const std::size_t begin,
                                  const std::size_t core_end,
                                  const CandidateSurfaceKind kind,
                                  const bool preserve_core = false,
                                  AdmissionCursor* cursor = nullptr) {
        // Typed matchers already own the left edge (including the year
        // governor's whitespace). Only the continuation remains unclassified.
        // The standalone mixed-core prefix test is not a second admission.
        const auto core = document.span_from_bytes(begin, core_end);
        const auto admission = scan_admission(document, core.codepoint_end, kind, cursor);
        const auto span = document.span_from_codepoints(core.codepoint_begin, admission.end);
        const SourceRange range{span.byte_begin, span.byte_end - span.byte_begin};
        if (preserve_core || !admission.complete())
            rejected.insert(range);
        else if (kind == CandidateSurfaceKind::Unit || kind == CandidateSurfaceKind::Currency) {
            candidates.typed_cores.insert(range);
            if (kind == CandidateSurfaceKind::Unit &&
                !has_left_numeric_field(document, core.codepoint_begin) &&
                document.bytes.substr(begin, core_end - begin).find('.') !=
                    std::string_view::npos) {
                const auto start = numeric_sign_begin(document, core.codepoint_begin);
                const auto dotted = document.span_from_codepoints(start, admission.end);
                dotted_measurements.push_back(
                    {dotted.byte_begin, dotted.byte_end - dotted.byte_begin});
            }
        }
    };
    const auto protect_typed = [&](const std::vector<SourceRange>& ranges,
                                   CandidateSurfaceKind kind) {
        if (ranges.empty())
            return;
        AdmissionCursor cursor(document);
        for (const auto& range : ranges)
            protect_core(range.offset, range.offset + range.length, kind, false, &cursor);
    };
    protect_typed(scan_admission_measurements(document, true), CandidateSurfaceKind::Unit);
    protect_typed(scan_admission_currencies(document), CandidateSurfaceKind::Currency);
    // The governor already owns the left edge. Attached nouns and year ranges
    // are unsupported; admission still expands continuations of their cores.
    for (const auto& year : years)
        protect_core(year.year,
                     year.end,
                     CandidateSurfaceKind::Contextual,
                     year.attached || year.form == YearForm::Range);

    auto technical = technical_ranges.begin();
    SourceRangeIndex complete;
    SourceRangeIndex shields;
    const auto currency =
        scan_unsupported_currency(document, candidates.prior_owners, &complete, &shields);
    for (const auto& shield : shields)
        warnings.preserve(text.source_range(shield.offset, shield.offset + shield.length));
    for (const auto& range : currency) {
        const auto end = range.offset + range.length;
        while (technical != technical_ranges.end() &&
               technical->offset + technical->length <= range.offset)
            ++technical;
        // A technical token alone must not produce a currency warning. If a
        // rejected typed surface already owns the same continuation, preserve
        // the complete compound instead of shielding part of it from admission.
        const auto refusal = complete.first_overlap(range);
        const bool covered = technical != technical_ranges.end() &&
                             technical->offset <= range.offset &&
                             (!refusal || refusal->offset + refusal->length <=
                                              technical->offset + technical->length);
        if (covered && !rejected.overlaps(range))
            warnings.preserve(text.source_range(range.offset, end));
        else if (refusal)
            candidates.reject_complete(range);
        else
            rejected.insert(range);
    }
    return dotted_measurements;
}

enum class NounGender { Masculine, Feminine, Neuter };

struct BoundedNoun {
    NounGender gender;
    std::string_view one;
    std::string_view few;
    std::string_view many;
    bool require_matching_source_form;
    bool legacy_surface_policy;
};

// Product-authored paradigms; provenance and compatibility boundaries are
// recorded in docs/russian-noun-catalog-behavior.md. No suffix inference.
constexpr BoundedNoun kBoundedNouns[] = {
    {NounGender::Feminine, "книга", "книги", "книг", true, true},
    {NounGender::Feminine, "ошибка", "ошибки", "ошибок", false, true},
    {NounGender::Feminine, "задача", "задачи", "задач", true, false},
    {NounGender::Feminine, "машина", "машины", "машин", true, false},
    {NounGender::Feminine, "команда", "команды", "команд", true, false},
    {NounGender::Feminine, "строка", "строки", "строк", true, false},
    {NounGender::Masculine, "стол", "стола", "столов", true, false},
    {NounGender::Masculine, "дом", "дома", "домов", true, false},
    {NounGender::Masculine, "файл", "файла", "файлов", true, false},
    {NounGender::Masculine, "сервер", "сервера", "серверов", true, false},
    {NounGender::Neuter, "окно", "окна", "окон", true, false},
    {NounGender::Neuter, "слово", "слова", "слов", true, false},
    {NounGender::Neuter, "место", "места", "мест", true, false},
    {NounGender::Neuter, "сообщение", "сообщения", "сообщений", true, false},
};

const BoundedNoun* bounded_noun(const std::string_view noun) {
    for (const auto& entry : kBoundedNouns)
        if (noun == entry.one || noun == entry.few || noun == entry.many)
            return &entry;
    return nullptr;
}

bool has_legacy_noun_prefix(const std::string_view noun) {
    for (const auto& entry : kBoundedNouns) {
        if (!entry.legacy_surface_policy)
            continue;
        for (const auto form : {entry.one, entry.few, entry.many})
            if (noun.size() > form.size() && noun.substr(0, form.size()) == form)
                return true;
    }
    return false;
}

bool has_noun_case_governor(const MappedText& text, const std::size_t begin) {
    return has_contextual_prefix(text, begin, {"до", "из", "после", "за"}, PrefixMatch::Folded);
}

std::string noun_number(const long long value, const NounGender gender) {
    if (gender == NounGender::Feminine)
        return feminine_number(value);
    auto result = number(value);
    const auto absolute = std::llabs(value);
    if (gender == NounGender::Neuter && absolute % 10 == 1 && absolute % 100 != 11) {
        const std::string_view ending = "один";
        if (result.size() >= ending.size() &&
            result.compare(result.size() - ending.size(), ending.size(), ending) == 0)
            result.replace(result.size() - ending.size(), ending.size(), "одно");
    }
    return result;
}

bool preserve_adjacent_protected_continuation(MappedText& text,
                                              const std::size_t begin,
                                              const std::size_t marker_begin,
                                              WarningSink& warnings) {
    if (marker_begin >= text.text.size() ||
        static_cast<unsigned char>(text.text[marker_begin]) != 0x01)
        return false;
    const auto candidate_source = text.source_range(begin, marker_begin);
    const auto run = text.run_at(marker_begin);
    if (run == text.runs.end() || run->output_begin != marker_begin || run->direct_copy ||
        run->source.length == 0 ||
        run->source.offset != candidate_source.offset + candidate_source.length)
        return false;
    const auto protected_end = run->source.offset + run->source.length;
    warnings.replace_warning(
        WarningCode::UnresolvedNumber,
        run->source,
        "Unable to inflect a protected noun continuation",
        SourceRange{candidate_source.offset, protected_end - candidate_source.offset});
    return true;
}

struct NounSuffix {
    std::string_view word;
    bool attached = false;
    bool marked_prefix = false;
};

NounSuffix noun_suffix(const Utf8Document& document, const CandidateSurface& candidate) {
    auto begin = candidate.numeric.end;
    while (begin < candidate.end && text::is_combining_mark(document.points[begin].value))
        ++begin;
    const bool marked = begin != candidate.numeric.end;
    while (begin < candidate.end && text::is_horizontal_space(document.points[begin].value))
        ++begin;
    if (begin >= candidate.end)
        return {};
    const auto span = document.span_from_codepoints(begin, candidate.end);
    return {document.bytes.substr(span.byte_begin, span.byte_end - span.byte_begin),
            begin == candidate.numeric.end,
            marked};
}

void normalize_bounded_nouns(MappedText& text,
                             WarningSink& warnings,
                             ProtectedSpans& protected_spans) {
    const Utf8Document document(text.text);
    if (!document.valid)
        return;

    // Restore once for admission only; edits still target the shielded text.
    const auto cardinal_sources =
        build_cardinal_source_index(technical::restore(text, protected_spans));
    std::vector<SourceEdit> edits;
    NumericScanCursor cursor(document);
    for (std::size_t point = 0; point < document.points.size(); ++point) {
        if (!is_numeric_surface_start(document, point))
            continue;

        const auto begin = document.points[point].offset;
        if (!has_context_boundary(text.text, begin) ||
            overlaps_preserved_range(text, begin, begin + 1))
            continue;

        const auto candidate =
            scan_candidate_surface(document, point, CandidateSurfaceKind::Contextual, &cursor);
        if (!candidate.valid() || candidate.numeric.exponent != ExponentState::None)
            continue;
        const auto candidate_point = point;
        point = std::max(point, candidate.end == 0 ? point : candidate.end - 1);
        if (preserve_adjacent_protected_continuation(
                text, begin, scan_protected_connector_end(document, candidate.end), warnings))
            continue;

        const auto suffix = noun_suffix(document, candidate);
        const auto noun = suffix.word;
        if (noun.empty())
            continue;
        // The scanner supplies the whole lexical run, including combining
        // marks. New entries never match a prefix such as дом in домашних.
        const auto* agreement = bounded_noun(noun);
        const auto has_known_prefix = has_legacy_noun_prefix(noun);
        const auto admission =
            scan_admission(document, candidate, CandidateSurfaceKind::Contextual);
        const auto full_end_point = admission.end;
        const auto full_span = document.span_from_codepoints(candidate_point, full_end_point);
        const bool independent_punctuation = admission.outcome == AdmissionOutcome::Punctuated;
        const auto preserve = [&](const std::size_t end_point) {
            // New entries change admitted cardinal text only. Unsupported
            // surfaces keep the existing generic path and its diagnostics.
            if (agreement && !agreement->legacy_surface_policy)
                return;
            const auto span = document.span_from_codepoints(candidate_point, end_point);
            add_protected_candidate(text,
                                    NumericCandidate{SourceSpan{begin, span.byte_end},
                                                     NumericCandidateKind::Numeric,
                                                     true},
                                    warnings,
                                    protected_spans,
                                    edits);
        };

        if (agreement == nullptr) {
            if (has_known_prefix)
                preserve(independent_punctuation ? candidate.end : full_end_point);
            continue;
        }
        if (!agreement->legacy_surface_policy &&
            (!is_independent_cardinal_candidate(document, candidate) ||
             !cardinal_sources.contains(text.source_range(
                 begin,
                 document.span_from_codepoints(candidate_point, candidate.numeric.end).byte_end)) ||
             has_noun_case_governor(text, begin) ||
             scan_currency_prefix_begin(document, candidate_point) != candidate_point))
            continue;
        if (full_end_point > candidate.end && !independent_punctuation) {
            preserve(full_end_point);
            continue;
        }
        if (candidate.numeric.sign == NumericSign::Plus ||
            candidate.numeric.sign == NumericSign::UnicodeMinus || suffix.attached ||
            suffix.marked_prefix) {
            preserve(independent_punctuation ? candidate.end : full_end_point);
            continue;
        }

        const auto number_span =
            document.span_from_codepoints(candidate_point, candidate.numeric.end);
        const auto token = std::string_view(text.text).substr(
            number_span.byte_begin, number_span.byte_end - number_span.byte_begin);
        long long number_value = 0;
        if (!try_parse_long(token, number_value)) {
            preserve(independent_punctuation ? candidate.end : full_end_point);
            continue;
        }
        const auto selected_form = plural_form(
            number_value, agreement->one.data(), agreement->few.data(), agreement->many.data());
        if (agreement->require_matching_source_form && noun != selected_form)
            continue;
        const auto numeral = number_value == 0 && !agreement->legacy_surface_policy
                                 ? number_for_token(token, number_value)
                                 : noun_number(number_value, agreement->gender);
        const auto replacement = numeral + " " + selected_form;
        const auto replacement_end =
            independent_punctuation
                ? document.span_from_codepoints(candidate_point, candidate.end).byte_end
                : full_span.byte_end;
        edits.push_back({begin, replacement_end, replacement});
    }
    text = apply_source_edits(text, std::move(edits));
}

} // namespace

CardinalCase price_case(const MappedText& context, const std::size_t begin) {
    return has_contextual_prefix(context, begin, {"за"}, PrefixMatch::StandaloneFolded)
               ? CardinalCase::Accusative
               : CardinalCase::Nominative;
}

std::optional<std::string> bounded_noun_number(const std::string_view token,
                                               const std::string_view noun,
                                               const MappedText& context,
                                               const std::size_t begin) {
    const auto* entry = bounded_noun(noun);
    long long value = 0;
    if (!entry || !try_parse_long(token, value) || has_noun_case_governor(context, begin))
        return std::nullopt;
    // Mixed local-number formatting only changes the numeral. Legacy noun
    // repair remains in normalize(), where the complete phrase can be edited.
    if (noun != plural_form(value, entry->one.data(), entry->few.data(), entry->many.data()))
        return std::nullopt;
    return value == 0 ? number_for_token(token, value) : noun_number(value, entry->gender);
}

std::vector<SourceRange>
collect_typed_rejections(const MappedText& text,
                         TypedCandidates& candidates,
                         WarningSink& warnings,
                         const std::vector<SourceRange>& technical_ranges) {
    const auto& document = candidates.document;
    // Admit dotted dates before the generic numeric and technical passes.  A
    // supported date core followed by a connector or lexical tail is one
    // unsupported candidate and must not be split before date formatting.
    if (std::regex_search(text.text, russian::patterns().date)) {
        for (std::sregex_iterator it(text.text.begin(), text.text.end(), russian::patterns().date),
             end;
             it != end;
             ++it) {
            long long day = 0, month = 0, year = 0;
            const bool valid =
                try_parse_long((*it)[1].str(), day) && try_parse_long((*it)[2].str(), month) &&
                try_parse_long((*it)[3].str(), year) &&
                valid_date(static_cast<int>(day), static_cast<int>(month), static_cast<int>(year));
            const auto match_begin = static_cast<std::size_t>(it->position());
            const auto match_end = match_begin + static_cast<std::size_t>(it->length());
            const auto core = document.span_from_bytes(match_begin, match_end);
            const auto admission = scan_admission(document, core, CandidateSurfaceKind::Date);
            if (valid && admission.begin == core.codepoint_begin && admission.complete())
                continue;
            const auto span = document.span_from_codepoints(admission.begin, admission.end);
            candidates.rejected.insert({span.byte_begin, span.byte_end - span.byte_begin});
        }
    }
    auto years = context_years(text.text);
    years.erase(std::remove_if(years.begin(),
                               years.end(),
                               [&](const ContextYear& year) {
                                   return !has_context_boundary(text.text, year.begin);
                               }),
                years.end());
    collect_leading_zero_years(text, document, technical_ranges, years, candidates.rejected);
    return collect_typed_continuations(
        text, document, technical_ranges, years, warnings, candidates);
}

SourceRangeIndex collect_compound_rejections(const MappedText& text,
                                             TypedCandidates& candidates,
                                             const std::vector<SourceRange>& dotted_measurements,
                                             NumericOwnership& ownership) {
    const auto& document = candidates.document;
    SourceRangeIndex competing;
    for (const auto& core : candidates.typed_cores) {
        competing.insert(core);
        ownership.fields.insert(text.source_range(core.offset, core.offset + core.length));
    }
    for (const auto& edit : candidates.replacements)
        competing.insert({edit.begin, edit.end - edit.begin});
    for (const auto& group : candidates.groups)
        competing.insert(group);
    AdmissionCursor admission_cursor(document);
    for (std::size_t point = 0; point < document.points.size(); ++point) {
        if (!is_numeric_surface_start(document, point))
            continue;
        const auto core = scan_candidate_surface(
            document, point, CandidateSurfaceKind::Contextual, &admission_cursor);
        if (const auto marked = scan_combining_suffix(document, core, true, &admission_cursor)) {
            const auto end = marked->offset + marked->length;
            if (!overlaps_preserved_range(text, marked->offset, end)) {
                candidates.reject_marked(*marked);
                point = codepoint_index_at_or_after(document, end) - 1;
            }
            continue;
        }
        const auto begin = document.points[point].offset;
        if (!core.valid() || core.numeric.exponent != ExponentState::None ||
            !has_context_boundary(text.text, begin))
            continue;
        const auto noun = noun_suffix(document, core).word;
        if (noun.empty())
            continue;
        const auto* agreement = bounded_noun(noun);
        if (agreement ? !agreement->legacy_surface_policy : !has_legacy_noun_prefix(noun))
            continue;
        const auto admission =
            scan_admission(document, core, CandidateSurfaceKind::Contextual, &admission_cursor);
        const bool compound =
            admission.extended() && admission.outcome != AdmissionOutcome::Punctuated;
        if (agreement && !compound)
            continue;
        const auto end =
            document.span_from_codepoints(point, compound ? admission.end : core.end).byte_end;
        if (agreement && !competing.overlaps({begin, end - begin}) &&
            !candidates.rejected.overlaps({begin, end - begin}))
            continue;
        if (!overlaps_preserved_range(text, begin, end))
            candidates.rejected.insert({begin, end - begin});
    }
    SourceRangeIndex deferred_groups;
    for (const auto& match : governed_numbers(text.text, patterns().genitive_governor, ".,")) {
        const auto begin = match.number.begin;
        if (!has_genitive_prefix(text, begin))
            continue;
        const auto digits = begin + (text.text[begin] == '-');
        const auto group = grouped_literal_end(text.text, digits, DigitGrouping::Space);
        // A fragment has no final magnitude yet. Keep only the head: a
        // shielded neighbor may expose a shorter group with the same origin.
        if (group && !scan_admission(document, document.span_from_bytes(begin, group)).complete()) {
            deferred_groups.insert(text.source_range(begin, match.number.integer_end));
            continue;
        }
        // The last triple has the same suffix and endpoint as the compact number.
        const auto end = unsupported_genitive_end(document, group ? group - 3 : begin);
        if (end > begin)
            candidates.reject_local({begin, end - begin},
                                    "Unable to inflect a compound numeric surface");
        else if (group && unsupported_genitive_group(compact_group(
                              document.bytes.substr(begin, group - begin), DigitGrouping::Space)))
            candidates.reject_local({begin, group - begin}, grouped_genitive_message);
    }
    std::size_t cursor = 0;
    while (const auto token = next_numeric_literal(text.text, cursor, ",")) {
        cursor = token->end;
        const auto compound = candidates.decimals.compound(*token);
        if (compound && !candidates.grouping_barriers.overlaps(
                            {token->begin, token->integer_end - token->begin}))
            candidates.reject_local(*compound, "Unable to parse Russian decimal");
    }
    // Let a joined structural owner include the unreadable unit before either
    // range is emitted. A complete mixed reading remains opaque in that pass.
    for (const auto& range : dotted_measurements) {
        if (candidates.grouping_barriers.overlaps(range))
            continue;
        const auto start = codepoint_index_at_or_after(document, range.offset);
        if (candidates.rejected.overlaps(range) || candidates.has_proposed_edit(range) ||
            has_opaque_left_numeric_connector(document, start) ||
            scan_currency_prefix_begin(document, start) != start)
            candidates.reject_local(range, "Unable to parse Russian measurement");
        else
            ownership.pending_measurements.insert(
                text.source_range(range.offset, range.offset + range.length));
    }
    return deferred_groups;
}

MappedText normalize(MappedText text,
                     WarningSink& warnings,
                     ProtectedSpans protected_spans,
                     const SourceRangeIndex& deferred_groups,
                     const NumericOwnership& ownership) {
    text = technical::protect_numeric_candidates(
        std::move(text), warnings, protected_spans, &ownership.fields);
    text = technical::protect(std::move(text), protected_spans);
    text = protect_malformed_numeric_candidates(
        std::move(text), warnings, protected_spans, admission_rules(), &ownership);
    std::vector<SourceRange> pending_genitives;
    {
        const Utf8Document document(text.text);
        auto edits = grouped_number_edits(text, document, DigitGrouping::Space);
        NumericScanCursor cursor(document);
        edits.erase(std::remove_if(
                        edits.begin(),
                        edits.end(),
                        [&](const SourceEdit& edit) {
                            const auto point = codepoint_index_at_or_after(document, edit.end) - 3;
                            const auto tail = scan_candidate_surface(
                                document, point, CandidateSurfaceKind::Contextual, &cursor);
                            if (preserve_adjacent_protected_continuation(
                                    text,
                                    edit.begin,
                                    scan_protected_connector_end(document, tail.end),
                                    warnings))
                                return true;
                            const auto source = text.source_range(edit.begin, edit.end);
                            if (!deferred_groups.overlaps(source) ||
                                !unsupported_genitive_group(edit.replacement))
                                return false;
                            // Reserve the bytes now, report in the genitive pass.
                            warnings.preserve(source);
                            pending_genitives.push_back(source);
                            return true;
                        }),
                    edits.end());
        if (!edits.empty())
            text = apply_source_edits(text, std::move(edits));
    }
    text = replace_numeric_matches(
        text, russian::patterns().date, [&](const std::smatch& match, const MappedText& source) {
            long long day = 0, month = 0, year = 0;
            if (!try_parse_long(match[1].str(), day) || !try_parse_long(match[2].str(), month) ||
                !try_parse_long(match[3].str(), year) ||
                !valid_date(
                    static_cast<int>(day), static_cast<int>(month), static_cast<int>(year))) {
                add_warning(warnings,
                            WarningCode::UnresolvedNumber,
                            "Invalid Russian calendar date",
                            source,
                            match);
                return match.str();
            }
            static const char* const months[] = {"",
                                                 "января",
                                                 "февраля",
                                                 "марта",
                                                 "апреля",
                                                 "мая",
                                                 "июня",
                                                 "июля",
                                                 "августа",
                                                 "сентября",
                                                 "октября",
                                                 "ноября",
                                                 "декабря"};
            const auto day_word = has_contextual_prefix(source,
                                                        static_cast<std::size_t>(match.position()),
                                                        {"до", "До"})
                                      ? ordinal_day_genitive(static_cast<int>(day))
                                      : ordinal_day(static_cast<int>(day));
            return day_word + " " + months[month] + " " + year_genitive(static_cast<int>(year)) +
                   " года";
        });
    {
        constexpr std::string_view abbreviation = "г.";
        MatchDocument pass(text);
        std::vector<SourceEdit> edits;
        for (std::sregex_iterator it(text.text.begin(), text.text.end(), patterns().four_digits),
             end;
             it != end;
             ++it) {
            const auto begin = static_cast<std::size_t>(it->position());
            const auto noun = skip_numeric_space(text.text, begin + 4);
            if (text.text.compare(noun, abbreviation.size(), abbreviation) != 0)
                continue;
            const auto finish = noun + abbreviation.size();
            if (overlaps_preserved_range(text, begin, finish))
                continue;
            const auto& document = pass.get();
            if (!document.valid)
                break;
            auto spoken = text.text.substr(begin, finish - begin);
            if (scan_admission(document, document.span_from_bytes(begin, finish)).complete()) {
                long long year = 0;
                if (try_parse_long(it->str(), year))
                    spoken = year_locative(static_cast<int>(year)) + " году";
                else
                    warnings.add(WarningCode::UnresolvedNumber,
                                 "Unable to parse Russian year",
                                 text.source_range(begin, finish));
            }
            edits.push_back({begin, finish, std::move(spoken)});
        }
        if (!edits.empty())
            text = apply_source_edits(text, std::move(edits));
    }
    {
        const auto years = context_years(text.text);
        std::vector<SourceEdit> edits;
        // Keep the original warning order, including for invalid signed years.
        for (const auto form : {YearForm::Locative, YearForm::Accusative}) {
            for (const auto& match : years) {
                if (match.form != form || match.attached ||
                    overlaps_preserved_range(text, match.begin, match.end))
                    continue;
                long long year = 0;
                auto spoken = text.text.substr(match.begin, match.end - match.begin);
                // An embedded governor is not inflected. Its unchanged match
                // still maps to the complete source run for later diagnostics.
                if (!has_context_boundary(text.text, match.begin)) {
                    edits.push_back({match.begin, match.end, std::move(spoken)});
                    continue;
                }
                if (try_parse_context_year(
                        text.text.substr(match.year, match.year_end - match.year), year)) {
                    const auto word = form == YearForm::Locative
                                          ? year_locative(static_cast<int>(year))
                                          : year_accusative(static_cast<int>(year));
                    spoken = text.text.substr(match.begin, match.year - match.begin) + word +
                             text.text.substr(match.year_end, match.end - match.year_end);
                } else {
                    warnings.add(WarningCode::UnresolvedNumber,
                                 form == YearForm::Locative
                                     ? "Unable to parse Russian locative year"
                                     : "Unable to parse Russian accusative year",
                                 text.source_range(match.year, match.end));
                }
                edits.push_back({match.begin, match.end, std::move(spoken)});
            }
        }
        if (!edits.empty())
            text = apply_source_edits(text, std::move(edits));
    }
    {
        const auto inflect =
            [&](std::size_t begin, NumericLiteral number, const MappedText& source) {
                const auto token = source.text.substr(number.begin, number.end - number.begin);
                const auto number_begin = number.begin;
                if (!has_genitive_prefix(source, number_begin))
                    return source.text.substr(begin, number.end - begin);
                // Compound refusals were resolved against the original text
                // before mixed and grouped edits, not against rendered words.
                if (token.find('.') != std::string::npos || token.find(',') != std::string::npos) {
                    warnings.add(WarningCode::UnresolvedNumber,
                                 "Unable to inflect a genitive decimal",
                                 source.source_range(number_begin, number_begin + token.size()));
                    return source.text.substr(begin, number.end - begin);
                }
                long long value = 0;
                if (!try_parse_long(token, value))
                    return source.text.substr(begin, number.end - begin);
                // Agreement of compound genitives depends on the governed noun
                // ("двадцати одного узла", "двадцати одной попытки", ...).
                // Values ending in one require noun gender ("одного" versus
                // "одной"), except for the fixed teens form "одиннадцати".
                // Preserve the genuinely ambiguous forms until a noun-aware
                // inflector exists; the remaining compound genitives are
                // gender-neutral enough for the supported plural contexts.
                if (unsupported_genitive_value(value)) {
                    warnings.add(WarningCode::UnresolvedNumber,
                                 grouped_genitive_message,
                                 source.source_range(number.begin, number.end));
                    return source.text.substr(begin, number.end - begin);
                }
                return source.text.substr(begin, number.begin - begin) + genitive_number(value);
            };
        std::vector<SourceEdit> edits;
        auto pending = pending_genitives.begin();
        const auto report_through = [&](std::size_t offset) {
            while (pending != pending_genitives.end() && pending->offset <= offset) {
                warnings.add_range(WarningCode::UnresolvedNumber,
                                   grouped_genitive_message,
                                   pending->offset,
                                   pending->length);
                ++pending;
            }
        };
        for (const auto& match : governed_numbers(text.text, patterns().genitive_governor, ".,")) {
            if (pending != pending_genitives.end())
                report_through(text.source_range(match.number.begin, match.number.end).offset);
            if (!overlaps_preserved_range(text, match.prefix, match.number.end))
                edits.push_back(
                    {match.prefix, match.number.end, inflect(match.prefix, match.number, text)});
        }
        report_through(std::string::npos);
        if (!edits.empty())
            text = apply_source_edits(text, std::move(edits));
    }
    text = replace_quantities(
        text, {",", patterns().decimal_percent_suffix, true}, [&](const Quantity& match) {
            const auto& token = match.number;
            if (has_genitive_prefix(text, token.begin))
                return match.original(text.text);
            const auto value = token.integer(text.text);
            const auto digits = token.fraction(text.text);
            long long integer = 0, fraction = 0;
            if (!try_parse_long(value, integer) || !try_parse_long(digits, fraction) ||
                digits.size() > 3) {
                warnings.add(WarningCode::UnresolvedNumber,
                             "Unable to parse Russian decimal percent",
                             text.source_range(token.begin, match.unit_end));
                return match.original(text.text);
            }
            const auto prefix = integer == 0 && value.front() == '-' ? "минус " : "";
            return std::string(prefix) + decimal(integer, digits) + " процента" +
                   match.delimiter(text.text);
        });
    text = replace_ruble_amounts(text, true, warnings);
    text = replace_percentages(text, {}, [&](NumericLiteral token, std::size_t end) {
        const auto value = text.text.substr(token.begin, token.end - token.begin);
        if (has_genitive_prefix(text, token.begin))
            return text.text.substr(token.begin, end - token.begin);
        long long n = 0;
        if (!try_parse_long(value, n)) {
            warnings.add(WarningCode::UnresolvedNumber,
                         "Unable to parse Russian percent",
                         text.source_range(token.begin, end));
            return text.text.substr(token.begin, end - token.begin);
        }
        return number_for_token(value, n) + " " +
               plural_form(n, "процент", "процента", "процентов");
    });
    text = replace_ruble_amounts(text, false, warnings);
    text = replace_numeric_matches(
        text, russian::patterns().time, [&](const std::smatch& match, const MappedText& source) {
            if (has_genitive_prefix(source, static_cast<std::size_t>(match.position()))) {
                add_warning(warnings,
                            WarningCode::UnresolvedNumber,
                            "Unable to inflect time in a genitive context",
                            source,
                            match);
                return match.str();
            }
            long long h = 0, m = 0;
            if (!try_parse_long(match[1].str(), h) || !try_parse_long(match[2].str(), m) ||
                h > 23 || m > 59) {
                add_warning(warnings,
                            WarningCode::UnresolvedNumber,
                            "Invalid Russian clock time",
                            source,
                            match);
                return match.str();
            }
            return number(h) + " " + plural_form(h, "час", "часа", "часов") + " " +
                   feminine_number(m) + " " + plural_form(m, "минута", "минуты", "минут");
        });
    text =
        replace_quantities(text, {",", patterns().measurement_suffix}, [&](const Quantity& match) {
            const auto& token = match.number;
            if (has_genitive_prefix(text, token.begin))
                return match.original(text.text);
            long long n = 0;
            const auto value = token.integer(text.text);
            const auto fraction = token.fraction(text.text);
            if (!try_parse_long(value, n) || fraction.size() > 3) {
                warnings.add(WarningCode::UnresolvedNumber,
                             "Unable to parse Russian measurement",
                             text.source_range(token.begin, match.unit_end));
                return match.original(text.text);
            }
            const auto unit = measurement_unit(match.unit(text.text), n, !fraction.empty());
            if (!fraction.empty())
                return decimal(n, fraction) + " " + unit + match.delimiter(text.text);
            return number_for_token(value, n) + " " + unit + match.delimiter(text.text);
        });
    {
        const auto governed = governed_numbers(text.text, patterns().decimal_governor, ",");
        if (!governed.empty()) {
            const Utf8Document document(text.text);
            std::vector<SourceEdit> edits;
            for (const auto& match : governed) {
                const auto& token = match.number;
                if (!token.decimal())
                    continue;
                // The delimiter belongs to the source mapping even if it is
                // just the first byte of a multibyte character.
                const auto end = token.end + (token.end < text.text.size());
                if (overlaps_preserved_range(text, match.prefix, end))
                    continue;
                auto result = text.text.substr(match.prefix, end - match.prefix);
                long long integer = 0;
                const auto fraction = token.fraction(text.text);
                if (try_parse_long(token.integer(text.text), integer) && fraction.size() <= 3) {
                    auto after = end;
                    while (after < text.text.size() &&
                           (text.text[after] == ' ' || text.text[after] == '\t'))
                        ++after;
                    const auto point = codepoint_index_at_or_after(document, after);
                    if (document.valid && point < document.points.size() &&
                        protected_spans.word_at(text, document.points[point])) {
                        warnings.add(WarningCode::UnresolvedNumber,
                                     "Unable to inflect a genitive decimal",
                                     text.source_range(token.begin, token.end));
                    } else {
                        result = text.text.substr(match.prefix, token.begin - match.prefix) +
                                 decimal_genitive(integer, fraction) +
                                 text.text.substr(token.end, end - token.end);
                    }
                }
                edits.push_back({match.prefix, end, std::move(result)});
            }
            text = apply_source_edits(text, std::move(edits));
        }
    }
    {
        MatchDocument pass(text);
        const auto format = [&](const NumericLiteral& token, std::size_t end) {
            const auto& document = pass.get();
            const auto original = [&] { return text.text.substr(token.begin, end - token.begin); };
            if (!scan_admission(document, document.span_from_bytes(token.begin, end)).complete() ||
                has_genitive_prefix(text, token.begin))
                return original();
            const auto value = token.integer(text.text);
            const auto digits = token.fraction(text.text);
            long long integer = 0, fraction = 0;
            if (!try_parse_long(value, integer) || !try_parse_long(digits, fraction) ||
                digits.size() > 3) {
                warnings.add(WarningCode::UnresolvedNumber,
                             "Unable to parse Russian decimal",
                             text.source_range(token.begin, token.end));
                return original();
            }
            const auto prefix = integer == 0 && value.front() == '-' ? "минус " : "";
            return std::string(prefix) + decimal(integer, digits) +
                   text.text.substr(token.end, end - token.end);
        };
        std::vector<SourceEdit> edits;
        std::size_t cursor = 0;
        while (const auto token = next_numeric_literal(text.text, cursor, ",")) {
            cursor = token->end;
            if (!token->decimal())
                continue;
            cursor += cursor < text.text.size();
            if (!overlaps_preserved_range(text, token->begin, cursor) && pass.get().valid)
                edits.push_back({token->begin, cursor, format(*token, cursor)});
        }
        text = apply_source_edits(text, std::move(edits));
    }
    normalize_bounded_nouns(text, warnings, protected_spans);
    text = replace_generic_numbers(text, [&](const Utf8Document& document, SourceRange token) {
        const auto number = text.text.substr(token.offset, token.length);
        long long parsed = 0;
        if (has_genitive_prefix(text, token.offset) && try_parse_long(number, parsed) &&
            (genitive_requires_noun_gender(parsed) ||
             unsupported_genitive_end(document, token.offset) > token.offset))
            return number;
        return number_or_original(
            number, warnings, text.source_range(token.offset, token.offset + token.length));
    });
    text = replace_matches(
        std::move(text),
        russian::patterns().abbreviation_td,
        [](const auto& match, const MappedText&) { return match[1].str() + "так далее"; });
    text = replace_matches(
        std::move(text),
        russian::patterns().abbreviation_tp,
        [](const auto& match, const MappedText&) { return match[1].str() + "тому подобное"; });
    return technical::restore(std::move(text), protected_spans);
}

} // namespace tts_front::detail::russian
