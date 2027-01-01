#include "tts_front.hpp"
#include "tts_front/core/mapped_text.hpp"
#include "tts_front/core/normalization_support.hpp"
#include "tts_front/core/numeric_scanner.hpp"
#include "tts_front/core/utf8_document.hpp"
#include "tts_front/language/russian/admission.hpp"
#include "tts_front/language/russian/mixed_candidates.hpp"
#include "tts_front/normalization/admission.hpp"
#include "tts_front/normalization/mixed_language.hpp"
#include "tts_front/technical/admission.hpp"
#include "tts_front/technical/patterns.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

void benchmark_numeric_scaling() {
    tts_front::TextFrontend frontend;
    tts_front::TextFrontendOptions options;
    options.language = tts_front::Language::English;
    for (const auto count : {1000u, 5000u, 10000u, 20000u}) {
        std::string text;
        text.reserve(static_cast<std::size_t>(count) * 2);
        for (unsigned int index = 0; index < count; ++index) {
            if (index != 0)
                text.push_back(' ');
            text.push_back('1');
        }
        const auto begin = std::chrono::steady_clock::now();
        const auto result = frontend.process(text, options);
        const auto elapsed =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
        std::cout << count << " numeric tokens, " << elapsed << " s, "
                  << (elapsed / static_cast<double>(count) * 1e6) << " us/token\n";
        if (result.normalized_text.empty())
            std::cerr << "unexpected empty normalization result\n";
    }
}

void benchmark_technical_contiguous_numeric_scaling() {
    for (const unsigned int count : {5000u, 10000u, 20000u}) {
        const std::string text(count, '1');
        std::vector<tts_front::TextWarning> warnings;
        tts_front::detail::WarningSink warning_sink{warnings, {}};
        auto mapped =
            tts_front::detail::MappedText::from_original(text, &warning_sink.preserved_ranges);
        tts_front::detail::ProtectedSpans protected_spans;
        const auto begin = std::chrono::steady_clock::now();
        mapped = tts_front::detail::technical::protect_numeric_candidates(
            std::move(mapped), warning_sink, protected_spans);
        const auto elapsed =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
        std::cout << count << " contiguous technical digits, " << elapsed << " s, "
                  << (elapsed / static_cast<double>(count) * 1e6) << " us/digit\n";
        if (mapped.text != text)
            std::cerr << "unexpected technical admission edit\n";
    }
}

void benchmark_currency_prefix_scaling() {
    for (const unsigned int count : {1000u, 5000u, 10000u, 20000u}) {
        std::string text;
        text.reserve(static_cast<std::size_t>(count) * 10);
        for (unsigned int index = 0; index < count; ++index) {
            if (index != 0)
                text.push_back(' ');
            text += "$-1 /2";
        }
        std::vector<tts_front::TextWarning> warnings;
        tts_front::detail::WarningSink warning_sink{warnings, {}};
        auto mapped =
            tts_front::detail::MappedText::from_original(text, &warning_sink.preserved_ranges);
        tts_front::detail::ProtectedSpans protected_spans;
        const auto begin = std::chrono::steady_clock::now();
        mapped = tts_front::detail::technical::protect_numeric_candidates(
            std::move(mapped), warning_sink, protected_spans);
        const auto elapsed =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
        std::cout << count << " prefixed currency candidates, " << elapsed << " s, "
                  << (elapsed / static_cast<double>(count) * 1e6) << " us/candidate\n";
        if (warnings.size() != count)
            std::cerr << "unexpected currency-prefix warning count: " << warnings.size() << "\n";
    }
}

bool benchmark_warning_sink_scaling() {
    constexpr std::array<unsigned int, 3> counts = {20000u, 100000u, 200000u};
    std::array<double, counts.size()> elapsed_seconds{};
    for (std::size_t sample = 0; sample < counts.size(); ++sample) {
        const auto count = counts[sample];
        std::vector<tts_front::TextWarning> warnings;
        warnings.reserve(count);
        tts_front::detail::WarningSink warning_sink{warnings, {}};
        const auto begin = std::chrono::steady_clock::now();
        for (unsigned int index = 0; index < count; ++index) {
            const tts_front::detail::SourceRange source{static_cast<std::size_t>(index) * 4, 3};
            warning_sink.add(
                tts_front::WarningCode::UnresolvedNumber, "Malformed numeric candidate", source);
            warning_sink.add(tts_front::WarningCode::UnresolvedNumber,
                             "Duplicate malformed numeric candidate",
                             source);
        }
        elapsed_seconds[sample] =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
        std::cout << count << " malformed candidate warnings, " << elapsed_seconds[sample] << " s, "
                  << (elapsed_seconds[sample] / static_cast<double>(count) * 1e6)
                  << " us/candidate\n";
        if (warnings.size() != count) {
            std::cerr << "unexpected deduplicated warning count: " << warnings.size() << "\n";
            return false;
        }
    }
    for (std::size_t sample = 1; sample < counts.size(); ++sample) {
        const auto input_ratio =
            static_cast<double>(counts[sample]) / static_cast<double>(counts[sample - 1]);
        const auto time_ratio = elapsed_seconds[sample] / elapsed_seconds[sample - 1];
        std::cout << "warning scaling slope " << counts[sample - 1] << "->" << counts[sample]
                  << ": " << time_ratio << "x time for " << input_ratio << "x candidates\n";
        if (time_ratio > input_ratio * 3.0) {
            std::cerr << "warning scaling exceeded the allowed slope\n";
            return false;
        }
    }
    return true;
}

std::size_t count_occurrences(const std::string_view text, const std::string_view needle) {
    std::size_t count = 0;
    std::size_t offset = 0;
    while ((offset = text.find(needle, offset)) != std::string_view::npos) {
        ++count;
        offset += needle.size();
    }
    return count;
}

bool benchmark_document_pipeline_scaling() {
    constexpr std::array<unsigned int, 3> counts = {250u, 1000u, 2000u};
    std::array<double, counts.size()> elapsed_seconds{};
    tts_front::TextFrontend frontend;
    tts_front::TextFrontendOptions options;
    options.mixed_language_policy = tts_front::MixedLanguagePolicy::SegmentCandidates;
    options.cleanup_spacing = false;
    constexpr std::string_view segment = "Сборка 2 kg RTX-4090 цена 2,500 руб. Use $1 #2.";
    for (std::size_t sample = 0; sample < counts.size(); ++sample) {
        const auto count = counts[sample];
        std::string text;
        text.reserve((segment.size() + 1) * count);
        for (unsigned int index = 0; index < count; ++index) {
            if (index != 0)
                text.push_back('\n');
            text += segment;
        }
        const auto begin = std::chrono::steady_clock::now();
        const auto result = frontend.process(text, options);
        elapsed_seconds[sample] =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
        std::cout << count << " mixed/malformed document segments, " << elapsed_seconds[sample]
                  << " s, " << (elapsed_seconds[sample] / static_cast<double>(count) * 1e6)
                  << " us/segment\n";
        if (result.original_text != text || result.normalized_text.empty() ||
            count_occurrences(result.normalized_text, "kilogram") != count ||
            count_occurrences(result.normalized_text, "RTX-4090") != count) {
            std::cerr << "unexpected document-pipeline normalization result\n";
            return false;
        }
        const auto unresolved = static_cast<std::size_t>(
            std::count_if(result.warnings.begin(),
                          result.warnings.end(),
                          [](const tts_front::TextWarning& warning) {
                              return warning.code == tts_front::WarningCode::UnresolvedNumber;
                          }));
        const auto ambiguous = static_cast<std::size_t>(
            std::count_if(result.warnings.begin(),
                          result.warnings.end(),
                          [](const tts_front::TextWarning& warning) {
                              return warning.code == tts_front::WarningCode::AmbiguousNormalization;
                          }));
        if (unresolved != static_cast<std::size_t>(count) * 2 || ambiguous != 1) {
            std::cerr << "unexpected document-pipeline warning counts: " << unresolved
                      << " unresolved, " << ambiguous << " ambiguous\n";
            return false;
        }
    }
    for (std::size_t sample = 1; sample < counts.size(); ++sample) {
        const auto input_ratio =
            static_cast<double>(counts[sample]) / static_cast<double>(counts[sample - 1]);
        const auto time_ratio = elapsed_seconds[sample] / elapsed_seconds[sample - 1];
        std::cout << "document scaling slope " << counts[sample - 1] << "->" << counts[sample]
                  << ": " << time_ratio << "x time for " << input_ratio << "x segments\n";
        if (time_ratio > input_ratio * 3.0) {
            std::cerr << "document pipeline scaling exceeded the allowed slope\n";
            return false;
        }
    }
    return true;
}

void benchmark_russian_genitive_scaling() {
    tts_front::TextFrontend frontend;
    tts_front::TextFrontendOptions options;
    options.language = tts_front::Language::Russian;
    for (const unsigned int count : {1000u, 2000u, 5000u, 10000u, 40000u, 80000u}) {
        std::string text;
        text.reserve(static_cast<std::size_t>(count) * 18);
        for (unsigned int index = 0; index < count; ++index) {
            if (index != 0)
                text.push_back(' ');
            text += "после 2 попыток";
        }
        const auto begin = std::chrono::steady_clock::now();
        const auto result = frontend.process(text, options);
        const auto elapsed =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
        std::cout << count << " Russian genitive candidates, " << elapsed << " s, "
                  << (elapsed / static_cast<double>(count) * 1e6) << " us/candidate\n";
        if (result.normalized_text.empty() || result.warnings.size() != 0)
            std::cerr << "unexpected genitive benchmark result\n";
    }
}

void benchmark_candidate_surface_scaling() {
    for (const unsigned int count : {5000u, 10000u, 20000u}) {
        const std::string text(count, '1');
        const tts_front::detail::Utf8Document document(text);
        const auto begin = std::chrono::steady_clock::now();
        const auto surface = tts_front::detail::scan_candidate_surface(
            document, 0, tts_front::detail::CandidateSurfaceKind::Numeric);
        const auto elapsed =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
        std::cout << count << " candidate-surface digits, " << elapsed << " s, "
                  << (elapsed / static_cast<double>(count) * 1e6) << " us/digit\n";
        if (!surface.valid() || surface.end != document.points.size())
            std::cerr << "unexpected candidate surface boundary\n";
    }
}

void benchmark_mixed_candidate_scaling() {
    tts_front::TextFrontend frontend;
    tts_front::TextFrontendOptions options;
    options.mixed_language_policy = tts_front::MixedLanguagePolicy::SegmentCandidates;
    for (const unsigned int count : {1000u, 5000u, 10000u, 20000u}) {
        std::string text;
        text.reserve(static_cast<std::size_t>(count) * 40);
        for (unsigned int index = 0; index < count; ++index) {
            if (index != 0)
                text.push_back(' ');
            text += "сборка ";
            text += std::to_string(index % 10 + 1);
            text += " kg Build ";
            text += std::to_string((index + 1) % 10 + 1);
            text += " kg";
        }
        const auto begin = std::chrono::steady_clock::now();
        const auto result = frontend.process(text, options);
        const auto elapsed =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
        std::cout << count << " mixed candidates, " << elapsed << " s, "
                  << (elapsed / static_cast<double>(count) * 1e6) << " us/candidate\n";
        if (count == 20000)
            std::cout << "mixed warnings: " << result.warnings.size() << "\n";
        if (result.normalized_text.empty() ||
            result.normalized_text.find("kilogram") == std::string::npos)
            std::cerr << "unexpected mixed typed-candidate normalization result\n";
    }
}

void benchmark_technical_heavy_scaling() {
    tts_front::TextFrontend frontend;
    tts_front::TextFrontendOptions options;
    options.mixed_language_policy = tts_front::MixedLanguagePolicy::SegmentCandidates;
    options.cleanup_spacing = false;
    for (const unsigned int count : {1000u, 5000u, 10000u, 20000u}) {
        std::string text;
        text.reserve(static_cast<std::size_t>(count) * 24);
        for (unsigned int index = 0; index < count; ++index) {
            if (index != 0)
                text.push_back(' ');
            text += "тест RTX ";
            text += std::to_string(index % 4096);
            text += " 2 kg";
        }
        const auto begin = std::chrono::steady_clock::now();
        const auto result = frontend.process(text, options);
        const auto elapsed =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
        std::cout << count << " technical-heavy candidates, " << elapsed << " s, "
                  << (elapsed / static_cast<double>(count) * 1e6) << " us/candidate\n";
        if (result.normalized_text.empty())
            std::cerr << "unexpected empty technical-heavy result\n";
    }
}

bool benchmark_technical_ownership_scaling() {
    constexpr std::array<unsigned int, 4> counts = {1000u, 5000u, 10000u, 20000u};
    std::array<double, counts.size()> elapsed_seconds{};
    for (std::size_t sample = 0; sample < counts.size(); ++sample) {
        const auto count = counts[sample];
        std::string text;
        text.reserve(static_cast<std::size_t>(count) * 24);
        for (unsigned int index = 0; index < count; ++index) {
            if (index != 0)
                text.push_back(' ');
            text += "Тест RTX 4090 and";
        }
        const tts_front::detail::Utf8Document document(text);
        const auto technical_index = tts_front::detail::build_technical_range_index(document);
        const auto candidates = tts_front::detail::technical::scan_pronunciation_candidates(text);
        const auto begin = std::chrono::steady_clock::now();
        const auto owner_index =
            tts_front::detail::build_local_language_owner_index(document, technical_index);
        std::size_t owned = 0;
        for (const auto& candidate : candidates) {
            if (tts_front::detail::detect_local_language(
                    candidate.offset, candidate.offset + candidate.length, owner_index))
                ++owned;
        }
        elapsed_seconds[sample] =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
        std::cout << count << " technical ownership candidates, " << elapsed_seconds[sample]
                  << " s, " << (elapsed_seconds[sample] / static_cast<double>(count) * 1e6)
                  << " us/candidate\n";
        if (candidates.size() != count || owned != count) {
            std::cerr << "unexpected technical ownership result\n";
            return false;
        }
    }
    for (std::size_t sample = 1; sample < counts.size(); ++sample) {
        const auto input_ratio =
            static_cast<double>(counts[sample]) / static_cast<double>(counts[sample - 1]);
        const auto time_ratio = elapsed_seconds[sample] / elapsed_seconds[sample - 1];
        std::cout << "technical ownership scaling " << counts[sample - 1] << "->" << counts[sample]
                  << ": " << time_ratio << "x time for " << input_ratio << "x candidates\n";
        if (time_ratio > input_ratio * 3.0) {
            std::cerr << "technical ownership scaling exceeded the allowed slope\n";
            return false;
        }
    }
    return true;
}

bool benchmark_cardinal_source_scaling() {
    using namespace tts_front::detail;
    constexpr std::array<unsigned int, 4> counts = {800u, 1600u, 3200u, 6400u};
    constexpr std::string_view phrase = "2 задачи";
    for (const auto connector : {std::string_view(" / "),
                                 std::string_view(" # "),
                                 std::string_view("./ "),
                                 std::string_view(":# "),
                                 std::string_view(",% "),
                                 std::string_view("; ")}) {
        std::array<MappedText, counts.size()> sources;
        for (std::size_t size = 0; size < counts.size(); ++size) {
            const auto count = counts[size];
            std::string text;
            text.reserve((phrase.size() + connector.size()) * count);
            for (unsigned int item = 0; item < count; ++item) {
                if (item != 0)
                    text += connector;
                text += phrase;
            }
            sources[size] = MappedText::from_original(text, nullptr);
        }
        std::array<double, counts.size()> timings{};
        // Largest first: warm large allocations before comparing smaller inputs.
        for (std::size_t size = counts.size(); size-- > 0;) {
            const auto count = counts[size];
            const auto& source = sources[size];
            const auto expected = connector == "; " || connector == ",% " ? count : 1u;
            const SourceRange last{source.text.size() - phrase.size(), 1};
            const auto warm = build_cardinal_source_index(source);
            if (warm.ranges.size() != expected || !warm.contains(last)) {
                std::cerr << "unexpected cardinal source index\n";
                return false;
            }
            std::array<double, 3> samples{};
            for (auto& sample : samples) {
                const auto begin = std::chrono::steady_clock::now();
                unsigned int repetitions = 0;
                double elapsed = 0;
                do {
                    const auto index = build_cardinal_source_index(source);
                    if (index.ranges.size() != expected || !index.contains(last)) {
                        std::cerr << "unexpected cardinal source index\n";
                        return false;
                    }
                    ++repetitions;
                    elapsed =
                        std::chrono::duration<double>(std::chrono::steady_clock::now() - begin)
                            .count();
                } while (elapsed < 0.04);
                sample = elapsed / repetitions;
            }
            std::sort(samples.begin(), samples.end());
            timings[size] = samples[1];
        }
        double previous = 0;
        double log_slope = 0;
        for (std::size_t size = 0; size < counts.size(); ++size) {
            const auto count = counts[size];
            const auto elapsed = timings[size];
            std::cout << count << " cardinal origins, connector [" << connector << "], " << elapsed
                      << " s, slope " << (previous > 0 ? elapsed / previous : 0) << "x\n";
            // Log-time fit at x=0,1,2,3: mean x=1.5, sum of squared deviations=5.
            log_slope += (static_cast<double>(size) - 1.5) * std::log(elapsed) / 5.0;
            previous = elapsed;
        }
        const auto doubling_slope = std::exp(log_slope);
        std::cout << "cardinal source fitted doubling slope: " << doubling_slope << "x\n";
        if (doubling_slope > 3.25) {
            std::cerr << "cardinal source index exceeded the allowed doubling slope\n";
            return false;
        }
    }
    return true;
}

bool benchmark_technical_scan_scaling() {
    using namespace tts_front;
    using namespace tts_front::detail;
    constexpr std::array<unsigned int, 4> counts = {1000u, 2000u, 4000u, 8000u};
    const TextFrontend frontend;
    for (const std::string_view load :
         {"identifier-scanner", "admission-scanner", "letters", "url", "identifier"}) {
        const bool scanner = load == "identifier-scanner" || load == "admission-scanner";
        for (int mode = 0; mode != (scanner ? 1 : 4); ++mode) {
            TextFrontendOptions options;
            options.language = mode == 0   ? Language::Russian
                               : mode == 1 ? Language::English
                                           : Language::Auto;
            if (mode == 3)
                options.mixed_language_policy = MixedLanguagePolicy::SegmentCandidates;
            std::array<double, counts.size()> timings{};
            for (std::size_t size = counts.size(); size-- > 0;) {
                const auto input = (load == "url"          ? "https://example.com/"
                                    : load == "identifier" ? "a-"
                                                           : "") +
                                   std::string(counts[size], 'a');
                const auto run = [&] {
                    if (scanner)
                        return technical::scan_pattern_ranges(
                                   input,
                                   load == "identifier-scanner"
                                       ? technical::Pattern::Identifier
                                       : technical::Pattern::NumericPercent)
                            .empty();
                    const auto output = frontend.process(input, options);
                    return output.original_text == input && output.normalized_text == input &&
                           output.pronunciation_text == input && output.warnings.empty() &&
                           output.automatic_rewrites.empty();
                };
                if (!run())
                    return false;
                std::array<double, 3> samples{};
                for (auto& sample : samples) {
                    const auto start = std::chrono::steady_clock::now();
                    unsigned int repetitions = 0;
                    double elapsed = 0;
                    do {
                        if (!run())
                            return false;
                        ++repetitions;
                        elapsed =
                            std::chrono::duration<double>(std::chrono::steady_clock::now() - start)
                                .count();
                    } while (elapsed < 0.035);
                    sample = elapsed / repetitions;
                }
                std::sort(samples.begin(), samples.end());
                timings[size] = samples[1];
            }
            double log_slope = 0;
            for (std::size_t size = 0; size < counts.size(); ++size) {
                std::cout << load << " mode=" << mode << " bytes=" << counts[size]
                          << " seconds=" << timings[size] << '\n';
                log_slope += (static_cast<double>(size) - 1.5) * std::log(timings[size]) / 5.0;
            }
            const auto doubling = std::exp(log_slope);
            std::cout << "technical scan fitted doubling slope: " << doubling << "x\n";
            if (doubling > 3.25)
                return false;
        }
    }
    return true;
}

bool benchmark_russian_typed_scaling() {
    using namespace tts_front;
    using namespace tts_front::detail;
    using namespace tts_front::detail::russian;
    constexpr std::array<unsigned int, 5> counts = {500u, 1000u, 2000u, 4000u, 8000u};
    constexpr std::string_view plain_genitive = "после 2 попыток. ";
    constexpr std::string_view typed_genitive = "после 2 попыток. после 2 кг. ";
    constexpr std::string_view spoken_genitive = "после двух попыток. ";
    constexpr std::string_view mixed = "Report: 2 кгx. ";
    constexpr auto mixed_number_begin = std::string_view{"Report: "}.size();
    constexpr std::string_view mixed_candidate = "2 кгx";
    constexpr std::string_view measurement = "2 кг";
    constexpr std::string_view currency_block = "+1руб";
    constexpr std::string_view exponent_suffix = " 2 кг; 2 руб.; +2 руб.";
    constexpr std::string_view bounded_exponent = "1e+x; текст. стоп! ";
    const TextFrontend frontend;
    const auto repeat = [](const std::string_view block, const unsigned int count) {
        std::string input;
        input.reserve(block.size() * count);
        for (unsigned int index = 0; index != count; ++index)
            input += block;
        return input;
    };
    const auto one_range = [](const std::vector<SourceRange>& ranges,
                              const std::size_t offset,
                              const std::size_t length) {
        return ranges.size() == 1 && ranges.front().offset == offset &&
               ranges.front().length == length;
    };
    const auto sample = [&](const std::string_view load, const unsigned int size) {
        std::string input, expected;
        if (load.substr(0, 14) == "currency-chain") {
            input = repeat(currency_block, size);
        } else if (load == "unit-chain-public") {
            input = repeat("1кг/", size - 1) + "1кг";
        } else if (load.substr(0, 6) == "groups") {
            input = "1" + repeat(" 001", size);
            if (load == "groups-embedded")
                input += " ₽";
            else if (load == "groups-valid")
                input += ",5 ₽";
            else if (load == "groups-malformed")
                input += ",1,234 руб.";
        } else if (load == "marks")
            input = std::string(measurement) + repeat("\xCC\x81", size);
        else if (load == "lexical")
            input = "2 " + std::string(size, 'a') + "; 2 кг";
        else if (load == "digits")
            input = std::string(size, '9') + "e+x " + std::string(size, '9') + ",25 кг";
        else if (load == "exponents")
            input = repeat("1e+x", size) + std::string(exponent_suffix);
        else if (load == "exponents-public") {
            // Separate tails here to exclude the inherited combining-suffix pass's
            // repeated traversal of a single unbroken exponent chain.
            input = repeat(bounded_exponent, size);
            input.pop_back();
        } else if (load == "genitive")
            input = repeat(typed_genitive, size);
        else if (load == "genitive-public") {
            input = repeat(plain_genitive, size);
            expected = repeat(spoken_genitive, size);
            input.pop_back();
            expected.pop_back();
        } else if (load == "mixed-malformed" || load == "mixed-public") {
            input = repeat(mixed, size);
            input.pop_back();
        } else
            input = "v1." + std::string(size, '1');

        const Utf8Document document(input);
        const auto run = [&] {
            if (load == "currency-chain-raw") {
                const auto ranges = scan_unsupported_currency_cores(document);
                if (ranges.size() != size)
                    return false;
                for (std::size_t n = 0; n != ranges.size(); ++n)
                    if (ranges[n].offset != n * currency_block.size() ||
                        ranges[n].length != currency_block.size())
                        return false;
                return true;
            }
            if (load == "currency-chain-expanded")
                return one_range(scan_unsupported_currency(document), 0, input.size());
            if (load.substr(0, 6) == "groups") {
                const auto ranges = scan_unsupported_currency(document);
                if (load == "groups-embedded") {
                    constexpr auto tail = std::string_view{"001 ₽"}.size();
                    return one_range(ranges, input.size() - tail, tail);
                }
                if (load == "groups-malformed") {
                    constexpr auto tail = std::string_view{"1,234 руб."}.size();
                    return one_range(ranges, input.size() - tail, tail);
                }
                if (load == "groups-valid")
                    return one_range(ranges, 0, input.size());
                return ranges.empty();
            }
            if (load == "marks")
                return one_range(scan_admission_measurements(document), 0, measurement.size());
            if (load == "lexical")
                return one_range(scan_admission_measurements(document),
                                 input.size() - measurement.size(),
                                 measurement.size());
            if (load == "digits") {
                const std::size_t second = size + 4;
                return one_range(
                    scan_admission_measurements(document), second, input.size() - second);
            }
            if (load == "exponents") {
                const auto suffix_begin = input.size() - exponent_suffix.size();
                const auto currencies = scan_admission_currencies(document);
                constexpr auto currency_size = std::string_view{"2 руб."}.size();
                return one_range(scan_admission_measurements(document),
                                 suffix_begin + 1,
                                 measurement.size()) &&
                       currencies.size() == 2 &&
                       currencies[0].offset == suffix_begin + std::string_view{" 2 кг; "}.size() &&
                       currencies[0].length == currency_size &&
                       currencies[1].offset == input.size() - currency_size &&
                       currencies[1].length == currency_size &&
                       one_range(scan_unsupported_currency(document),
                                 input.size() - currency_size - 1,
                                 currency_size + 1);
            }
            if (load == "genitive") {
                std::size_t count = 0;
                for (std::size_t point = 0; point != document.points.size(); ++point) {
                    if (document.points[point].value != '2')
                        continue;
                    const auto end =
                        count % 2 == 0 ? 0 : document.points[point].offset + measurement.size();
                    if (classify_genitive_surface(document, point, false).end != end)
                        return false;
                    ++count;
                }
                return count == 2 * size;
            }
            if (load == "mixed-malformed") {
                const auto matches = mixed_language_rules().scan_malformed(document, {});
                if (matches.size() != size)
                    return false;
                for (std::size_t index = 0; index != matches.size(); ++index) {
                    const auto begin = index * mixed.size() + mixed_number_begin;
                    if (matches[index].begin != begin ||
                        matches[index].end != begin + mixed_candidate.size() ||
                        matches[index].value != mixed_candidate)
                        return false;
                }
                return true;
            }

            TextFrontendOptions options;
            options.language = Language::Russian;
            if (load == "mixed-public" || load == "currency-chain-segment") {
                options.language = Language::Auto;
                options.mixed_language_policy = MixedLanguagePolicy::SegmentCandidates;
            }
            const auto result = frontend.process(input, options);
            const auto& text = load == "genitive-public" ? expected : input;
            if (result.original_text != input || result.normalized_text != text ||
                result.pronunciation_text != text)
                return false;
            if (load == "currency-chain-public" || load == "unit-chain-public" ||
                load == "currency-chain-segment") {
                if (result.warnings.size() != 1)
                    return false;
                const auto& warning = result.warnings.front();
                return warning.code == WarningCode::UnresolvedNumber && warning.offset == 0 &&
                       warning.length == input.size() &&
                       warning.message ==
                           (load == "currency-chain-segment"
                                ? "Unsupported mixed-language numeric candidate"
                                : "Unsupported numeric-like candidate preserved verbatim");
            }
            if (load == "exponents-public") {
                constexpr auto length = std::string_view{"1e+x; текст"}.size();
                if (result.warnings.size() != size)
                    return false;
                for (std::size_t index = 0; index != size; ++index) {
                    const auto& warning = result.warnings[index];
                    if (warning.code != WarningCode::UnresolvedNumber ||
                        warning.offset != index * bounded_exponent.size() ||
                        warning.length != length ||
                        warning.message != "Unsupported numeric-like candidate preserved verbatim")
                        return false;
                }
                return true;
            }
            if (load != "mixed-public")
                return result.warnings.empty();
            if (result.warnings.size() != size + 1 ||
                result.warnings.front().code != WarningCode::AmbiguousNormalization ||
                result.warnings.front().offset != 0 ||
                result.warnings.front().length != input.size())
                return false;
            for (std::size_t index = 0; index != size; ++index) {
                const auto& warning = result.warnings[index + 1];
                if (warning.code != WarningCode::UnresolvedNumber ||
                    warning.offset != index * mixed.size() + mixed_number_begin ||
                    warning.length != mixed_candidate.size())
                    return false;
            }
            return true;
        };
        if (!run())
            return -1.0;
        std::array<double, 3> samples{};
        for (auto& value : samples) {
            const auto start = std::chrono::steady_clock::now();
            unsigned int repetitions = 0;
            double elapsed = 0;
            do {
                if (!run())
                    return -1.0;
                ++repetitions;
                elapsed =
                    std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
            } while (elapsed < 0.035);
            value = elapsed / repetitions;
        }
        std::sort(samples.begin(), samples.end());
        return samples[1];
    };
    bool passed = true;
    for (const std::string_view load : {"currency-chain-raw",
                                        "currency-chain-expanded",
                                        "currency-chain-public",
                                        "currency-chain-segment",
                                        "unit-chain-public",
                                        "groups",
                                        "groups-embedded",
                                        "groups-valid",
                                        "groups-malformed",
                                        "marks",
                                        "lexical",
                                        "digits",
                                        "exponents",
                                        "exponents-public",
                                        "genitive",
                                        "genitive-public",
                                        "mixed-malformed",
                                        "mixed-public",
                                        "version"}) {
        std::array<double, counts.size()> timings{};
        for (std::size_t index = counts.size(); index-- > 0;) {
            timings[index] = sample(load, counts[index]);
            if (timings[index] < 0) {
                std::cerr << "unexpected Russian typed " << load << " result at size "
                          << counts[index] << '\n';
                return false;
            }
        }
        double slope = 0;
        for (std::size_t index = 0; index != counts.size(); ++index) {
            std::cout << "russian typed " << load << " size=" << counts[index]
                      << " seconds=" << timings[index] << '\n';
            // Log-time fit at x=0,1,2,3,4: mean x=2, sum of squared deviations=10.
            slope += (static_cast<double>(index) - 2.0) * std::log(timings[index]) / 10.0;
        }
        const auto doubling = std::exp(slope);
        std::cout << "russian typed " << load << " fitted doubling slope: " << doubling << "x\n";
        if (doubling > 3.25) {
            std::cerr << "Russian typed " << load << " exceeded the allowed doubling slope\n";
            passed = false;
        }
    }
    return passed;
}

bool benchmark_ascii_email_scaling() {
    using namespace tts_front::detail;
    constexpr std::array<unsigned int, 4> counts = {1000u, 2000u, 4000u, 8000u};
    const auto pattern = technical::Pattern::Email;
    for (const auto suffix :
         {std::string_view(""), std::string_view("@localhost"), std::string_view("@example.com")}) {
        std::array<double, counts.size()> timings{};
        for (std::size_t size = counts.size(); size-- > 0;) {
            const auto text = std::string(counts[size], '7') + std::string(suffix);
            const std::size_t expected = suffix == "@example.com" ? 1 : 0;
            const auto warm = technical::scan_pattern_ranges(text, pattern);
            if (warm.size() != expected ||
                (expected != 0 &&
                 (warm.front().offset != 0 || warm.front().length != text.size()))) {
                std::cerr << "unexpected ASCII email ranges\n";
                return false;
            }
            std::array<double, 3> samples{};
            for (auto& sample : samples) {
                const auto begin = std::chrono::steady_clock::now();
                unsigned int repetitions = 0;
                double elapsed = 0;
                do {
                    const auto ranges = technical::scan_pattern_ranges(text, pattern);
                    if (ranges.size() != expected ||
                        (expected != 0 &&
                         (ranges.front().offset != 0 || ranges.front().length != text.size()))) {
                        std::cerr << "unexpected ASCII email ranges\n";
                        return false;
                    }
                    ++repetitions;
                    elapsed =
                        std::chrono::duration<double>(std::chrono::steady_clock::now() - begin)
                            .count();
                } while (elapsed < 0.04);
                sample = elapsed / repetitions;
            }
            std::sort(samples.begin(), samples.end());
            timings[size] = samples[1];
        }
        double log_slope = 0;
        for (std::size_t size = 0; size < counts.size(); ++size) {
            std::cout << counts[size] << " ASCII email local bytes, suffix [" << suffix << "], "
                      << timings[size] << " s\n";
            log_slope += (static_cast<double>(size) - 1.5) * std::log(timings[size]) / 5.0;
        }
        const auto doubling_slope = std::exp(log_slope);
        std::cout << "ASCII email fitted doubling slope: " << doubling_slope << "x\n";
        if (doubling_slope > 3.25) {
            std::cerr << "ASCII email scan exceeded the allowed doubling slope\n";
            return false;
        }
    }
    return true;
}

bool benchmark_signed_colon_scaling() {
    using namespace tts_front::detail;
    constexpr std::array<unsigned int, 4> counts = {1000u, 2000u, 4000u, 8000u};
    constexpr std::size_t numeric_offset = std::string_view("OpenAI:").size();
    bool passed = true;
    for (const auto load : {std::string_view("whitespace"),
                            std::string_view("digit-run"),
                            std::string_view("unsigned-chain"),
                            std::string_view("numeric-colon-chain"),
                            std::string_view("long-numeric-owner"),
                            std::string_view("invalid-exponent-owner"),
                            std::string_view("signed-semicolon"),
                            std::string_view("signed-slash"),
                            std::string_view("signed-marked-groups")}) {
        const std::string_view phrase =
            load == "signed-marked-groups" ? "OpenAI:−2 002́ 003 задачи" : "OpenAI:−2 задачи";
        const bool signed_candidates =
            load == "signed-semicolon" || load == "signed-slash" || load == "signed-marked-groups";
        const std::string_view separator = load == "signed-slash" ? " / " : "; ";
        std::array<std::string, counts.size()> inputs;
        for (std::size_t size = 0; size < counts.size(); ++size) {
            auto& input = inputs[size];
            const auto count = counts[size];
            if (load == "whitespace") {
                input.assign(static_cast<std::size_t>(count) * 32, ' ');
            } else if (load == "digit-run") {
                input.assign(count, '2');
            } else if (load == "numeric-colon-chain" || load == "long-numeric-owner") {
                input.assign(load == "long-numeric-owner" ? count : 1u, '1');
                for (unsigned int item = 0; item < count; ++item)
                    input += ":-2";
            } else if (load == "invalid-exponent-owner") {
                for (unsigned int item = 0; item < count; ++item)
                    input += "1e:-2!";
            } else {
                const auto unit = signed_candidates ? phrase : std::string_view("2");
                const auto connector = signed_candidates ? separator : std::string_view("/");
                input.reserve((unit.size() + connector.size()) * count);
                for (unsigned int item = 0; item < count; ++item) {
                    if (item != 0)
                        input += connector;
                    input += unit;
                }
            }
        }
        const auto run = [&](const std::size_t size, const bool check_spans) {
            const auto& input = inputs[size];
            std::vector<tts_front::TextWarning> warnings;
            WarningSink sink{warnings, {}};
            const Utf8Document document(input);
            const auto index = build_technical_range_index(document);
            const auto output = MappedText::from_original(input, &sink.preserved_ranges);
            protect_signed_colon_candidates(output, document, sink, index.admission_barriers);
            const auto source = output.source_range(0, output.text.size());
            const auto expected_warnings = signed_candidates ? counts[size] : 0u;
            if (output.text != input || source.offset != 0 || source.length != input.size() ||
                warnings.size() != expected_warnings) {
                std::cerr << "unexpected signed-colon admission result for " << load << '\n';
                return false;
            }
            if (check_spans) {
                for (std::size_t item = 0; item < warnings.size(); ++item) {
                    const auto& warning = warnings[item];
                    const auto offset = item * (phrase.size() + separator.size()) + numeric_offset;
                    if (warning.code != tts_front::WarningCode::UnresolvedNumber ||
                        warning.offset != offset ||
                        warning.length != phrase.size() - numeric_offset ||
                        !sink.preserved_ranges.overlaps({warning.offset, warning.length})) {
                        std::cerr << "unexpected signed-colon source span for " << load << '\n';
                        return false;
                    }
                }
            }
            return true;
        };
        std::array<double, counts.size()> timings{};
        // Largest first avoids comparing a cold large allocation with warm small inputs.
        for (std::size_t size = counts.size(); size-- > 0;) {
            if (!run(size, true))
                return false;
            std::array<double, 3> samples{};
            for (auto& sample : samples) {
                const auto begin = std::chrono::steady_clock::now();
                unsigned int repetitions = 0;
                double elapsed = 0;
                do {
                    if (!run(size, false))
                        return false;
                    ++repetitions;
                    elapsed =
                        std::chrono::duration<double>(std::chrono::steady_clock::now() - begin)
                            .count();
                } while (elapsed < 0.035);
                sample = elapsed / repetitions;
            }
            std::sort(samples.begin(), samples.end());
            timings[size] = samples[1];
        }
        double previous = 0;
        double log_slope = 0;
        for (std::size_t size = 0; size < counts.size(); ++size) {
            const auto elapsed = timings[size];
            std::cout << counts[size] << " signed-colon load units [" << load << "], " << elapsed
                      << " s, slope " << (previous > 0 ? elapsed / previous : 0) << "x\n";
            log_slope += (static_cast<double>(size) - 1.5) * std::log(elapsed) / 5.0;
            previous = elapsed;
        }
        const auto doubling_slope = std::exp(log_slope);
        std::cout << "signed-colon fitted doubling slope [" << load << "]: " << doubling_slope
                  << "x\n";
        if (!(doubling_slope < 3.25)) {
            std::cerr << "signed-colon admission exceeded the allowed doubling slope\n";
            passed = false;
        }
    }
    return passed;
}

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--technical-scan-scaling")
        return benchmark_technical_scan_scaling() ? EXIT_SUCCESS : EXIT_FAILURE;
    if (argc == 2 && std::string_view(argv[1]) == "--russian-typed-scaling")
        return benchmark_russian_typed_scaling() ? EXIT_SUCCESS : EXIT_FAILURE;
    if (argc == 2 && std::string_view(argv[1]) == "--ascii-email-scaling")
        return benchmark_ascii_email_scaling() ? EXIT_SUCCESS : EXIT_FAILURE;
    if (argc == 2 && std::string_view(argv[1]) == "--currency-prefix-scaling") {
        benchmark_currency_prefix_scaling();
        return 0;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--warning-scaling")
        return benchmark_warning_sink_scaling() ? EXIT_SUCCESS : EXIT_FAILURE;
    if (argc == 2 && std::string_view(argv[1]) == "--document-scaling")
        return benchmark_document_pipeline_scaling() ? EXIT_SUCCESS : EXIT_FAILURE;
    if (argc == 2 && std::string_view(argv[1]) == "--cardinal-source-scaling")
        return benchmark_cardinal_source_scaling() ? EXIT_SUCCESS : EXIT_FAILURE;
    if (argc == 2 && std::string_view(argv[1]) == "--signed-colon-scaling")
        return benchmark_signed_colon_scaling() ? EXIT_SUCCESS : EXIT_FAILURE;
    if (argc == 2 && std::string_view(argv[1]) == "--technical-ownership-scaling")
        return benchmark_technical_ownership_scaling() ? EXIT_SUCCESS : EXIT_FAILURE;
    const std::string text = "В 2026 году GPU RTX 4090 обработал 12500 запросов.";
    tts_front::TextFrontend frontend;
    tts_front::TextFrontendOptions options;
    options.language = tts_front::Language::Russian;
    constexpr int iterations = 10000;
    const auto begin = std::chrono::steady_clock::now();
    for (int i = 0; i < iterations; ++i)
        (void)frontend.process(text, options);
    const auto elapsed =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    std::cout << iterations << " iterations, " << elapsed << " s, " << (elapsed / iterations * 1e6)
              << " us/request\n";
    benchmark_numeric_scaling();
    benchmark_technical_contiguous_numeric_scaling();
    benchmark_currency_prefix_scaling();
    benchmark_russian_genitive_scaling();
    benchmark_candidate_surface_scaling();
    benchmark_mixed_candidate_scaling();
    benchmark_technical_heavy_scaling();
    if (!benchmark_technical_ownership_scaling())
        return EXIT_FAILURE;
}
