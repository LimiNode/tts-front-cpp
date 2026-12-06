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

std::uint32_t previous_codepoint(const std::string_view value, const std::size_t boundary) {
    if (boundary == 0)
        return 0;
    auto begin = boundary - 1;
    while (begin > 0 && (static_cast<unsigned char>(value[begin]) & 0xc0) == 0x80)
        --begin;
    const auto length = utf8_sequence_length(static_cast<unsigned char>(value[begin]));
    if (length == 0 || begin + length > boundary)
        return 0;
    auto codepoint = static_cast<std::uint32_t>(static_cast<unsigned char>(value[begin]) &
                                                (length == 2   ? 0x1f
                                                 : length == 3 ? 0x0f
                                                 : length == 4 ? 0x07
                                                               : 0x7f));
    for (std::size_t offset = 1; offset < length; ++offset)
        codepoint = (codepoint << 6) | (static_cast<unsigned char>(value[begin + offset]) & 0x3f);
    return codepoint;
}

bool has_context_boundary(const std::string_view value, const std::size_t begin) {
    const auto previous = previous_codepoint(value, begin);
    return !text::is_letter(previous) && !text::is_digit(previous) && previous != '_' &&
           !text::is_combining_mark(previous);
}

bool is_context_space(const std::uint32_t value) {
    return value == ' ' || value == '\t' || value == '\n' || value == '\r' || value == '\v' ||
           value == '\f' || value == 0x00a0;
}

bool has_contextual_prefix(const MappedText& source,
                           const std::size_t position,
                           const std::initializer_list<std::string_view> suffixes,
                           const bool ignore_case_and_stress = false) {
    const auto& text = source.text;
    auto end = position;
    while (end > 0) {
        const auto previous = previous_codepoint(text, end);
        if (!is_context_space(previous))
            break;
        auto begin = end - 1;
        while (begin > 0 && (static_cast<unsigned char>(text[begin]) & 0xc0) == 0x80)
            --begin;
        end = begin;
    }
    const auto has_suffix = [&](const std::string_view suffix) {
        auto boundary = end;
        if (ignore_case_and_stress) {
            // Match only the governor, not a whole prefix; stress stays in the source.
            const Utf8Document expected(suffix);
            const auto lower = [](const std::uint32_t value) {
                return value >= 0x0410 && value <= 0x042f ? value + 0x20 : value;
            };
            for (auto point = expected.points.rbegin(); point != expected.points.rend(); ++point) {
                while (previous_codepoint(text, boundary) == 0x0301)
                    boundary -= 2;
                if (lower(previous_codepoint(text, boundary)) != point->value)
                    return false;
                boundary -= point->length;
            }
        } else {
            if (end < suffix.size() ||
                text.compare(end - suffix.size(), suffix.size(), suffix) != 0)
                return false;
            boundary -= suffix.size();
        }
        if (boundary > 0 && text[boundary - 1] == '\x02') {
            const auto marker =
                std::find_if(source.runs.begin(), source.runs.end(), [&](const MappedRun& run) {
                    return run.output_end == boundary;
                });
            if (marker != source.runs.end() && !marker->direct_copy && marker->source.length != 0)
                return false;
        }
        auto previous = previous_codepoint(text, boundary);
        while (text::is_combining_mark(previous) && boundary > 0) {
            auto begin = boundary - 1;
            while (begin > 0 && (static_cast<unsigned char>(text[begin]) & 0xc0) == 0x80)
                --begin;
            boundary = begin;
            previous = previous_codepoint(text, boundary);
        }
        return !text::is_letter(previous) && !text::is_digit(previous) && previous != '_';
    };
    return std::any_of(suffixes.begin(), suffixes.end(), has_suffix);
}

bool has_genitive_prefix(const MappedText& source, const std::size_t position) {
    return has_contextual_prefix(source, position, {"после", "После", "из", "Из"});
}

std::size_t unsupported_genitive_end(const MappedText& source,
                                     const Utf8Document& document,
                                     const std::size_t begin) {
    const auto point = codepoint_index_at_or_after(document, begin);
    if (!document.valid || point >= document.points.size())
        return 0;
    const auto candidate = scan_candidate_surface(document, point, CandidateSurfaceKind::Numeric);
    if (!candidate.valid())
        return 0;

    const auto combining = scan_combining_suffix(document, point);
    if (combining)
        return combining->offset + combining->length;

    const auto special =
        russian::classify_genitive_surface(source.text, begin, candidate.has_combining);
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

MappedText protect_unsupported_genitive_candidates(MappedText text, WarningSink& warnings) {
    const Utf8Document document(text.text);
    if (!document.valid)
        return text;
    for (std::sregex_iterator
             it(text.text.begin(), text.text.end(), russian::patterns().genitive_context),
         end;
         it != end;
         ++it) {
        const auto number_begin = static_cast<std::size_t>(it->position(3));
        if (!has_genitive_prefix(text, number_begin))
            continue;
        const auto unsupported_end = unsupported_genitive_end(text, document, number_begin);
        if (unsupported_end > number_begin &&
            !overlaps_preserved_range(text, number_begin, unsupported_end))
            warnings.add(WarningCode::UnresolvedNumber,
                         "Unable to inflect a compound numeric surface",
                         text.source_range(number_begin, unsupported_end));
    }
    return text;
}

bool genitive_requires_noun_gender(const long long value) {
    const auto absolute = std::llabs(value);
    return absolute == 1 || (absolute % 10 == 1 && absolute % 100 != 11);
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

void protect_leading_zero_years(MappedText& text,
                                WarningSink& warnings,
                                std::vector<ProtectedSpan>& protected_spans) {
    const Utf8Document document(text.text);
    if (!document.valid)
        return;

    const auto technical_ranges = technical::scan_protected_ranges(text.text);
    std::vector<SourceEdit> edits;
    for (std::sregex_iterator it(text.text.begin(), text.text.end(), patterns().year_range_context),
         end;
         it != end;
         ++it) {
        if (!has_context_boundary(text.text, static_cast<std::size_t>(it->position())))
            continue;
        const auto range_begin = static_cast<std::size_t>(it->position(3));
        const bool first_leading_zero = it->str(3).front() == '0';
        const bool second_leading_zero = it->str(5).front() == '0';
        if (!first_leading_zero && !second_leading_zero)
            continue;
        const auto match_end = static_cast<std::size_t>(it->position() + it->length());
        if (std::any_of(
                technical_ranges.begin(), technical_ranges.end(), [&](const SourceRange& range) {
                    return range_begin < range.offset + range.length && range.offset < match_end;
                }))
            continue;
        if (overlaps_preserved_range(text, range_begin, match_end))
            continue;
        add_protected_candidate(text,
                                NumericCandidate{SourceSpan{range_begin, match_end},
                                                 NumericCandidateKind::Numeric,
                                                 true},
                                warnings,
                                protected_spans,
                                edits);
    }
    for (std::size_t point = 0; point < document.points.size(); ++point) {
        if (!is_numeric_surface_start(document, point))
            continue;

        const auto candidate =
            scan_candidate_surface(document, point, CandidateSurfaceKind::Contextual);
        if (!candidate.valid() ||
            candidate.numeric.digits_end - candidate.numeric.digits_begin != 4 ||
            document.points[candidate.numeric.digits_begin].value != '0')
            continue;

        auto admission_candidate = candidate;
        admission_candidate.core_end = candidate.numeric.end;
        admission_candidate.end = candidate.numeric.end;
        const auto admission =
            scan_admission(document, admission_candidate, CandidateSurfaceKind::Contextual);
        const auto end = std::max(candidate.numeric.end, admission.end);
        if (end <= point)
            continue;
        const auto byte_end = document.span_from_codepoints(0, end).byte_end;
        const auto begin = document.points[point].offset;
        if (std::any_of(
                technical_ranges.begin(), technical_ranges.end(), [&](const SourceRange& range) {
                    return begin < range.offset + range.length && range.offset < byte_end;
                }))
            continue;
        if (overlaps_preserved_range(text, begin, byte_end))
            continue;
        add_protected_candidate(
            text,
            NumericCandidate{SourceSpan{begin, byte_end}, NumericCandidateKind::Numeric, true},
            warnings,
            protected_spans,
            edits);
    }
    text = apply_source_edits(text, std::move(edits));
}

void protect_typed_continuations(MappedText& text,
                                 WarningSink& warnings,
                                 std::vector<ProtectedSpan>& protected_spans,
                                 std::vector<SourceEdit>& edits) {
    const Utf8Document document(text.text);
    if (!document.valid)
        return;

    const auto protect_matches = [&](const std::regex& pattern,
                                     const CandidateSurfaceKind kind,
                                     const int admission_begin_group = 0,
                                     const bool require_context_boundary = false,
                                     const bool preserve_core = false) {
        for (std::sregex_iterator it(text.text.begin(), text.text.end(), pattern), end; it != end;
             ++it) {
            const auto match_begin = static_cast<std::size_t>(it->position());
            if (require_context_boundary && !has_context_boundary(text.text, match_begin))
                continue;
            const auto admission_begin = admission_begin_group > 0
                                             ? static_cast<std::size_t>(it->position(
                                                   static_cast<std::size_t>(admission_begin_group)))
                                             : match_begin;
            const auto core_end = match_begin + static_cast<std::size_t>(it->length());
            const auto continuation_begin = codepoint_index_at_or_after(document, core_end);
            const auto continuation_end = scan_admission(document, continuation_begin, kind).end;
            if (!preserve_core && continuation_end <= continuation_begin)
                continue;
            const auto finish_point = std::max(continuation_begin, continuation_end);
            const auto finish = document.span_from_codepoints(0, finish_point).byte_end;
            if (overlaps_preserved_range(text, admission_begin, finish))
                continue;
            add_protected_candidate(text,
                                    NumericCandidate{SourceSpan{admission_begin, finish},
                                                     NumericCandidateKind::Numeric,
                                                     true},
                                    warnings,
                                    protected_spans,
                                    edits);
        }
    };

    for (const auto& range : scan_admission_measurements(document)) {
        const auto match_begin = range.offset;
        const auto core_end = range.offset + range.length;
        const auto continuation_begin = codepoint_index_at_or_after(document, core_end);
        const auto continuation_end =
            scan_admission(document, continuation_begin, CandidateSurfaceKind::Unit).end;
        if (continuation_end <= continuation_begin)
            continue;
        const auto finish_point = std::max(continuation_begin, continuation_end);
        const auto finish = document.span_from_codepoints(0, finish_point).byte_end;
        if (overlaps_preserved_range(text, match_begin, finish))
            continue;
        add_protected_candidate(
            text,
            NumericCandidate{SourceSpan{match_begin, finish}, NumericCandidateKind::Numeric, true},
            warnings,
            protected_spans,
            edits);
    }
    const auto technical_ranges = technical::scan_protected_ranges(text.text);
    for (const auto& range : scan_unsupported_currency(document)) {
        const auto end = range.offset + range.length;
        const auto technical_overlap =
            std::any_of(technical_ranges.begin(),
                        technical_ranges.end(),
                        [&](const SourceRange& technical_range) {
                            return range.offset < technical_range.offset + technical_range.length &&
                                   technical_range.offset < end;
                        });
        if (technical_overlap) {
            warnings.preserve(text.source_range(range.offset, end));
            continue;
        }
        if (overlaps_preserved_range(text, range.offset, end))
            continue;
        const auto span = document.span_from_bytes(range.offset, end);
        add_protected_candidate(text,
                                NumericCandidate{span, NumericCandidateKind::Currency, true},
                                warnings,
                                protected_spans,
                                edits);
    }
    for (const auto& range : scan_admission_currencies(document)) {
        const auto match_begin = range.offset;
        const auto core_end = range.offset + range.length;
        const auto continuation_begin = codepoint_index_at_or_after(document, core_end);
        if (continuation_begin < document.points.size() &&
            text::is_combining_mark(document.points[continuation_begin].value))
            continue;
        const auto continuation_end =
            scan_admission(document, continuation_begin, CandidateSurfaceKind::Currency).end;
        if (continuation_end <= continuation_begin)
            continue;
        const auto finish_point = std::max(continuation_begin, continuation_end);
        const auto finish = document.span_from_codepoints(0, finish_point).byte_end;
        if (overlaps_preserved_range(text, match_begin, finish))
            continue;
        add_protected_candidate(
            text,
            NumericCandidate{SourceSpan{match_begin, finish}, NumericCandidateKind::Numeric, true},
            warnings,
            protected_spans,
            edits);
    }
    protect_matches(patterns().year_locative_context, CandidateSurfaceKind::Contextual, 3, true);
    protect_matches(patterns().year_accusative_context, CandidateSurfaceKind::Contextual, 3, true);

    // Attached nouns and year ranges are intentionally unsupported. Preserve
    // each complete candidate before the ordinary number pass can rewrite a
    // fragment; the shared scanner still owns any continuation after the core.
    protect_matches(
        patterns().year_locative_attached, CandidateSurfaceKind::Contextual, 3, true, true);
    protect_matches(
        patterns().year_accusative_attached, CandidateSurfaceKind::Contextual, 3, true, true);
    protect_matches(patterns().year_range_context, CandidateSurfaceKind::Contextual, 3, true, true);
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
    return has_contextual_prefix(text, begin, {"до", "из", "после", "за"}, true);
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
                                              const std::size_t end,
                                              WarningSink& warnings) {
    auto marker_begin = end;
    while (marker_begin < text.text.size() &&
           (text.text[marker_begin] == '#' || text.text[marker_begin] == '/' ||
            text.text[marker_begin] == '%' || text.text[marker_begin] == '+' ||
            text.text[marker_begin] == '-' || text.text[marker_begin] == '=' ||
            text.text[marker_begin] == '*' || text.text[marker_begin] == '$'))
        ++marker_begin;
    if (marker_begin >= text.text.size() ||
        static_cast<unsigned char>(text.text[marker_begin]) != 0x01)
        return false;
    const auto candidate_source = text.source_range(begin, marker_begin);
    for (const auto& run : text.runs) {
        if (run.output_begin != marker_begin || run.direct_copy || run.source.length == 0)
            continue;
        const auto candidate_end = candidate_source.offset + candidate_source.length;
        if (run.source.offset != candidate_end)
            continue;
        const auto protected_end = run.source.offset + run.source.length;
        warnings.replace_warning(
            WarningCode::UnresolvedNumber,
            run.source,
            "Unable to inflect a protected noun continuation",
            SourceRange{candidate_source.offset, protected_end - candidate_source.offset});
        return true;
    }
    return false;
}

void normalize_bounded_nouns(MappedText& text,
                             WarningSink& warnings,
                             std::vector<ProtectedSpan>& protected_spans) {
    const Utf8Document document(text.text);
    if (!document.valid)
        return;

    // Restore once for admission only; edits still target the shielded text.
    const auto cardinal_sources =
        build_cardinal_source_index(technical::restore(text, protected_spans));
    std::vector<SourceEdit> edits;
    for (std::size_t point = 0; point < document.points.size(); ++point) {
        if (!is_numeric_surface_start(document, point))
            continue;

        const auto begin = document.points[point].offset;
        if (!has_context_boundary(text.text, begin) ||
            overlaps_preserved_range(text, begin, begin + 1))
            continue;

        const auto candidate =
            scan_candidate_surface(document, point, CandidateSurfaceKind::Contextual);
        if (!candidate.valid() || candidate.numeric.exponent != ExponentState::None)
            continue;
        const auto candidate_point = point;
        point = std::max(point, candidate.end == 0 ? point : candidate.end - 1);
        const auto candidate_span = document.span_from_codepoints(candidate_point, candidate.end);
        if (preserve_adjacent_protected_continuation(
                text, begin, candidate_span.byte_end, warnings))
            continue;

        auto noun_begin = candidate.numeric.end;
        const auto noun_probe_begin = noun_begin;
        while (noun_begin < candidate.end &&
               text::is_combining_mark(document.points[noun_begin].value))
            ++noun_begin;
        const bool malformed_prefix = noun_begin != noun_probe_begin;
        while (noun_begin < candidate.end &&
               text::is_horizontal_space(document.points[noun_begin].value))
            ++noun_begin;
        if (noun_begin >= candidate.end)
            continue;

        const auto noun_span = document.span_from_codepoints(noun_begin, candidate.end);
        const auto noun = std::string_view(text.text).substr(
            noun_span.byte_begin, noun_span.byte_end - noun_span.byte_begin);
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
            candidate.numeric.sign == NumericSign::UnicodeMinus ||
            noun_begin == candidate.numeric.end || malformed_prefix) {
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
            independent_punctuation ? candidate_span.byte_end : full_span.byte_end;
        edits.push_back({begin, replacement_end, replacement});
    }
    text = apply_source_edits(text, std::move(edits));
}

} // namespace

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

MappedText normalize(MappedText text, WarningSink& warnings) {
    std::vector<ProtectedSpan> protected_spans;
    // Admit dotted dates before the generic numeric and technical passes.  A
    // supported date core followed by a connector or lexical tail is one
    // unsupported candidate and must not be split before date formatting.
    if (std::regex_search(text.text, russian::patterns().date)) {
        const Utf8Document document(text.text);
        std::vector<SourceEdit> date_edits;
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
            const auto match_begin_point = codepoint_index_at_or_after(document, match_begin);
            auto admission_begin = match_begin;
            if (match_begin_point > 0) {
                const auto previous = document.points[match_begin_point - 1].value;
                if (previous == '+' || previous == '-' || previous == 0x2212)
                    admission_begin = document.points[match_begin_point - 1].offset;
            }
            const auto continuation_begin = codepoint_index_at_or_after(document, match_end);
            const auto continuation_end =
                scan_admission(document, continuation_begin, CandidateSurfaceKind::Date).end;
            const bool unsupported_prefix = admission_begin != match_begin;
            const bool has_continuation = continuation_end != continuation_begin;
            if (valid && !unsupported_prefix && !has_continuation)
                continue;
            const auto finish = has_continuation
                                    ? document.span_from_codepoints(0, continuation_end).byte_end
                                    : match_end;
            add_protected_candidate(text,
                                    NumericCandidate{SourceSpan{admission_begin, finish},
                                                     NumericCandidateKind::Numeric,
                                                     true},
                                    warnings,
                                    protected_spans,
                                    date_edits);
        }
        text = apply_source_edits(text, std::move(date_edits));
    }
    protect_leading_zero_years(text, warnings, protected_spans);
    std::vector<SourceEdit> typed_edits;
    protect_typed_continuations(text, warnings, protected_spans, typed_edits);
    text = apply_source_edits(text, std::move(typed_edits));
    text = protect_combining_suffix_candidates(std::move(text), warnings, protected_spans);
    text = protect_unsupported_genitive_candidates(std::move(text), warnings);
    text = technical::protect_numeric_candidates(std::move(text), warnings, protected_spans);
    text = technical::protect(std::move(text), protected_spans);
    text = protect_malformed_numeric_candidates(
        std::move(text), warnings, protected_spans, admission_rules());
    text = collapse_grouped_numbers(std::move(text));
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
    text = replace_numeric_matches(
        text, russian::patterns().year, [&](const std::smatch& match, const MappedText& source) {
            long long year = 0;
            if (!try_parse_long(match[1].str(), year)) {
                add_warning(warnings,
                            WarningCode::UnresolvedNumber,
                            "Unable to parse Russian year",
                            source,
                            match);
                return match.str();
            }
            return year_locative(static_cast<int>(year)) + " году";
        });
    text = replace_matches(
        text,
        russian::patterns().year_locative_context,
        [&](const std::smatch& match, const MappedText& source) {
            if (!has_context_boundary(source.text, static_cast<std::size_t>(match.position())))
                return match.str();
            long long year = 0;
            if (!try_parse_context_year(match[3].str(), year)) {
                const auto begin = static_cast<std::size_t>(match.position(3));
                const auto end = static_cast<std::size_t>(match.position() + match.length());
                warnings.add(WarningCode::UnresolvedNumber,
                             "Unable to parse Russian locative year",
                             source.source_range(begin, end));
                return match.str();
            }
            return match[1].str() + match[2].str() + year_locative(static_cast<int>(year)) +
                   match[4].str();
        });
    text = replace_matches(
        text,
        russian::patterns().year_accusative_context,
        [&](const std::smatch& match, const MappedText& source) {
            if (!has_context_boundary(source.text, static_cast<std::size_t>(match.position())))
                return match.str();
            long long year = 0;
            if (!try_parse_context_year(match[3].str(), year)) {
                const auto begin = static_cast<std::size_t>(match.position(3));
                const auto end = static_cast<std::size_t>(match.position() + match.length());
                warnings.add(WarningCode::UnresolvedNumber,
                             "Unable to parse Russian accusative year",
                             source.source_range(begin, end));
                return match.str();
            }
            return match[1].str() + match[2].str() + year_accusative(static_cast<int>(year)) +
                   match[4].str();
        });
    const Utf8Document genitive_document(text.text);
    text = replace_matches(
        text,
        russian::patterns().genitive_context,
        [&](const std::smatch& match, const MappedText& source) {
            const auto token = match[3].str();
            const auto number_begin = static_cast<std::size_t>(match.position(3));
            if (!has_genitive_prefix(source, number_begin))
                return match.str();
            const auto unsupported_end =
                unsupported_genitive_end(source, genitive_document, number_begin);
            if (unsupported_end > number_begin) {
                warnings.add(WarningCode::UnresolvedNumber,
                             "Unable to inflect a compound numeric surface",
                             source.source_range(number_begin, unsupported_end));
                return match.str();
            }
            if (token.find('.') != std::string::npos || token.find(',') != std::string::npos) {
                warnings.add(WarningCode::UnresolvedNumber,
                             "Unable to inflect a genitive decimal",
                             source.source_range(number_begin, number_begin + match.length(3)));
                return match.str();
            }
            long long value = 0;
            if (!try_parse_long(token, value))
                return match.str();
            // Agreement of compound genitives depends on the governed noun
            // ("двадцати одного узла", "двадцати одной попытки", ...).
            // Values ending in one require noun gender ("одного" versus
            // "одной"), except for the fixed teens form "одиннадцати".
            // Preserve the genuinely ambiguous forms until a noun-aware
            // inflector exists; the remaining compound genitives are
            // gender-neutral enough for the supported plural contexts.
            const auto absolute = std::llabs(value);
            if (genitive_requires_noun_gender(value) || absolute > 999) {
                const auto begin = static_cast<std::size_t>(match.position(3));
                warnings.add(WarningCode::UnresolvedNumber,
                             "Unable to inflect compound genitive",
                             source.source_range(begin, begin + match.length(3)));
                return match.str();
            }
            return match[1].str() + match[2].str() + genitive_number(value);
        });
    text = replace_matches(
        text,
        russian::patterns().decimal_percent,
        [&](const std::smatch& match, const MappedText& source) {
            if (has_genitive_prefix(source, static_cast<std::size_t>(match.position())))
                return match.str();
            long long integer = 0, fraction = 0;
            if (!try_parse_long(match[1].str(), integer) ||
                !try_parse_long(match[2].str(), fraction) || match[2].str().size() > 3) {
                add_warning_without_suffix(warnings,
                                           WarningCode::UnresolvedNumber,
                                           "Unable to parse Russian decimal percent",
                                           source,
                                           match,
                                           3);
                return match.str();
            }
            const auto prefix = integer == 0 && match[1].str().front() == '-' ? "минус " : "";
            return std::string(prefix) + decimal(integer, match[2].str()) + " процента" +
                   match[3].str();
        });
    text = replace_matches(
        text,
        russian::patterns().currency_decimal,
        [&](const std::smatch& match, const MappedText& source) {
            if (has_genitive_prefix(source, static_cast<std::size_t>(match.position())))
                return match.str();
            long long integer = 0, fraction = 0;
            if (!try_parse_long(match[1].str(), integer) ||
                !try_parse_long(match[2].str(), fraction) || match[2].str().size() > 2) {
                add_warning(warnings,
                            WarningCode::UnresolvedNumber,
                            "Unable to parse Russian decimal currency",
                            source,
                            match);
                return match.str();
            }
            const auto suffix = match[4].str();
            const auto after = static_cast<std::size_t>(match.position()) +
                               static_cast<std::size_t>(match.length());
            const auto punctuation =
                suffix == "." && after < source.text.size() &&
                        (source.text[after] == ' ' || source.text[after] == '\t' ||
                         std::ispunct(static_cast<unsigned char>(source.text[after])))
                    ? std::string()
                    : suffix;
            const auto formatted = monetary_decimal(match[1].str(), integer, match[2].str());
            if (!formatted) {
                add_warning(warnings,
                            WarningCode::UnresolvedNumber,
                            "Unable to format Russian decimal currency",
                            source,
                            match);
                return match.str();
            }
            return *formatted + punctuation;
        });
    text = replace_numeric_matches(
        text, russian::patterns().percent, [&](const std::smatch& match, const MappedText& source) {
            if (has_genitive_prefix(source, static_cast<std::size_t>(match.position())))
                return match.str();
            long long n = 0;
            if (!try_parse_long(match[1].str(), n)) {
                add_warning(warnings,
                            WarningCode::UnresolvedNumber,
                            "Unable to parse Russian percent",
                            source,
                            match);
                return match.str();
            }
            return number_for_token(match[1].str(), n) + " " +
                   plural_form(n, "процент", "процента", "процентов");
        });
    text = replace_numeric_matches(
        text,
        russian::patterns().currency,
        [&](const std::smatch& match, const MappedText& source) {
            if (has_genitive_prefix(source, static_cast<std::size_t>(match.position())))
                return match.str();
            long long n = 0;
            if (!try_parse_long(match[1].str(), n)) {
                add_warning_without_suffix(warnings,
                                           WarningCode::UnresolvedNumber,
                                           "Unable to parse Russian currency",
                                           source,
                                           match,
                                           3);
                return match.str();
            }
            const auto suffix = match[3].str();
            const auto after = static_cast<std::size_t>(match.position()) +
                               static_cast<std::size_t>(match.length());
            const auto punctuation =
                suffix == "." && after < source.text.size() &&
                        (source.text[after] == ' ' || source.text[after] == '\t' ||
                         std::ispunct(static_cast<unsigned char>(source.text[after])))
                    ? std::string()
                    : suffix;
            return number_for_token(match[1].str(), n) + " " +
                   plural_form(n, "рубль", "рубля", "рублей") + punctuation;
        });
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
    text = replace_matches(
        text,
        russian::patterns().measurement,
        [&](const std::smatch& match, const MappedText& source) {
            if (has_genitive_prefix(source, static_cast<std::size_t>(match.position())))
                return match.str();
            long long n = 0;
            const auto fraction = match[2].str();
            if (!try_parse_long(match[1].str(), n) || fraction.size() > 3) {
                add_warning_without_suffix(warnings,
                                           WarningCode::UnresolvedNumber,
                                           "Unable to parse Russian measurement",
                                           source,
                                           match,
                                           4);
                return match.str();
            }
            const auto unit_source = match[3].str();
            const std::string unit =
                !fraction.empty() &&
                        (unit_source.find("кг") == 0 || unit_source.find("килограмм") == 0)
                    ? "килограмма"
                : !fraction.empty() &&
                        (unit_source.find("км") == 0 || unit_source.find("километр") == 0)
                    ? "километра"
                : !fraction.empty() &&
                        (unit_source.find("см") == 0 || unit_source.find("сантиметр") == 0)
                    ? "сантиметра"
                : !fraction.empty() &&
                        (unit_source.find("мм") == 0 || unit_source.find("миллиметр") == 0)
                    ? "миллиметра"
                : !fraction.empty() && unit_source == "м" ? "метра"
                : !fraction.empty() && (unit_source == "ГБ" || unit_source == "GB") ? "гигабайта"
                : !fraction.empty() ? "мегабайта"
                : unit_source.find("кг") == 0 || unit_source.find("килограмм") == 0
                    ? plural_form(n, "килограмм", "килограмма", "килограммов")
                : unit_source.find("км") == 0 || unit_source.find("километр") == 0
                    ? plural_form(n, "километр", "километра", "километров")
                : unit_source.find("см") == 0 || unit_source.find("сантиметр") == 0
                    ? plural_form(n, "сантиметр", "сантиметра", "сантиметров")
                : unit_source.find("мм") == 0 || unit_source.find("миллиметр") == 0
                    ? plural_form(n, "миллиметр", "миллиметра", "миллиметров")
                : unit_source == "м" ? plural_form(n, "метр", "метра", "метров")
                : (unit_source == "ГБ" || unit_source == "GB")
                    ? plural_form(n, "гигабайт", "гигабайта", "гигабайт")
                    : plural_form(n, "мегабайт", "мегабайта", "мегабайт");
            if (!fraction.empty())
                return decimal(n, fraction) + " " + unit + match[4].str();
            return number_for_token(match[1].str(), n) + " " + unit + match[4].str();
        });
    text = replace_matches(
        text,
        russian::patterns().genitive_decimal_context,
        [&](const std::smatch& match, const MappedText& source) {
            long long integer = 0;
            if (!try_parse_long(match[2].str(), integer) || match[3].str().size() > 3) {
                return match.str();
            }
            const auto begin = static_cast<std::size_t>(match.position(2));
            const auto end = begin + static_cast<std::size_t>(match.length(2)) +
                             static_cast<std::size_t>(match.length(3)) + 1;
            auto after = static_cast<std::size_t>(match.position(4)) +
                         static_cast<std::size_t>(match.length(4));
            while (after < source.text.size() &&
                   (source.text[after] == ' ' || source.text[after] == '\t'))
                ++after;
            const Utf8Document source_document(source.text);
            const auto after_point = codepoint_index_at_or_after(source_document, after);
            const bool noun_follows =
                source_document.valid && after_point < source_document.points.size() &&
                tts_front::detail::text::is_letter(source_document.points[after_point].value);
            if (noun_follows) {
                warnings.add(WarningCode::UnresolvedNumber,
                             "Unable to inflect a genitive decimal",
                             source.source_range(begin, end));
                return match.str();
            }
            return match[1].str() + decimal_genitive(integer, match[3].str()) + match[4].str();
        });
    text = replace_numeric_matches(
        text, russian::patterns().decimal, [&](const std::smatch& match, const MappedText& source) {
            if (has_genitive_prefix(source, static_cast<std::size_t>(match.position())))
                return match.str();
            long long integer = 0, fraction = 0;
            if (!try_parse_long(match[1].str(), integer) ||
                !try_parse_long(match[2].str(), fraction) || match[2].str().size() > 3) {
                add_warning_without_suffix(warnings,
                                           WarningCode::UnresolvedNumber,
                                           "Unable to parse Russian decimal",
                                           source,
                                           match,
                                           3);
                return match.str();
            }
            const auto prefix = integer == 0 && match[1].str().front() == '-' ? "минус " : "";
            const auto before = source.text.substr(0, static_cast<std::size_t>(match.position()));
            if (before.size() >= 3 && before.compare(before.size() - 3, 3, "до ") == 0)
                return decimal_genitive(integer, match[2].str()) + match[3].str();
            return std::string(prefix) + decimal(integer, match[2].str()) + match[3].str();
        });
    normalize_bounded_nouns(text, warnings, protected_spans);
    const Utf8Document generic_document(text.text);
    text = replace_numeric_matches(
        text,
        russian::patterns().generic_number,
        [&](const std::smatch& match, const MappedText& source) {
            const auto number_begin = static_cast<std::size_t>(match.position(2));
            const auto number_end = number_begin + static_cast<std::size_t>(match.length(2));
            long long parsed = 0;
            if (has_genitive_prefix(source, number_begin) &&
                try_parse_long(match[2].str(), parsed) &&
                (genitive_requires_noun_gender(parsed) ||
                 unsupported_genitive_end(source, generic_document, number_begin) > number_begin)) {
                return match[1].str() + match[2].str();
            }
            return match[1].str() +
                   number_or_original(
                       match[2].str(), warnings, source.source_range(number_begin, number_end));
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
