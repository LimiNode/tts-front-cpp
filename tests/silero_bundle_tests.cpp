#include "tts_front.hpp"
#include "tts_front/backend/silero/silero_asset_hash.hpp"
#include "tts_front/backend/silero/silero_bundle.hpp"
#include "tts_front/backend/silero/silero_sentence.hpp"
#include "tts_front/backend/silero/silero_stress_backend.hpp"
#include "tts_front/core/tokenization.hpp"

#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::cerr << "CHECK failed: " << #condition << " at " << __FILE__ << ":" << __LINE__   \
                      << "\n";                                                                     \
            return 1;                                                                              \
        }                                                                                          \
    } while (false)

namespace {

constexpr std::array<const char*, 9> kAssets{"ngrams.tsv",
                                             "embedding.f32",
                                             "bert-vocab.tsv",
                                             "homodict.tsv",
                                             "exceptions.tsv",
                                             "phrase-rules.tsv",
                                             "stress.onnx",
                                             "yo.onnx",
                                             "homosolver.onnx"};

void write_bundle(const std::filesystem::path& root, std::string_view source_revision) {
    std::filesystem::create_directories(root);
    for (const auto* name : kAssets) {
        std::ofstream(root / name, std::ios::binary | std::ios::trunc);
    }
    std::ofstream(root / "homodict.json", std::ios::binary | std::ios::trunc) << "{}\n";
    std::ofstream manifest(root / "manifest.json", std::ios::binary | std::ios::trunc);
    manifest << "{\n"
             << "  \"record_type\": \"silero_native_asset_manifest\",\n"
             << "  \"schema_version\": \"1\",\n"
             << "  \"bundle_version\": \"silero-native-phase1-v1\",\n"
             << "  \"ort_version\": \"1.30.0\",\n"
             << "  \"source_revision\": \"" << source_revision << "\",\n"
             << "  \"model_sha256\": \"" << tts_front::detail::kSileroBundleModelSha256 << "\",\n"
             << "  \"assets\": {\n";
    for (std::size_t index = 0; index < kAssets.size(); ++index) {
        const auto* name = kAssets[index];
        manifest << "    \"" << name << "\": {\"sha256\": \""
                 << tts_front::detail::sha256_file_hex(root / name, 1) << "\"}"
                 << (index + 1 == kAssets.size() ? "\n" : ",\n");
    }
    manifest << "  }\n}\n";
}

std::string read_manifest(const std::filesystem::path& root) {
    std::ifstream input(root / "manifest.json", std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void write_manifest(const std::filesystem::path& root, const std::string& manifest) {
    std::ofstream output(root / "manifest.json", std::ios::binary | std::ios::trunc);
    output << manifest;
}

void replace_once(std::string& value, std::string_view from, std::string_view to) {
    const auto position = value.find(from);
    if (position == std::string::npos)
        throw std::runtime_error("test manifest replacement did not find source");
    value.replace(position, from.size(), to);
}

template <typename Function> bool throws_runtime_error(Function&& function) {
    try {
        function();
    } catch (const std::runtime_error&) {
        return true;
    }
    return false;
}

} // namespace

int main() {
    {
        const std::string source = "село́";
        const auto legacy = tts_front::detail::token_spans(source);
        const auto combined = tts_front::detail::token_spans(source, true);
        CHECK(legacy.size() == 1 && legacy[0].end == source.size() - 2);
        CHECK(combined.size() == 1 && combined[0].begin == 0 && combined[0].end == source.size());
    }
    {
        const auto tokens = tts_front::detail::silero_tokenize("Это село🙂.");
        CHECK(tokens.size() == 5);
        CHECK(tokens[0].clean == "это" && tokens[0].process);
        CHECK(tokens[2].raw == "село" && tokens[2].clean == "село" && tokens[2].process);
        CHECK(tokens[3].raw == "🙂" && !tokens[3].process && !tokens[3].classifier_input);
        CHECK(tts_front::detail::silero_lower_ru("ЁЛКА") == "ёлка");
        CHECK(tts_front::detail::silero_clean_word("село🙂") == "село");
        CHECK(throws_runtime_error(
            [&] { (void)tts_front::detail::silero_tokenize(std::string("село\xFF", 7)); }));

        tts_front::detail::SileroRuntimeData data;
        data.phrase_rules["село"].push_back({"село", "Это [HOMO] село [/HOMO].", "сел+о"});
        CHECK(tts_front::detail::silero_phrase_variant(data, "село", "Это [HOMO] село [/HOMO].") ==
              "сел+о");
        CHECK(
            !tts_front::detail::silero_phrase_variant(data, "село", "Это [HOMO] селоход [/HOMO]."));
        data.ngram_ids.emplace("UNK", 0);
        data.dimension = 16;
        data.embedding_weights.assign(16, 1.0f);
        const auto embedding = tts_front::detail::silero_embed(data, "село");
        CHECK(embedding.size() == 16 && embedding.front() == 1.0f);
    }

#if defined(TTS_FRONT_ENABLE_ONNX_STRESS)
    if (const auto* asset_root = std::getenv("TTS_FRONT_SILERO_TEST_BUNDLE")) {
        tts_front::detail::SileroStressBackend backend({asset_root, "1.30.0", 1U << 20});
        CHECK(backend.runtime_data_ready() && backend.sessions_ready());
        struct Expected {
            const char* sentence;
            const char* pronunciation;
            std::vector<std::size_t> stressed_vowels;
            std::vector<const char*> routes;
        };
        for (const auto& expected : std::array{
                 Expected{"Мама мыла раму.",
                          "Мама мыла раму.",
                          {0, 0, 0},
                          {"model", "exception", "model"}},
                 Expected{"Квантолик.", "Квантолик.", {1}, {"model"}},
                 Expected{"Солнце село.", "Солнце село.", {0, 0}, {"model", "phrase"}},
                 Expected{"Это большое село.",
                          "Это большое село.",
                          {0, 1, 1},
                          {"model", "model", "homosolver"}},
                 Expected{"Елка ёлка.", "Ёлка ёлка.", {0, 0}, {"model", "model"}},
                 Expected{"«Мама», — мел!", "«Мама», — мёл!", {0, 0}, {"model", "homosolver"}}}) {
            const auto result = backend.process(expected.sentence);
            CHECK(result.pronunciation_text == expected.pronunciation);
            CHECK(result.words.size() == expected.stressed_vowels.size());
            for (std::size_t index = 0; index < result.words.size(); ++index) {
                CHECK(result.words[index].stressed_vowel == expected.stressed_vowels[index]);
                CHECK(result.words[index].reason == expected.routes[index]);
                CHECK(result.words[index].route ==
                      (expected.routes[index] == std::string_view("exception")
                           ? tts_front::detail::SileroWordRoute::Exception
                       : expected.routes[index] == std::string_view("phrase")
                           ? tts_front::detail::SileroWordRoute::Phrase
                       : expected.routes[index] == std::string_view("homosolver")
                           ? tts_front::detail::SileroWordRoute::Homosolver
                           : tts_front::detail::SileroWordRoute::Model));
                CHECK(result.words[index].from_exception ==
                      (expected.routes[index] == std::string_view("exception")));
                CHECK(result.words[index].from_homograph ==
                      (expected.routes[index] == std::string_view("phrase") ||
                       expected.routes[index] == std::string_view("homosolver")));
            }
            const auto repeated = backend.process(expected.sentence);
            CHECK(repeated.pronunciation_text == result.pronunciation_text);
            CHECK(repeated.words.size() == result.words.size());
        }
        const auto opaque = backend.process("Это большое село🙂.");
        CHECK(opaque.pronunciation_text == "Это большое село🙂.");
        CHECK(throws_runtime_error([&] { (void)backend.process(std::string("\xFF", 1)); }));

        tts_front::TextFrontend frontend;
        tts_front::TextFrontendOptions automatic;
        automatic.language = tts_front::Language::Russian;
        automatic.stress_mode = tts_front::StressMode::Automatic;
        automatic.silero_bundle_path = asset_root;
        const auto automatic_result = frontend.process("Это большое село.", automatic);
        CHECK(automatic_result.warnings.empty());
        CHECK(automatic_result.pronunciation_text == "Это большое село.");
        CHECK(automatic_result.words.size() == 3);
        CHECK(automatic_result.words[2].stressed_vowel == 1);

        tts_front::PronunciationDictionary dictionary;
        CHECK(dictionary.add_token("село", "CUSTOM", 0));
        CHECK(dictionary.find_token("село") != nullptr);
        automatic.dictionary = &dictionary;
        const auto overridden = frontend.process("Это большое село", automatic);
        CHECK(overridden.warnings.empty());
        CHECK(overridden.pronunciation_text == "Это большое CUSTOM");
        CHECK(overridden.words[2].from_dictionary);
        CHECK(overridden.words[2].stressed_vowel == 0);

        tts_front::TextFrontendOptions selective;
        selective.language = tts_front::Language::Russian;
        selective.stress_mode = tts_front::StressMode::AutomaticHomographsOnly;
        selective.silero_bundle_path = asset_root;
        for (const auto& expected : std::array{std::pair{"дверной замок", std::size_t{1}},
                                               std::pair{"старый замок", std::size_t{0}}}) {
            const auto result = frontend.process(expected.first, selective);
            CHECK(result.original_text == expected.first);
            CHECK(result.normalized_text == expected.first);
            CHECK(result.pronunciation_text == expected.first);
            CHECK(result.warnings.empty());
            CHECK(result.words.size() == 2);
            CHECK(!result.words[0].stressed_vowel);
            CHECK(result.words[1].stressed_vowel == expected.second);
            CHECK(result.stress_decisions.size() == 1);
            CHECK(!result.stress_decisions[0].from_dictionary);
        }
        for (const auto* source : {"документы", "докуме́нты", "за́мок", "село́", "Елка"}) {
            const auto result = frontend.process(source, selective);
            CHECK(result.original_text == source);
            CHECK(result.normalized_text == source);
            CHECK(result.pronunciation_text == source);
            CHECK(result.warnings.empty());
            CHECK(result.stress_decisions.empty());
            CHECK(!result.words[0].stressed_vowel);
        }
        for (const auto* source : {"дверной замок-то", "старый замок-музей"}) {
            const auto result = frontend.process(source, selective);
            CHECK(result.original_text == source);
            CHECK(result.normalized_text == source);
            CHECK(result.pronunciation_text == source);
            CHECK(result.warnings.empty());
            CHECK(result.stress_decisions.empty());
        }
        {
            const std::string source = "дверной замок и старый замок";
            const auto result = frontend.process(source, selective);
            CHECK(result.original_text == source);
            CHECK(result.normalized_text == source);
            CHECK(result.pronunciation_text == source);
            CHECK(result.warnings.empty());
            CHECK(result.words.size() == 5);
            CHECK(result.words[1].stressed_vowel);
            CHECK(result.words[4].stressed_vowel);
            CHECK(result.words[4].source_offset == source.rfind("замок"));
            CHECK(result.stress_decisions.size() == 2);
        }
        tts_front::PronunciationDictionary selective_dictionary;
        CHECK(selective_dictionary.add_token("замок", "замок", 0));
        CHECK(selective_dictionary.add_token("документы", "документы", 2));
        selective.dictionary = &selective_dictionary;
        const auto dictionary_result = frontend.process("дверной замок документы", selective);
        CHECK(dictionary_result.original_text == "дверной замок документы");
        CHECK(dictionary_result.normalized_text == "дверной замок документы");
        CHECK(dictionary_result.pronunciation_text == "дверной замок документы");
        CHECK(dictionary_result.warnings.empty());
        CHECK(dictionary_result.words[1].stressed_vowel == 0);
        CHECK(dictionary_result.words[2].stressed_vowel == 2);
        CHECK(dictionary_result.words[1].from_dictionary);
        CHECK(dictionary_result.words[2].from_dictionary);
        CHECK(dictionary_result.stress_decisions.size() == 2);
        tts_front::PronunciationDictionary replacements;
        CHECK(replacements.add_token("замок", "CUSTOM", 0));
        CHECK(replacements.add_token("село", "CUSTOM", 0));
        selective.dictionary = &replacements;
        const auto explicit_override = frontend.process("село́", selective);
        CHECK(explicit_override.normalized_text == "село́");
        CHECK(explicit_override.pronunciation_text == "CUSTOM");
        CHECK(explicit_override.words[0].surface == "село́");
        CHECK(explicit_override.warnings.empty());
        CHECK(explicit_override.words[0].from_dictionary);
        CHECK(explicit_override.words[0].stressed_vowel == 0);
        for (const auto mode :
             {tts_front::StressMode::Automatic, tts_front::StressMode::AutomaticHomographsOnly}) {
            for (const auto stress :
                 {std::optional<std::size_t>{}, std::optional<std::size_t>{1}}) {
                tts_front::PronunciationDictionary marked_dictionary;
                CHECK(marked_dictionary.add_token("село", "город", stress));
                auto marked_options = selective;
                marked_options.stress_mode = mode;
                marked_options.dictionary = &marked_dictionary;
                const auto marked_result = frontend.process("село́", marked_options);
                CHECK(marked_result.original_text == "село́");
                CHECK(marked_result.normalized_text == "село́");
                CHECK(marked_result.pronunciation_text == "город");
                CHECK(marked_result.warnings.empty());
                CHECK(marked_result.words.size() == 1);
                CHECK(marked_result.words[0].surface == "село́");
                CHECK(marked_result.words[0].from_dictionary);
                CHECK(marked_result.words[0].stressed_vowel == stress);
                CHECK(marked_result.dictionary_replacements.size() == 1);
                CHECK(marked_result.dictionary_replacements[0].input == "село́");
            }
        }
        tts_front::PronunciationDictionary first_word;
        CHECK(first_word.add_token("замок", "CUSTOM", 0));
        selective.dictionary = &first_word;
        const auto later_homograph = frontend.process("замок старое село", selective);
        CHECK(later_homograph.normalized_text == "замок старое село");
        CHECK(later_homograph.pronunciation_text == "CUSTOM старое село");
        CHECK(later_homograph.warnings.empty());
        CHECK(later_homograph.words[0].from_dictionary);
        CHECK(later_homograph.words[2].stressed_vowel);

        {
            tts_front::PronunciationDictionary integrated_dictionary;
            CHECK(integrated_dictionary.add_token("село", "город"));
            auto integrated_options = selective;
            integrated_options.dictionary = &integrated_dictionary;
            const std::string prefix = "дверной замок документы. OpenAI:";
            const std::string candidate = "−2 002́ 003 задачи";
            const auto source = prefix + candidate + "; село́.";
            const auto result = frontend.process(source, integrated_options);
            CHECK(result.original_text == source);
            CHECK(result.normalized_text == source);
            CHECK(result.pronunciation_text == prefix + candidate + "; город.");
            CHECK(result.warnings.size() == 1);
            CHECK(result.warnings[0].code == tts_front::WarningCode::UnresolvedNumber);
            CHECK(result.warnings[0].offset == prefix.size());
            CHECK(result.warnings[0].length == candidate.size());
            CHECK(result.words.size() >= 3);
            CHECK(result.words[1].surface == "замок");
            CHECK(result.words[1].stressed_vowel);
            CHECK(!result.words[1].from_dictionary);
            CHECK(result.words[2].surface == "документы");
            CHECK(!result.words[2].stressed_vowel);
            CHECK(result.words.back().surface == "село́");
            CHECK(result.words.back().from_dictionary);
            CHECK(!result.words.back().stressed_vowel);
            CHECK(result.dictionary_replacements.size() == 1);
            CHECK(result.dictionary_replacements[0].input == "село́");
        }

        automatic.silero_bundle_path =
            (std::filesystem::path(asset_root) / "missing-bundle").string();
        automatic.dictionary = nullptr;
        const auto unavailable = frontend.process("Это большое село.", automatic);
        CHECK(unavailable.warnings.size() == 1);
        CHECK(unavailable.warnings.front().code ==
              tts_front::WarningCode::AutomaticStressUnavailable);
        CHECK(unavailable.pronunciation_text == "Это большое село.");
        CHECK(unavailable.words[2].stressed_vowel == std::nullopt);
    }
#endif

    const auto root = std::filesystem::temp_directory_path() / "tts_front_silero_bundle_test";
    std::filesystem::remove_all(root);
    write_bundle(root, tts_front::detail::kSileroBundleSourceRevision);

    const auto bundle = tts_front::detail::load_silero_bundle(root, "1.30.0", 1);
    CHECK(bundle.asset_sha256.size() == kAssets.size());
    CHECK(bundle.asset("stress.onnx") == root / "stress.onnx");
    CHECK(throws_runtime_error([&] { (void)bundle.asset("homodict.json"); }));
    CHECK(throws_runtime_error([&] { (void)bundle.asset("undeclared.bin"); }));
    std::filesystem::remove(root / "homodict.json");
    CHECK(tts_front::detail::load_silero_bundle(root, "1.30.0", 1).asset_sha256.size() ==
          kAssets.size());
#if !defined(TTS_FRONT_ENABLE_ONNX_STRESS)
    tts_front::detail::SileroStressBackend backend({root, "1.30.0", 1});
    CHECK(backend.bundle_validated());
    CHECK(!backend.sessions_ready());
    CHECK(throws_runtime_error([&] { (void)backend.process("Мама"); }));
#endif

    CHECK(throws_runtime_error(
        [&] { (void)tts_front::detail::load_silero_bundle(root, "1.29.0", 1); }));

    {
        std::ofstream(root / "yo.onnx", std::ios::binary | std::ios::trunc) << "corrupt";
        CHECK(throws_runtime_error(
            [&] { (void)tts_front::detail::load_silero_bundle(root, "1.30.0", 1); }));
    }

    write_bundle(root, std::string(40, 'a'));
    CHECK(throws_runtime_error(
        [&] { (void)tts_front::detail::load_silero_bundle(root, "1.30.0", 1); }));

    write_bundle(root, tts_front::detail::kSileroBundleSourceRevision);
    {
        std::ifstream input(root / "manifest.json", std::ios::binary);
        std::string manifest{std::istreambuf_iterator<char>(input),
                             std::istreambuf_iterator<char>()};
        const auto position = manifest.find(tts_front::detail::kSileroBundleModelSha256);
        CHECK(position != std::string::npos);
        manifest.replace(
            position, tts_front::detail::kSileroBundleModelSha256.size(), std::string(64, 'b'));
        std::ofstream output(root / "manifest.json", std::ios::binary | std::ios::trunc);
        output << manifest;
    }
    CHECK(throws_runtime_error(
        [&] { (void)tts_front::detail::load_silero_bundle(root, "1.30.0", 1); }));

    write_bundle(root, tts_front::detail::kSileroBundleSourceRevision);
    {
        auto manifest = read_manifest(root);
        manifest.insert(manifest.rfind('}'), ",\"schema_version\":\"1\"");
        write_manifest(root, manifest);
        CHECK(throws_runtime_error(
            [&] { (void)tts_front::detail::load_silero_bundle(root, "1.30.0", 1); }));
    }

    write_bundle(root, tts_front::detail::kSileroBundleSourceRevision);
    {
        auto manifest = read_manifest(root);
        replace_once(manifest, "\"schema_version\": \"1\"", "\"schema_version\": 1");
        write_manifest(root, manifest);
        CHECK(throws_runtime_error(
            [&] { (void)tts_front::detail::load_silero_bundle(root, "1.30.0", 1); }));
    }

    write_bundle(root, tts_front::detail::kSileroBundleSourceRevision);
    {
        auto manifest = read_manifest(root);
        replace_once(manifest,
                     "\"record_type\": \"silero_native_asset_manifest\"",
                     "\"record_type\": \"bad\\q\"");
        write_manifest(root, manifest);
        CHECK(throws_runtime_error(
            [&] { (void)tts_front::detail::load_silero_bundle(root, "1.30.0", 1); }));
    }

    write_bundle(root, tts_front::detail::kSileroBundleSourceRevision);
    {
        auto manifest = read_manifest(root);
        replace_once(manifest, "\"stress.onnx\":", "\"outside.onnx\":");
        manifest.insert(manifest.rfind('}'),
                        ",\"stress.onnx\":{\"sha256\":\"" +
                            tts_front::detail::sha256_file_hex(root / "stress.onnx", 1) + "\"}");
        write_manifest(root, manifest);
        CHECK(throws_runtime_error(
            [&] { (void)tts_front::detail::load_silero_bundle(root, "1.30.0", 1); }));
    }

    write_bundle(root, tts_front::detail::kSileroBundleSourceRevision);
    {
        auto manifest = read_manifest(root);
        const auto close = manifest.rfind("  }\n");
        manifest.insert(close,
                        ",\"stress.onnx\":{\"sha256\":\"" +
                            tts_front::detail::sha256_file_hex(root / "stress.onnx", 1) + "\"}");
        write_manifest(root, manifest);
        CHECK(throws_runtime_error(
            [&] { (void)tts_front::detail::load_silero_bundle(root, "1.30.0", 1); }));
    }

    write_bundle(root, tts_front::detail::kSileroBundleSourceRevision);
    {
        auto manifest = read_manifest(root);
        manifest += "garbage";
        write_manifest(root, manifest);
        CHECK(throws_runtime_error(
            [&] { (void)tts_front::detail::load_silero_bundle(root, "1.30.0", 1); }));
    }

    write_bundle(root, tts_front::detail::kSileroBundleSourceRevision);
    std::filesystem::remove(root / "phrase-rules.tsv");
    CHECK(throws_runtime_error(
        [&] { (void)tts_front::detail::load_silero_bundle(root, "1.30.0", 1); }));

    write_bundle(root, tts_front::detail::kSileroBundleSourceRevision);
    std::filesystem::remove(root / "manifest.json");
    CHECK(throws_runtime_error(
        [&] { (void)tts_front::detail::load_silero_bundle(root, "1.30.0", 1); }));

    write_bundle(root, tts_front::detail::kSileroBundleSourceRevision);
    {
        auto manifest = read_manifest(root);
        const auto hash = tts_front::detail::sha256_file_hex(root / "stress.onnx", 1);
        replace_once(manifest, hash, std::string(63, 'a'));
        write_manifest(root, manifest);
        CHECK(throws_runtime_error(
            [&] { (void)tts_front::detail::load_silero_bundle(root, "1.30.0", 1); }));
    }

    std::filesystem::remove_all(root);
    return 0;
}
