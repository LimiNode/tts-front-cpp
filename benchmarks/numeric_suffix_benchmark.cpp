#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <string>
#include <tts_front.hpp>

namespace {

double sample(std::size_t count, const std::string& kind, const std::string& mode) {
    const std::string prefix = kind == "plain" ? "" : "Уже́ English ";
    std::string input(prefix);
    for (std::size_t i = 0; i != count; ++i)
        input += "1e+x";
    if (kind == "marked")
        input += " кѓ";
    tts_front::TextFrontendOptions options;
    options.language = mode == "ru"   ? tts_front::Language::Russian
                       : mode == "en" ? tts_front::Language::English
                                      : tts_front::Language::Auto;
    if (mode == "segment")
        options.mixed_language_policy = tts_front::MixedLanguagePolicy::SegmentCandidates;
    const tts_front::TextFrontend frontend;
    const auto run = [&] {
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
    if (argc == 3 && ((std::string(argv[1]) != "plain" && std::string(argv[1]) != "mixed" &&
                       std::string(argv[1]) != "marked") ||
                      (std::string(argv[2]) != "ru" && std::string(argv[2]) != "en" &&
                       std::string(argv[2]) != "auto" && std::string(argv[2]) != "segment")))
        return 2;
    constexpr std::array<std::size_t, 5> counts = {1000, 2000, 4000, 8000, 16000};
    bool passed = true;
    for (const auto* kind : {"plain", "mixed", "marked"}) {
        for (const auto* mode : {"ru", "en", "auto", "segment"}) {
            if (argc == 3 && (std::string(argv[1]) != kind || std::string(argv[2]) != mode))
                continue;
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
    return passed ? 0 : 1;
}
