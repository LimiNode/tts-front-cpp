#include "tts_front/core/numeric_scanner.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <string>
#include <string_view>
#include <tts_front.hpp>

namespace {

double sample(std::size_t count, std::string_view kind, std::string_view mode) {
    const std::string prefix = kind == "mixed" || kind == "marked" ? "Уже́ English " : "";
    std::string input(prefix);
    for (std::size_t i = 0; i != count; ++i)
        input += kind == "interleaved" ? "1e+x1e+2x" : "1e+x";
    if (kind == "marked")
        input += " кѓ";
    else if (kind == "numbers") {
        for (std::size_t i = 0; i != count; ++i)
            input += " 1";
    } else if (kind == "slash" || kind == "percent" || kind == "digits") {
        input += kind == "percent" ? " %" : " /";
        input.append(count, kind == "digits" ? '1' : 'x');
    } else if (kind == "word" || kind == "interleaved")
        input += " " + std::string(count, 'x');
    tts_front::TextFrontendOptions options;
    options.language = mode == "ru"   ? tts_front::Language::Russian
                       : mode == "en" ? tts_front::Language::English
                                      : tts_front::Language::Auto;
    if (mode == "segment")
        options.mixed_language_policy = tts_front::MixedLanguagePolicy::SegmentCandidates;
    const tts_front::TextFrontend frontend;
    const auto run = [&] {
        if (mode == "scanner") {
            using namespace tts_front::detail;
            const Utf8Document document(input);
            NumericScanCursor cursor(document);
            std::size_t invalid = 0;
            for (std::size_t i = 0; i < document.points.size(); ++i) {
                if (!is_numeric_surface_start(document, i))
                    continue;
                const auto candidate =
                    scan_candidate_surface(document, i, CandidateSurfaceKind::Contextual, &cursor);
                if (candidate.numeric.exponent == ExponentState::InvalidContinuation) {
                    if (candidate.end != document.points.size())
                        return false;
                    ++invalid;
                }
            }
            return invalid == count;
        }
        const auto result = frontend.process(input, options);
        const bool mixed = !prefix.empty() && (mode == "auto" || mode == "segment");
        if (result.original_text != input || result.normalized_text != input ||
            result.pronunciation_text != input || result.warnings.size() != (mixed ? 2u : 1u))
            return false;
        if (mixed &&
            (result.warnings.front().code != tts_front::WarningCode::AmbiguousNormalization ||
             result.warnings.front().offset != 0 || result.warnings.front().length != input.size()))
            return false;
        const auto& warning = result.warnings.back();
        return warning.code == tts_front::WarningCode::UnresolvedNumber &&
               warning.offset == prefix.size() && warning.length == input.size() - prefix.size() &&
               warning.message == (kind == "marked" && mode == "segment"
                                       ? "Unsupported mixed-language numeric candidate"
                                       : "Unsupported numeric-like candidate preserved verbatim");
    };
    std::array<double, 3> samples{};
    for (auto& time : samples) {
        const auto start = std::chrono::steady_clock::now();
        std::size_t repetitions = 0;
        double elapsed = 0;
        do {
            if (!run())
                return -1;
            ++repetitions;
            elapsed =
                std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        } while (elapsed < 0.035);
        time = elapsed / repetitions;
    }
    std::sort(samples.begin(), samples.end());
    return samples[1];
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 1 && argc != 3)
        return 2;
    constexpr std::array<std::size_t, 5> counts = {1000, 2000, 4000, 8000, 16000};
    bool passed = true;
    bool selected = false;
    for (const std::string_view kind : {"plain",
                                        "mixed",
                                        "marked",
                                        "numbers",
                                        "slash",
                                        "percent",
                                        "digits",
                                        "word",
                                        "interleaved"}) {
        for (const std::string_view mode : {"ru", "en", "auto", "segment", "scanner"}) {
            if (mode == "scanner" && kind != "numbers" && kind != "slash" && kind != "percent" &&
                kind != "digits" && kind != "interleaved")
                continue;
            if (mode != "scanner" && kind == "interleaved")
                continue;
            if (kind == "digits" && mode != "scanner" && mode != "ru")
                continue; // Long unbroken EN digit runs are a separate regex-stack finding.
            if (argc == 3 && (kind != argv[1] || mode != argv[2]))
                continue;
            selected = true;
            std::array<double, counts.size()> times{};
            for (std::size_t i = counts.size(); i-- > 0;) {
                times[i] = sample(counts[i], kind, mode);
                if (times[i] <= 0) {
                    std::cerr << "unexpected full-pipeline result " << kind << ' ' << mode << '\n';
                    return 1;
                }
            }
            double slope = 0;
            for (std::size_t i = 0; i != counts.size(); ++i) {
                std::cout << kind << ' ' << mode << " count=" << counts[i]
                          << " seconds=" << times[i] << '\n';
                slope += (static_cast<double>(i) - 2.0) * std::log(times[i]) / 10.0;
            }
            const auto doubling = std::exp(slope);
            std::cout << kind << ' ' << mode << " fitted doubling=" << doubling << "x\n";
            if (doubling > 3.25)
                passed = false;
        }
    }
    if (!selected)
        return 2;
    return passed ? 0 : 1;
}
