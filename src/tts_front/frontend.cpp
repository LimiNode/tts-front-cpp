#include "tts_front.hpp"
#include "tts_front/backend/silero/silero_stress_backend.hpp"
#include "tts_front/core/mapped_text.hpp"
#include "tts_front/core/spacing.hpp"
#include "tts_front/core/text/codepoint_classification.hpp"
#include "tts_front/core/tokenization.hpp"
#include "tts_front/core/utf8.hpp"
#include "tts_front/core/utf8_document.hpp"
#include "tts_front/language/english/admission.hpp"
#include "tts_front/language/english/mixed_candidates.hpp"
#include "tts_front/language/english/normalizer.hpp"
#include "tts_front/language/english/technical_pronunciation.hpp"
#include "tts_front/language/russian/admission.hpp"
#include "tts_front/language/russian/initialisms.hpp"
#include "tts_front/language/russian/mixed_candidates.hpp"
#include "tts_front/language/russian/normalizer.hpp"
#include "tts_front/language/russian/technical_pronunciation.hpp"
#include "tts_front/normalization/admission.hpp"
#include "tts_front/normalization/language_detection.hpp"
#include "tts_front/normalization/mixed_language.hpp"
#include "tts_front/technical/patterns.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <mutex>
#include <regex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace tts_front {
namespace {

using detail::MappedText;
using detail::WarningSink;

std::optional<Language> valid_auto_fallback(const TextFrontendOptions& options) {
    if (!options.auto_fallback_language || *options.auto_fallback_language == Language::Auto)
        return std::nullopt;
    return options.auto_fallback_language;
}

std::optional<Language>
technical_language_for(const TextFrontendOptions& options,
                       bool lexical_has_cyrillic,
                       bool lexical_has_latin,
                       std::size_t begin,
                       std::size_t end,
                       const std::optional<detail::LocalLanguageOwnerIndex>& owner_index) {
    if (options.language != Language::Auto)
        return options.language;
    if (options.mixed_language_policy == MixedLanguagePolicy::SegmentCandidates && owner_index) {
        if (const auto local = detail::detect_local_language(begin, end, *owner_index))
            return local;
        return valid_auto_fallback(options);
    }
    if (lexical_has_cyrillic && lexical_has_latin)
        return std::nullopt;
    if (lexical_has_cyrillic != lexical_has_latin)
        return lexical_has_cyrillic ? Language::Russian : Language::English;
    return valid_auto_fallback(options);
}

void add_warning(std::vector<TextWarning>& warnings,
                 WarningCode code,
                 std::string message,
                 std::size_t offset,
                 std::size_t length) {
    warnings.push_back({code, std::move(message), offset, length});
}

struct SourcePronunciationRewrite {
    std::size_t begin = 0;
    std::size_t end = 0;
    std::string output;
    bool dictionary = false;
};

bool overlaps(const SourcePronunciationRewrite& rewrite, std::size_t begin, std::size_t end) {
    return rewrite.begin < end && begin < rewrite.end;
}

const PronunciationDictionary::Entry*
find_technical_dictionary_entry(const PronunciationDictionary& dictionary,
                                std::string_view surface) {
    if (const auto* entry = dictionary.find_token(surface))
        return entry;
    for (const auto& entry : dictionary.entries()) {
        if (entry.match == PronunciationDictionary::Match::ExactPhrase && entry.pattern == surface)
            return &entry;
    }
    return nullptr;
}

[[maybe_unused]] std::optional<std::filesystem::path>
resolve_silero_bundle(const TextFrontendOptions& options) {
    if (!options.silero_bundle_path.empty())
        return std::filesystem::path(options.silero_bundle_path);
    if (const auto* environment = std::getenv("TTS_FRONT_SILERO_BUNDLE");
        environment != nullptr && *environment != '\0')
        return std::filesystem::path(environment);
    return std::nullopt;
}

} // namespace

struct TextFrontend::Impl {
    std::mutex silero_mutex;
    std::unordered_map<std::string, std::shared_ptr<detail::SileroStressBackend>> silero_backends;

    std::shared_ptr<detail::SileroStressBackend>
    backend_for(const std::filesystem::path& bundle_root) {
        std::error_code error;
        const auto resolved_root = std::filesystem::absolute(bundle_root, error);
        const auto stable_root = (error ? bundle_root : resolved_root).lexically_normal();
        const auto key = stable_root.string();
        std::lock_guard lock(silero_mutex);
        if (const auto found = silero_backends.find(key); found != silero_backends.end())
            return found->second;
        auto backend = std::make_shared<detail::SileroStressBackend>(
            detail::SileroStressBackendConfig{stable_root});
        silero_backends.emplace(key, backend);
        return backend;
    }
};

TextFrontend::TextFrontend() : impl_(std::make_shared<Impl>()) {}
TextFrontend::~TextFrontend() = default;

bool TextFrontendResult::has_uncertainty() const noexcept {
    return !warnings.empty();
}

TextFrontendResult TextFrontend::process(std::string_view input,
                                         const TextFrontendOptions& options) const {
    TextFrontendResult result;
    result.original_text = std::string(input);
    detail::Utf8Document document(input);
    if (!document.valid) {
        add_warning(
            result.warnings, WarningCode::InvalidUtf8, "Input is not valid UTF-8", 0, input.size());
        return result;
    }
    WarningSink warning_sink{result.warnings, {}};
    MappedText text = MappedText::from_original(input, &warning_sink.preserved_ranges);
    if (options.cleanup_spacing)
        detail::cleanup_spacing(text, document);
    bool has_cyrillic = false;
    bool has_latin = false;
    std::optional<detail::TechnicalRangeIndex> technical_index;
    bool lexical_has_cyrillic = false;
    bool lexical_has_latin = false;
    Language language = options.language;
    if (language == Language::Auto) {
        technical_index = detail::build_technical_range_index(document);
        const auto mixed_language = detail::detect_mixed_language(
            document, lexical_has_cyrillic, lexical_has_latin, *technical_index);
        if (options.mixed_language_policy == MixedLanguagePolicy::SegmentCandidates) {
            language = mixed_language;
            has_cyrillic = lexical_has_cyrillic;
            has_latin = lexical_has_latin;
        } else {
            language = detail::detect_language(document, has_cyrillic, has_latin);
        }
    }
    if (options.language == Language::Auto && has_cyrillic && has_latin)
        warning_sink.add_range(
            WarningCode::AmbiguousNormalization,
            options.mixed_language_policy == MixedLanguagePolicy::DominantLanguage
                ? "Mixed Cyrillic/Latin input uses dominant-language normalization"
                : "Mixed Cyrillic/Latin input uses segmented candidate normalization",
            0,
            input.size());
    if (language != Language::Russian && language != Language::English) {
        result.warnings.push_back({WarningCode::UnsupportedLanguage, "Unsupported language", 0, 0});
        return result;
    }
    if (options.normalize) {
        if (!technical_index)
            technical_index = detail::build_technical_range_index(document);
        detail::SourceRangeIndex signed_colon_ranges;
        detail::protect_signed_colon_candidates(text,
                                                document,
                                                warning_sink,
                                                technical_index->admission_barriers,
                                                &signed_colon_ranges);
        detail::ProtectedSpans protected_spans;
        detail::SourceRangeIndex deferred_groups;
        detail::NumericOwnership numeric_ownership;
        {
            detail::TypedCandidates candidates(
                std::move(document), std::move(signed_colon_ranges), technical_index->ranges);
            const bool segmented =
                options.language == Language::Auto &&
                options.mixed_language_policy == MixedLanguagePolicy::SegmentCandidates &&
                has_cyrillic;
            const bool russian = language == Language::Russian;
            const auto& ru = detail::russian::mixed_language_rules();
            const auto& en = detail::english::mixed_language_rules();
            const auto& dominant = russian ? ru : en;
            const auto& foreign = russian ? en : ru;
            if (segmented)
                detail::collect_mixed_rejections(
                    text, candidates, dominant, foreign, *technical_index);
            std::vector<detail::SourceRange> dotted_measurements;
            if (russian) {
                detail::english::collect_calendar_grouping_barriers(text, candidates);
                dotted_measurements = detail::russian::collect_typed_rejections(
                    text, candidates, warning_sink, technical_index->ranges);
            } else {
                detail::english::collect_typed_rejections(text, candidates);
            }
            const auto& rules =
                russian ? detail::russian::admission_rules() : detail::english::admission_rules();
            candidates.build_groups(technical_index->admission_barriers, rules.classify_surface);
            if (segmented)
                detail::collect_mixed_replacements(
                    text, candidates, dominant, foreign, language, has_latin, *technical_index);
            if (russian)
                deferred_groups = detail::russian::collect_compound_rejections(
                    text, candidates, dotted_measurements, numeric_ownership);
            candidates.apply(text, warning_sink, protected_spans);
        }
        if (language == Language::Russian)
            text = detail::russian::normalize(std::move(text),
                                              warning_sink,
                                              std::move(protected_spans),
                                              deferred_groups,
                                              numeric_ownership);
        else
            text = detail::english::normalize(
                std::move(text), warning_sink, std::move(protected_spans));
        warning_sink.compact_replacements();
    }
    auto pronunciation_document =
        options.normalize ? detail::Utf8Document(text.text) : std::move(document);
    if (options.cleanup_spacing && options.normalize)
        detail::cleanup_spacing(text, pronunciation_document);
    result.normalized_text = text.text;
    result.pronunciation_text = text.text;
    std::optional<detail::TechnicalRangeIndex> pronunciation_technical_index;
    std::optional<detail::LocalLanguageOwnerIndex> pronunciation_owner_index;
    if (options.language == Language::Auto &&
        options.mixed_language_policy == MixedLanguagePolicy::SegmentCandidates) {
        pronunciation_technical_index = detail::build_technical_range_index(pronunciation_document);
        pronunciation_owner_index = detail::build_local_language_owner_index(
            pronunciation_document, *pronunciation_technical_index);
    }
    const bool stress_enabled =
        options.resolve_stress && options.stress_mode != StressMode::Disabled;

    // Dictionary phrases are matched on complete token sequences, longest first, without rescanning output.
    std::vector<const PronunciationDictionary::Entry*> matched_entries;
    const auto spans = detail::token_spans(pronunciation_document);
    // A dictionary rewrite owns trailing source marks, never the replacement.
    const auto dictionary_end = [&](const std::size_t byte_end) {
        auto point = detail::codepoint_index_at_or_after(pronunciation_document, byte_end);
        auto end = byte_end;
        while (point < pronunciation_document.points.size() &&
               detail::text::is_combining_mark(pronunciation_document.points[point].value)) {
            const auto& mark = pronunciation_document.points[point++];
            end = mark.offset + mark.length;
        }
        return end;
    };
    matched_entries.assign(spans.size(), nullptr);
    std::vector<std::string> automatic_replacements(spans.size());
    std::vector<SourcePronunciationRewrite> source_rewrites;
    if ((options.apply_dictionary && options.dictionary) || options.expand_initialisms) {
        struct PhraseCandidate {
            const PronunciationDictionary::Entry* entry = nullptr;
            std::vector<detail::TokenSpan> spans;
        };
        std::vector<PhraseCandidate> phrases;
        if (options.apply_dictionary && options.dictionary) {
            for (const auto& entry : options.dictionary->entries()) {
                if (entry.match == PronunciationDictionary::Match::ExactPhrase)
                    phrases.push_back({&entry, detail::token_spans(entry.pattern)});
            }
        }
        std::string rendered;
        std::size_t cursor = 0;
        for (std::size_t i = 0; i < spans.size();) {
            const PronunciationDictionary::Entry* best = nullptr;
            std::size_t best_end = i;
            for (const auto& phrase : phrases) {
                const auto& entry = *phrase.entry;
                const auto& phrase_spans = phrase.spans;
                if (phrase_spans.empty() || i + phrase_spans.size() > spans.size())
                    continue;
                const auto input_phrase = text.text.substr(
                    spans[i].begin, spans[i + phrase_spans.size() - 1].end - spans[i].begin);
                const auto pattern_phrase =
                    entry.pattern.substr(phrase_spans.front().begin,
                                         phrase_spans.back().end - phrase_spans.front().begin);
                const bool match = input_phrase == pattern_phrase;
                if (match && (!best || phrase_spans.size() > best_end - i)) {
                    best = &entry;
                    best_end = i + phrase_spans.size();
                }
            }
            const auto token = text.text.substr(spans[i].begin, spans[i].end - spans[i].begin);
            if (best) {
                const auto source_end = dictionary_end(spans[best_end - 1].end);
                for (std::size_t j = i; j < best_end; ++j)
                    matched_entries[j] = best;
                rendered.append(text.text, cursor, spans[i].begin - cursor);
                rendered += best->pronunciation;
                const auto phrase_surface =
                    text.text.substr(spans[i].begin, source_end - spans[i].begin);
                result.dictionary_replacements.push_back(
                    {phrase_surface, best->pronunciation, spans[i].begin});
                source_rewrites.push_back({spans[i].begin, source_end, best->pronunciation, true});
                if (options.resolve_stress && options.stress_mode != StressMode::Disabled &&
                    best->stressed_vowel)
                    result.stress_decisions.push_back({phrase_surface,
                                                       best->stressed_vowel,
                                                       true,
                                                       "pronunciation dictionary phrase"});
                cursor = source_end;
                i = best_end;
                continue;
            }
            rendered.append(text.text, cursor, spans[i].begin - cursor);
            const auto* entry = options.apply_dictionary && options.dictionary
                                    ? options.dictionary->find_token(token)
                                    : nullptr;
            if (entry) {
                const auto source_end = dictionary_end(spans[i].end);
                const auto surface = text.text.substr(spans[i].begin, source_end - spans[i].begin);
                matched_entries[i] = entry;
                rendered += entry->pronunciation;
                source_rewrites.push_back({spans[i].begin, source_end, entry->pronunciation, true});
                if (entry->pronunciation != surface)
                    result.dictionary_replacements.push_back(
                        {surface, entry->pronunciation, spans[i].begin});
            } else if (options.expand_initialisms && language == Language::Russian) {
                if (const auto replacement = detail::russian::safe_initialism(token)) {
                    automatic_replacements[i] = *replacement;
                    rendered += *replacement;
                    source_rewrites.push_back({spans[i].begin, spans[i].end, *replacement, false});
                    result.automatic_rewrites.push_back(
                        {token, *replacement, spans[i].begin, "safe Russian initialism", true});
                } else {
                    rendered += token;
                }
            } else {
                rendered += token;
            }
            cursor = entry ? dictionary_end(spans[i].end) : spans[i].end;
            ++i;
        }
        rendered += text.text.substr(cursor);
        result.pronunciation_text = std::move(rendered);
    }

    const auto technical_candidates =
        detail::technical::scan_pronunciation_candidates(result.normalized_text);
    for (const auto& candidate : technical_candidates) {
        const auto begin = candidate.offset;
        const auto end = begin + candidate.length;
        const auto surface =
            std::string_view(result.normalized_text).substr(begin, candidate.length);
        const auto covered =
            std::any_of(source_rewrites.begin(), source_rewrites.end(), [&](const auto& rewrite) {
                return overlaps(rewrite, begin, end);
            });
        if (covered)
            continue;
        const PronunciationDictionary::Entry* dictionary_entry = nullptr;
        if (options.apply_dictionary && options.dictionary)
            dictionary_entry = find_technical_dictionary_entry(*options.dictionary, surface);
        if (dictionary_entry) {
            const auto source_end = dictionary_end(end);
            const auto dictionary_surface =
                result.normalized_text.substr(begin, source_end - begin);
            source_rewrites.push_back({begin, source_end, dictionary_entry->pronunciation, true});
            if (dictionary_entry->pronunciation != dictionary_surface)
                result.dictionary_replacements.push_back(
                    {dictionary_surface, dictionary_entry->pronunciation, begin});
            if (options.resolve_stress && options.stress_mode != StressMode::Disabled &&
                dictionary_entry->stressed_vowel)
                result.stress_decisions.push_back({std::string(surface),
                                                   dictionary_entry->stressed_vowel,
                                                   true,
                                                   "pronunciation dictionary technical token"});
            continue;
        }
        const auto technical_language = technical_language_for(options,
                                                               lexical_has_cyrillic,
                                                               lexical_has_latin,
                                                               begin,
                                                               end,
                                                               pronunciation_owner_index);
        if (!technical_language)
            continue;
        const auto replacement = *technical_language == Language::Russian
                                     ? detail::russian::technical_pronunciation(surface)
                                     : detail::english::technical_pronunciation(surface);
        if (!replacement || *replacement == surface)
            continue;
        source_rewrites.push_back({begin, end, *replacement, false});
        result.automatic_rewrites.push_back(
            {std::string(surface), *replacement, begin, "technical pronunciation default", true});
    }
    if (!source_rewrites.empty()) {
        std::sort(source_rewrites.begin(),
                  source_rewrites.end(),
                  [](const auto& left, const auto& right) {
                      return left.begin < right.begin ||
                             (left.begin == right.begin && left.end > right.end);
                  });
        std::string rendered;
        rendered.reserve(result.normalized_text.size());
        std::size_t cursor = 0;
        for (const auto& rewrite : source_rewrites) {
            if (rewrite.begin < cursor)
                continue;
            rendered.append(result.normalized_text, cursor, rewrite.begin - cursor);
            rendered += rewrite.output;
            cursor = rewrite.end;
        }
        rendered.append(result.normalized_text, cursor, std::string::npos);
        result.pronunciation_text = std::move(rendered);
    }

    const auto& normalized_spans = spans;
    for (std::size_t span_index = 0; span_index < normalized_spans.size(); ++span_index) {
        const auto& span = normalized_spans[span_index];
        const std::string token = result.normalized_text.substr(span.begin, span.end - span.begin);
        WordPronunciation word;
        word.surface = token;
        word.source_offset = span.begin;
        for (std::size_t replacement_index = 0;
             replacement_index < result.dictionary_replacements.size();
             ++replacement_index) {
            const auto& replacement = result.dictionary_replacements[replacement_index];
            const auto replacement_end = replacement.offset + replacement.input.size();
            if (span.begin >= replacement.offset && span.end <= replacement_end) {
                word.dictionary_replacement = replacement_index;
                word.from_dictionary = true;
                if (span.begin == replacement.offset)
                    word.pronunciation = replacement.output;
                break;
            }
        }
        const auto* matched_entry =
            options.dictionary && options.apply_dictionary && span_index < matched_entries.size()
                ? matched_entries[span_index]
                : nullptr;
        if (matched_entry) {
            if (matched_entry->match != PronunciationDictionary::Match::ExactPhrase) {
                word.from_dictionary = true;
                word.pronunciation = matched_entry->pronunciation;
                if (options.resolve_stress && options.stress_mode != StressMode::Disabled)
                    word.stressed_vowel = matched_entry->stressed_vowel;
            }
        }
        if (!matched_entry && span_index < automatic_replacements.size() &&
            !automatic_replacements[span_index].empty()) {
            word.pronunciation = automatic_replacements[span_index];
            word.from_automatic_rewrite = true;
        }
        for (const auto& rewrite : source_rewrites) {
            if (span.begin < rewrite.begin || span.end > rewrite.end)
                continue;
            if (rewrite.dictionary) {
                word.from_dictionary = true;
                word.surface = result.normalized_text.substr(span.begin,
                                                             dictionary_end(span.end) - span.begin);
            } else
                word.from_automatic_rewrite = true;
            if (span.begin == rewrite.begin)
                word.pronunciation = rewrite.output;
            break;
        }
        result.words.push_back(word);
        if (stress_enabled && matched_entry &&
            matched_entry->match == PronunciationDictionary::Match::ExactPhrase)
            continue;
        if (stress_enabled && (options.diagnostics || word.from_dictionary))
            result.stress_decisions.push_back({token,
                                               word.stressed_vowel,
                                               word.from_dictionary,
                                               word.from_dictionary
                                                   ? "pronunciation dictionary"
                                                   : "no deterministic stress rule"});
    }
    if (options.resolve_stress && (options.stress_mode == StressMode::Automatic ||
                                   options.stress_mode == StressMode::AutomaticHomographsOnly)) {
        const auto add_unavailable_warning = [&](std::string message) {
            result.warnings.push_back(
                {WarningCode::AutomaticStressUnavailable, std::move(message), 0, 0});
        };
#if defined(TTS_FRONT_ENABLE_ONNX_STRESS)
        const auto bundle_root = resolve_silero_bundle(options);
        if (!bundle_root) {
            add_unavailable_warning(
                "Automatic stress bundle is not configured (set TTS_FRONT_SILERO_BUNDLE or "
                "TextFrontendOptions::silero_bundle_path)");
        } else {
            const auto deterministic_pronunciation = result.pronunciation_text;
            const auto deterministic_words = result.words;
            const auto deterministic_stress_decisions = result.stress_decisions;
            try {
                struct ProtectedRewrite {
                    std::size_t begin;
                    std::size_t end;
                    std::string output;
                };
                std::vector<ProtectedRewrite> protected_rewrites;
                for (const auto& rewrite : source_rewrites)
                    protected_rewrites.push_back({rewrite.begin, rewrite.end, rewrite.output});
                const bool homographs_only =
                    options.stress_mode == StressMode::AutomaticHomographsOnly;
                if (homographs_only) {
                    // Explicit user accents are already authoritative, including ordinary words.
                    std::size_t rewrite_cursor = 0;
                    for (const auto span : detail::token_spans(pronunciation_document, true)) {
                        while (rewrite_cursor < source_rewrites.size() &&
                               source_rewrites[rewrite_cursor].end <= span.begin)
                            ++rewrite_cursor;
                        if (rewrite_cursor < source_rewrites.size() &&
                            source_rewrites[rewrite_cursor].begin < span.end)
                            continue;
                        const auto surface =
                            result.normalized_text.substr(span.begin, span.end - span.begin);
                        if (surface.find("\xCC\x81") != std::string::npos)
                            protected_rewrites.push_back({span.begin, span.end, surface});
                    }
                    std::sort(protected_rewrites.begin(),
                              protected_rewrites.end(),
                              [](const auto& left, const auto& right) {
                                  return left.begin < right.begin;
                              });
                }

                std::string protected_input;
                std::size_t cursor = 0;
                for (const auto& rewrite : protected_rewrites) {
                    protected_input.append(result.normalized_text, cursor, rewrite.begin - cursor);
                    protected_input.append(rewrite.end - rewrite.begin, '\x01');
                    cursor = rewrite.end;
                }
                protected_input.append(
                    result.normalized_text, cursor, result.normalized_text.size() - cursor);

                const auto backend = impl_->backend_for(*bundle_root);
                const auto semantic = backend->process(protected_input, homographs_only);
                auto automatic_words = result.words;
                auto automatic_stress_decisions = result.stress_decisions;
                for (const auto& word : semantic.words) {
                    const auto span_index =
                        std::find_if(normalized_spans.begin(),
                                     normalized_spans.end(),
                                     [&](const detail::TokenSpan span) {
                                         return span.begin == word.source_offset;
                                     });
                    if (span_index == normalized_spans.end())
                        continue;
                    const auto index =
                        static_cast<std::size_t>(span_index - normalized_spans.begin());
                    if (index >= automatic_words.size() || automatic_words[index].from_dictionary ||
                        automatic_words[index].from_automatic_rewrite)
                        continue;
                    automatic_words[index].pronunciation = word.pronunciation;
                    automatic_words[index].stressed_vowel = word.stressed_vowel;
                    automatic_stress_decisions.push_back({automatic_words[index].surface,
                                                          word.stressed_vowel,
                                                          false,
                                                          "silero " + word.reason});
                }
                auto automatic_pronunciation = semantic.pronunciation_text;
                std::size_t marker_cursor = 0;
                for (const auto& rewrite : protected_rewrites) {
                    const auto marker = std::string(rewrite.end - rewrite.begin, '\x01');
                    const auto marker_position =
                        automatic_pronunciation.find(marker, marker_cursor);
                    if (marker_position == std::string::npos)
                        throw std::runtime_error("Silero backend lost a protected rewrite span");
                    automatic_pronunciation.replace(marker_position, marker.size(), rewrite.output);
                    marker_cursor = marker_position + rewrite.output.size();
                }
                result.words = std::move(automatic_words);
                result.stress_decisions = std::move(automatic_stress_decisions);
                result.pronunciation_text = std::move(automatic_pronunciation);
            } catch (const std::exception& error) {
                result.words = deterministic_words;
                result.stress_decisions = deterministic_stress_decisions;
                result.pronunciation_text = deterministic_pronunciation;
                add_unavailable_warning(std::string("Automatic stress backend unavailable: ") +
                                        error.what());
            }
        }
#else
        add_unavailable_warning(
            "Automatic stress requires a build with TTS_FRONT_ENABLE_ONNX_STRESS=ON");
#endif
    }
    return result;
}

const char* to_string(Language language) noexcept {
    switch (language) {
    case Language::Auto:
        return "auto";
    case Language::Russian:
        return "russian";
    case Language::English:
        return "english";
    }
    return "unknown";
}
const char* to_string(MixedLanguagePolicy policy) noexcept {
    switch (policy) {
    case MixedLanguagePolicy::DominantLanguage:
        return "dominant_language";
    case MixedLanguagePolicy::SegmentCandidates:
        return "segment_candidates";
    }
    return "unknown";
}
const char* to_string(WarningCode code) noexcept {
    switch (code) {
    case WarningCode::InvalidUtf8:
        return "invalid_utf8";
    case WarningCode::UnsupportedLanguage:
        return "unsupported_language";
    case WarningCode::AmbiguousNormalization:
        return "ambiguous_normalization";
    case WarningCode::UnresolvedNumber:
        return "unresolved_number";
    case WarningCode::AutomaticStressUnavailable:
        return "automatic_stress_unavailable";
    case WarningCode::DictionaryParseError:
        return "dictionary_parse_error";
    }
    return "unknown";
}
} // namespace tts_front
