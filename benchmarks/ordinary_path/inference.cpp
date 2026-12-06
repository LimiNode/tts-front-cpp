#include "tts_front/backend/silero/silero_ort_session_owner.hpp"
#include "tts_front/backend/silero/silero_sentence.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace tts_front::detail;
using Clock = std::chrono::steady_clock;
void require(bool condition, const char* message) {
    if (!condition)
        throw std::runtime_error(message);
}
void measure(Ort::Session& session,
             const char* model,
             std::vector<Ort::Value>& inputs,
             int count,
             std::ofstream& raw) {
    Ort::AllocatorWithDefaultOptions allocator;
    std::vector<std::string> input_storage, output_storage;
    for (std::size_t i = 0; i < session.GetInputCount(); ++i)
        input_storage.emplace_back(session.GetInputNameAllocated(i, allocator).get());
    for (std::size_t i = 0; i < session.GetOutputCount(); ++i)
        output_storage.emplace_back(session.GetOutputNameAllocated(i, allocator).get());
    std::vector<const char*> names, outputs;
    for (const auto& name : input_storage)
        names.push_back(name.c_str());
    for (const auto& name : output_storage)
        outputs.push_back(name.c_str());
    require(inputs.size() == names.size(), "input count");
    const auto run = [&] {
        return session.Run(Ort::RunOptions{nullptr},
                           names.data(),
                           inputs.data(),
                           inputs.size(),
                           outputs.data(),
                           outputs.size());
    };
    for (int i = 0; i < 10; ++i) {
        const auto result = run();
        require(!result.empty() && result.front().IsTensor(), "missing tensor output");
        require(std::isfinite(result.front().GetTensorData<float>()[0]), "nonfinite output");
    }
    std::vector<double> samples;
    samples.reserve(count);
    for (int i = 0; i < count; ++i) {
        const auto start = Clock::now();
        const auto result = run();
        const auto end = Clock::now();
        samples.push_back(std::chrono::duration<double, std::micro>(end - start).count());
        require(!result.empty(), "empty inference");
    }
    for (std::size_t i = 0; i < samples.size(); ++i)
        raw << model << ',' << i << ',' << samples[i] << '\n';
    std::sort(samples.begin(), samples.end());
    const auto q = [&](double fraction) {
        return samples[static_cast<std::size_t>(std::ceil(fraction * samples.size())) - 1];
    };
    std::cout << model << ',' << count << ',' << q(.5) << ',' << q(.95) << ',' << q(.99) << '\n';
}
} // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 3,
                "usage: ordinary_inference BUNDLE SAMPLES (writes session-raw.csv in cwd)");
        const int count = std::stoi(argv[2]);
        require(count > 0, "positive sample count");
        const auto bundle = load_silero_bundle(argv[1]);
        const auto data = SileroRuntimeData::load(bundle);
        SileroOrtSessionOwner sessions(bundle);
        const std::string sentence =
            "Дверной замок закрыт. Старый замок виден из окна. Документы готовы.";
        const auto tokens = silero_tokenize(sentence);
        std::vector<float> embeddings;
        std::size_t rows = 0;
        for (const auto& token : tokens)
            if (token.classifier_input) {
                const auto vector = silero_embed(data, token.clean);
                embeddings.insert(embeddings.end(), vector.begin(), vector.end());
                ++rows;
            }
        require(rows > 0 && embeddings.size() == rows * data.dimension, "embedding shape");
        auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
        const std::array<std::int64_t, 2> shape{static_cast<std::int64_t>(rows),
                                                static_cast<std::int64_t>(data.dimension)};
        std::vector<Ort::Value> classifiers;
        classifiers.emplace_back(Ort::Value::CreateTensor<float>(
            memory, embeddings.data(), embeddings.size(), shape.data(), shape.size()));
        const auto homograph = std::find_if(
            tokens.begin(), tokens.end(), [](const auto& token) { return token.clean == "замок"; });
        require(homograph != tokens.end(), "homograph fixture");
        auto ids = SileroWordPiece(data).encode(silero_marked_context(sentence, *homograph));
        const auto start = std::find(ids.begin(), ids.end(), data.homo_start_id);
        const auto end = std::find(ids.begin(), ids.end(), data.homo_end_id);
        require(start != ids.end() && end != ids.end() && start < end, "WordPiece spans");
        std::int64_t begin_id = start - ids.begin(), end_id = end - ids.begin();
        const std::array<std::int64_t, 2> ids_shape{1, static_cast<std::int64_t>(ids.size())};
        const std::array<std::int64_t, 1> span_shape{1};
        std::vector<Ort::Value> homo;
        homo.emplace_back(Ort::Value::CreateTensor<std::int64_t>(
            memory, ids.data(), ids.size(), ids_shape.data(), ids_shape.size()));
        homo.emplace_back(Ort::Value::CreateTensor<std::int64_t>(
            memory, &begin_id, 1, span_shape.data(), span_shape.size()));
        homo.emplace_back(Ort::Value::CreateTensor<std::int64_t>(
            memory, &end_id, 1, span_shape.data(), span_shape.size()));
        std::ofstream raw("session-raw.csv");
        require(raw.is_open(), "raw output");
        raw << std::setprecision(9) << "model,sample,us\n";
        std::cout << std::setprecision(9) << "model,samples,median_us,p95_us,p99_us\n";
        std::cerr << "ORT=" << OrtGetApiBase()->GetVersionString() << " rows=" << rows
                  << " dimension=" << data.dimension << " WordPiece_ids=" << ids.size() << '\n';
        measure(sessions.stress(), "stress", classifiers, count, raw);
        measure(sessions.yo(), "yo", classifiers, count, raw);
        measure(sessions.homosolver(), "homosolver", homo, count, raw);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
