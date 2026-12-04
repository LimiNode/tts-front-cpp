#include "allocations.hpp"
#include "tts_front.hpp"
#include "tts_front/backend/silero/silero_stress_backend.hpp"
#include "tts_front/core/mapped_text.hpp"
#include "tts_front/core/tokenization.hpp"
#include "tts_front/core/utf8.hpp"
#include "tts_front/core/utf8_document.hpp"
#include "tts_front/normalization/admission.hpp"
#include "tts_front/normalization/mixed_language.hpp"
#include "tts_front/technical/patterns.hpp"
#include "workloads.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <new>
#include <numeric>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#ifdef RESEARCH_WINDOWS_SAMPLING
void sampling_start();
void sampling_stop();
#endif

namespace {
using namespace tts_front;
using Clock = std::chrono::steady_clock;
volatile std::size_t observable = 0;
std::ofstream raw;

void require(bool condition, const char* message) {
    if (!condition)
        throw std::runtime_error(message);
}
double microseconds(Clock::duration duration) {
    return std::chrono::duration<double, std::micro>(duration).count();
}
double quantile(const std::vector<double>& sorted, double fraction) {
    return sorted[static_cast<std::size_t>(std::ceil(fraction * sorted.size())) - 1];
}
void quoted(std::ostream& out, const std::string& value) {
    out << '"';
    for (const char c : value) {
        if (c == '"')
            out << '"';
        out << c;
    }
    out << '"';
}
TextFrontendOptions options_for(int mode) {
    TextFrontendOptions options;
    options.language = mode == 0   ? Language::Russian
                       : mode == 1 ? Language::English
                                   : Language::Auto;
    if (mode == 3)
        options.mixed_language_policy = MixedLanguagePolicy::SegmentCandidates;
    return options;
}
const char* mode_name(int mode) {
    return mode == 0 ? "ru" : mode == 1 ? "en" : mode == 2 ? "auto" : "segment";
}
PronunciationDictionary dictionary_for(const research::Workload& workload) {
    PronunciationDictionary dictionary;
    if (workload.dictionary_kind == "override") {
        require(dictionary.add_token("Nova", "Нова", 0), "override token");
        require(dictionary.add_phrase("Ночной режим", "ночной режим", 1), "override phrase");
        return dictionary;
    }
    for (int i = 0; i < workload.dictionary_size; ++i) {
        const auto key = "unused" + std::to_string(i);
        const bool last = i + 1 == workload.dictionary_size;
        bool added = false;
        if (workload.dictionary_kind == "phrase")
            added = dictionary.add_phrase(last ? "Ночной режим" : key + " phrase", "чтение");
        else if (workload.dictionary_kind == "folded")
            added = dictionary.add_case_insensitive_token(last ? "NOVA" : key, "Нова");
        else
            added = dictionary.add_token(last ? "Nova" : key, "Нова");
        require(added, "generated dictionary entry rejected");
    }
    return dictionary;
}

template <typename Function, typename Observe>
void measure(const std::string& phase,
             const research::Workload& workload,
             const std::string& mode,
             int count,
             Function function,
             Observe observe) {
    std::vector<double> samples;
    samples.reserve(count);
    std::size_t allocations = 0, bytes = 0;
    const auto total_start = Clock::now();
    for (int i = 0; i < count; ++i) {
        research::allocation_start();
        const auto start = Clock::now();
        auto result = function();
        const auto stop = Clock::now();
        const auto allocation = research::allocation_stop();
        allocations += allocation.count;
        bytes += allocation.bytes;
        samples.push_back(microseconds(stop - start));
        observe(result);
    }
    const auto total_us = microseconds(Clock::now() - total_start);
    if (raw.is_open())
        for (std::size_t i = 0; i < samples.size(); ++i)
            raw << phase << ',' << workload.id << ',' << mode << ',' << i << ',' << samples[i]
                << '\n';
    std::sort(samples.begin(), samples.end());
    std::cout << phase << ',' << workload.id << ',' << mode << ',' << workload.text.size() << ','
              << workload.dictionary_size << ',' << count << ',' << quantile(samples, 0.5) << ','
              << quantile(samples, 0.95) << ',' << quantile(samples, 0.99) << ','
              << count * 1e6 / total_us << ',' << allocations / static_cast<double>(count) << ','
              << bytes / static_cast<double>(count) << '\n';
}
void observe_result(const TextFrontendResult& result) {
    observable += result.normalized_text.size() + result.pronunciation_text.size() +
                  result.words.size() + result.warnings.size();
}
void header() {
    std::cout
        << "phase,workload,mode,input_bytes,dict_size,samples,median_us,p95_us,p99_us,loop_calls_s,"
           "cpp_allocations,cpp_requested_bytes\n";
    if (raw.is_open())
        raw << "phase,workload,mode,sample,us\n";
}
bool selected(const std::string& filter, const research::Workload& row, int mode) {
    return filter == "all" || filter == row.id || filter == row.id + "/" + mode_name(mode);
}
void calls(int count, unsigned seed, const std::string& filter, bool cold, bool outputs) {
    auto workloads = research::workloads();
    std::vector<std::pair<std::size_t, int>> order;
    for (std::size_t i = 0; i < workloads.size(); ++i)
        for (int mode = 0; mode < 4; ++mode)
            if (selected(filter, workloads[i], mode))
                order.emplace_back(i, mode);
    require(!order.empty(), "no selected workload");
    std::mt19937 random(seed);
    std::shuffle(order.begin(), order.end(), random);
    if (!outputs) {
        header();
        measure(
            "constructor",
            {"frontend", ""},
            "none",
            cold ? 1 : count,
            [] { return TextFrontend{}; },
            [](const auto&) { ++observable; });
    } else
        std::cout << "workload,mode,input,normalized,pronunciation,ordered_diagnostics,words,"
                     "replacements\n";
    TextFrontend frontend;
    for (const auto& item : order) {
        const auto& workload = workloads[item.first];
        auto dictionary = dictionary_for(workload);
        auto options = options_for(item.second);
        if (!workload.dictionary_kind.empty())
            options.dictionary = &dictionary;
        if (outputs) {
            const auto result = frontend.process(workload.text, options);
            std::string warnings;
            for (const auto& warning : result.warnings)
                warnings += std::string(to_string(warning.code)) + ":" +
                            std::to_string(warning.offset) + ":" + std::to_string(warning.length) +
                            ":" + warning.message + "|";
            std::cout << workload.id << ',' << mode_name(item.second) << ',';
            quoted(std::cout, result.original_text);
            std::cout << ',';
            quoted(std::cout, result.normalized_text);
            std::cout << ',';
            quoted(std::cout, result.pronunciation_text);
            std::cout << ',';
            quoted(std::cout, warnings);
            std::cout << ',' << result.words.size() << ',' << result.dictionary_replacements.size()
                      << '\n';
            continue;
        }
        if (!cold)
            for (int i = 0; i < 10; ++i)
                observe_result(frontend.process(workload.text, options));
        measure(
            cold ? "cold_process" : "process",
            workload,
            mode_name(item.second),
            cold ? 1 : count,
            [&] { return frontend.process(workload.text, options); },
            observe_result);
    }
}

void kernels(int count, const std::string& filter) {
    header();
    TextFrontend frontend;
    for (const auto& workload : research::workloads()) {
        if (filter != "all" && filter != workload.id)
            continue;
        if (!workload.dictionary_kind.empty() && workload.dictionary_kind != "override")
            continue;
        const auto& text = workload.text;
        const auto index = detail::build_technical_range_index(text);
        const auto baseline = frontend.process(text, options_for(0));
        auto dictionary = dictionary_for(workload);
        const auto size = [](const auto& value) { observable += value.size(); };
        measure(
            "clock_floor",
            workload,
            "kernel",
            count,
            [] { return std::size_t{1}; },
            [](auto value) { observable += value; });
        measure(
            "utf8_decode",
            workload,
            "kernel",
            count,
            [&] {
                std::vector<detail::Utf8CodePoint> points;
                require(detail::decode_utf8(text, points), "invalid fixture");
                return points;
            },
            size);
        measure(
            "utf8_document",
            workload,
            "kernel",
            count,
            [&] { return detail::Utf8Document(text); },
            [](const auto& value) { observable += value.points.size(); });
        measure(
            "mapped_original",
            workload,
            "kernel",
            count,
            [&] { return detail::MappedText::from_original(text, nullptr); },
            [](const auto& value) { observable += value.text.size() + value.runs.size(); });
        measure(
            "token_spans",
            workload,
            "kernel",
            count,
            [&] { return detail::token_spans(text); },
            size);
        measure(
            "technical_index",
            workload,
            "kernel",
            count,
            [&] { return detail::build_technical_range_index(text); },
            [](const auto& value) { observable += value.ranges.size(); });
        measure(
            "pronunciation_candidates",
            workload,
            "kernel",
            count,
            [&] { return detail::technical::scan_pronunciation_candidates(text); },
            size);
        measure(
            "result_copy",
            workload,
            "kernel",
            count,
            [&] { return TextFrontendResult(baseline); },
            observe_result);
        measure("words_copy", workload, "kernel", count, [&] { return baseline.words; }, size);
#if RESEARCH_SELECTIVE
        // Includes mapping construction; compare with mapped_original, not exclusive attribution.
        measure(
            "signed_colon_with_mapping",
            workload,
            "kernel",
            count,
            [&] {
                std::vector<TextWarning> warnings;
                detail::WarningSink sink{warnings, {}};
                auto mapped = detail::MappedText::from_original(text, &sink.preserved_ranges);
                mapped = detail::protect_signed_colon_candidates(
                    std::move(mapped), sink, index.admission_barriers);
                return mapped.text;
            },
            size);
#endif
    }
    for (const auto* kind : {"token", "folded", "phrase"})
        for (int size : {32, 256, 1024}) {
            research::Workload workload{
                std::string("lookup_") + kind + "_" + std::to_string(size), "absent", kind, size};
            const auto dictionary = dictionary_for(workload);
            for (const auto* token : {"absent", "Nova"})
                measure(
                    std::string("dictionary_lookup_") + token,
                    workload,
                    "kernel",
                    count,
                    [&] { return dictionary.find_token(token); },
                    [](const auto* result) { observable += result != nullptr; });
        }
}

#ifdef TTS_FRONT_ENABLE_ONNX_STRESS
void backend(int count, const std::string& bundle) {
    require(!bundle.empty(), "bundle required");
    header();
    const research::Workload workload{
        "silero", "Дверной замок закрыт. Старый замок виден из окна. Документы готовы."};
    const auto start = Clock::now();
    detail::SileroStressBackend backend({bundle});
    const auto load_us = microseconds(Clock::now() - start);
    require(backend.sessions_ready(), "ORT sessions not ready");
    std::cout << "model_load,silero,backend," << workload.text.size() << ",0,1," << load_us << ','
              << load_us << ',' << load_us << ",0,0,0\n";
    const auto observe_backend = [](const auto& value) {
        observable += value.pronunciation_text.size();
    };
    measure(
        "backend_first",
        workload,
        "automatic",
        1,
        [&] { return backend.process(workload.text); },
        observe_backend);
    for (int i = 0; i < 5; ++i)
        observe_backend(backend.process(workload.text));
    measure(
        "backend_warm",
        workload,
        "automatic",
        count,
        [&] { return backend.process(workload.text); },
        observe_backend);
#if RESEARCH_SELECTIVE
    measure(
        "backend_warm",
        workload,
        "selective",
        count,
        [&] { return backend.process(workload.text, true); },
        observe_backend);
#endif
    TextFrontend frontend;
    auto options = options_for(0);
    observe_result(frontend.process(workload.text, options));
    measure(
        "onnx_deterministic",
        workload,
        "ru",
        count,
        [&] { return frontend.process(workload.text, options); },
        observe_result);
    options.stress_mode = StressMode::Automatic;
    options.silero_bundle_path = bundle;
    auto checked = frontend.process(workload.text, options);
    for (const auto& warning : checked.warnings)
        require(warning.code != WarningCode::AutomaticStressUnavailable, warning.message.c_str());
    measure(
        "onnx_frontend_warm",
        workload,
        "automatic",
        count,
        [&] { return frontend.process(workload.text, options); },
        observe_result);
#if RESEARCH_SELECTIVE
    options.stress_mode = StressMode::AutomaticHomographsOnly;
    measure(
        "onnx_frontend_warm",
        workload,
        "selective",
        count,
        [&] { return frontend.process(workload.text, options); },
        observe_result);
#endif
}
#endif

void selfcheck() {
    const std::vector<double> samples{1, 2, 3, 4};
    require(quantile(samples, 0.5) == 2 && quantile(samples, 0.99) == 4, "quantile");
#ifdef RESEARCH_ALLOCATIONS
    research::allocation_start();
    void* a = ::operator new(123);
    void* b = ::operator new[](456);
    void* c = ::operator new(256, std::align_val_t{64});
    auto totals = research::allocation_stop();
    ::operator delete(a);
    ::operator delete[](b);
    ::operator delete(c, std::align_val_t{64});
    require(totals.count == 3 && totals.bytes == 835, "allocation hooks");
#endif
    auto rows = research::workloads();
    require(rows.size() == 31, "fixture count");
    for (const auto& row : rows) {
        require(detail::is_valid_utf8(row.text), "fixture encoding");
        auto dictionary = dictionary_for(row);
        require(dictionary.entries().size() == static_cast<std::size_t>(row.dictionary_size),
                "dictionary size");
    }
    TextFrontend frontend;
    const auto result = frontend.process("Hello.", options_for(1));
    require(result.original_text == "Hello." && result.normalized_text == "Hello.",
            "process smoke");
    std::cout << "selfcheck passed\n";
}
} // namespace

int main(int argc, char** argv) {
    try {
        const std::string operation = argc > 1 ? argv[1] : "selfcheck";
        const int count = argc > 2 ? std::stoi(argv[2]) : 500;
        const unsigned seed = argc > 3 ? static_cast<unsigned>(std::stoul(argv[3])) : 1;
        const std::string filter = argc > 4 ? argv[4] : "all";
        require(count > 0, "positive sample count required");
        if (argc > 5 && std::string(argv[5]) != "-") {
            raw.open(argv[5]);
            require(raw.is_open(), "cannot open raw sample file");
            raw << std::setprecision(9);
        }
        std::cout << std::setprecision(9);
#ifdef RESEARCH_WINDOWS_SAMPLING
        sampling_start();
#endif
        if (operation == "selfcheck")
            selfcheck();
        else if (operation == "calls" || operation == "cold" || operation == "outputs")
            calls(count, seed, filter, operation == "cold", operation == "outputs");
        else if (operation == "kernels")
            kernels(count, filter);
#ifdef TTS_FRONT_ENABLE_ONNX_STRESS
        else if (operation == "backend")
            backend(count, argc > 6 ? argv[6] : "");
#endif
        else
            throw std::runtime_error("unknown operation");
#ifdef RESEARCH_WINDOWS_SAMPLING
        sampling_stop();
#endif
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
