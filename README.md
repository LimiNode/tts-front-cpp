# tts-front-cpp

TTS-agnostic C++17 text frontend для подготовки текста перед синтезом речи.

Версия 0.2.7 предоставляет детерминированную нормализацию русского и английского текста, подключаемый словарь произношения, semantic stress representation, диагностические предупреждения и opt-in сегментацию числовых кандидатов в смешанном тексте. В executable corpus зафиксированы числа, английские порядковые числительные, grouped/negative values, проценты, десятичные дроби, время, даты/годы, базовые валюты и единицы для RU/EN, а также protected technical spans (`RTX 4090`, `CUDA 13.3`, versions, IPv4, `C++`, `C#`, `HTTP/2`). Библиотека не зависит от Python, PyTorch, Qwen или конкретного TTS runtime.

## Быстрый старт

```cpp
#include <tts_front.hpp>
tts_front::TextFrontend frontend;
tts_front::TextFrontendOptions options;
options.language = tts_front::Language::Russian;
const auto result = frontend.process("В 2026 г. API готов.", options);
```

Для смешанных фраз безопасный default — `MixedLanguagePolicy::DominantLanguage`.
Если нужно локально озвучивать явно распознанные foreign units/currency, можно
включить `MixedLanguagePolicy::SegmentCandidates`; каждый technical token получает
язык ближайшего надёжного lexical owner в своём bounded-сегменте. При отсутствии
локального owner используется настроенный Auto fallback, а неоднозначное владение
сохраняет token без принудительного переписывания.

Build and test: `cmake -S . -B .build/debug && cmake --build .build/debug`, tests: `ctest --test-dir .build/debug`.

В `Language::Auto` техническое произношение может использовать
`TextFrontendOptions::auto_fallback_language`, если надёжного локального
языкового контекста нет. По умолчанию сохраняется совместимое английское
поведение; `std::nullopt` и недопустимое значение `Language::Auto` сохраняют
technical token. Явный язык и локальный владелец `SegmentCandidates` имеют
приоритет, а словарь произношения имеет приоритет над встроенными defaults.
Добавление поля сохраняет source compatibility для aggregate initializers с
пропущенными хвостовыми полями, но меняет layout публичного `struct`; бинарная
совместимость (ABI) не гарантируется.

Установка создаёт CMake-пакет `TtsFront` с target `TtsFront::tts_front`:

```text
cmake --install .build/debug --prefix .build/install
```

Потребитель задаёт `CMAKE_PREFIX_PATH` на абсолютный путь к `.build/install`,
вызывает `find_package(TtsFront 0.2.7 CONFIG REQUIRED)` и подключает
`target_link_libraries(app PRIVATE TtsFront::tts_front)`.

Automatic context-sensitive Russian stress is available through the optional, parity-verified ONNX/Silero backend when it is built
and a verified Silero bundle is configured through `TextFrontendOptions::silero_bundle_path` or
the `TTS_FRONT_SILERO_BUNDLE` environment variable. If no bundle is configured, the frontend
preserves deterministic output and emits `AutomaticStressUnavailable`; it never searches a
working-directory default, downloads a model, or accesses an external cache.

Encoding contract: all public `std::string`/`std::string_view` text is UTF-8, and project source files are UTF-8. MSVC targets compile with `/utf-8`.

`StressMode::Disabled` и `resolve_stress=false` полностью отключают semantic stress; dictionary pronunciation replacement при этом продолжает работать. `StressMode::Automatic` использует доступные dictionary decisions и optional Silero backend, а при отсутствии ONNX backend или verified bundle добавляет `AutomaticStressUnavailable`.

`StressMode::AutomaticHomographsOnly` requests automatic stress only for words in
Silero's homograph catalog. Ordinary words such as `документы` receive no automatic
stress decision. Explicit U+0301 accents and pronunciation-dictionary overrides
remain authoritative; without the backend, dictionary behavior and
`AutomaticStressUnavailable` are unchanged. `Automatic` and the default
`DictionaryOnly` policy are unchanged. Model-specific accent rendering remains
the consumer's responsibility.

Русское cardinal agreement ограничено [каталогом из 14 существительных](docs/russian-noun-catalog-behavior.md).
Если исходная словоформа уже согласована с числом, учитывается род:
`2 задачи → две задачи`, `1 окно → одно окно`, `21 сообщение → двадцать одно сообщение`.
Это не полноценная морфология: новые исправления неправильных форм,
падежных конструкций после `до/из/после/за` и цифровых русских ordinal forms
не входят в контракт. Для них сохраняется прежнее поведение; `7 книга`
остаётся policy gap, без угадывания смысла.

Намеренно не поддерживаются в v0.2.7: произвольная семантическая disambiguation дат/чисел, полноценная Unicode NFC normalization и phone/URL spoken rendering. Неоднозначные/неподдержанные случаи сохраняются или сопровождаются warning, а не угадываются молча; leading-zero Russian years сохраняются атомарно с одним `UnresolvedNumber`, включая контекстные формы и неподдержанные диапазоны. Для совместимости смешанных фраз по умолчанию используется `MixedLanguagePolicy::DominantLanguage`; `SegmentCandidates` назначает каждому technical token язык ближайшего надёжного lexical owner в bounded-сегменте, использует fallback при отсутствии owner и сохраняет token при неоднозначности.

Знаковый числовой кандидат после нечислового двоеточия сохраняется атомарно:
например, `OpenAI:−2 задачи` получает полный `UnresolvedNumber`, а независимое
следующее число после `;` обрабатывается отдельно.
Границы описаны в [signed-colon policy](docs/signed-colon-preservation.md).

Silero/ONNX является optional-компонентом: verified bundle модели не входит в поставку библиотеки и не скачивается автоматически. Приложение передаёт путь через `TextFrontendOptions::silero_bundle_path` или `TTS_FRONT_SILERO_BUNDLE`.

Исследовательские решения и provenance источников описаны в [docs/research/source-survey.md](docs/research/source-survey.md).

Silero Stress Phase 1 reference receipt: [docs/research/silero-phase1.md](docs/research/silero-phase1.md).

Порядок следующих функциональных этапов и критерии перехода зафиксированы в [docs/roadmap.md](docs/roadmap.md).

## Разработка

`clang-format` — canonical formatter для C++-кода. Локальные команды:

```text
cmake -S . -B .build/format -DTTS_FRONT_CLANG_FORMAT=clang-format
cmake --build .build/format --target format
cmake --build .build/format --target format-check
```

Перед отправкой PR запускайте `format-check`.

## Quality baseline

Релизный baseline и текущий corrective-отчёт расширенного EN/RU-корпуса описаны в
[docs/quality-baseline-v0.2.0.md](docs/quality-baseline-v0.2.0.md),
[docs/quality-current-v0.2.0-corrective.md](docs/quality-current-v0.2.0-corrective.md) и
[docs/quality-baseline-v0.2.1.md](docs/quality-baseline-v0.2.1.md),
[docs/quality-baseline-v0.2.2.md](docs/quality-baseline-v0.2.2.md), а также
архивами [v0.2.1](tests/quality/archive/v0.2.1/README.md) и
[v0.2.2](tests/quality/archive/v0.2.2/README.md). Audit отдельно считает
правильные преобразования, обоснованные сохранения, лишние отказы и неправильные/частичные
преобразования; snapshot фиксирует counts, mismatch IDs, фактические outputs и diagnostics. Новые
расхождения, пересечения `UnresolvedNumber`, рассинхронизация генератора, нарушения UTF-8,
warning spans и утечки служебных markers останавливают тест.

Текущий working baseline v0.2.7 содержит 776 кейсов: `672` correct transformations,
`104` justified preservations, `0` unnecessary refusals и `0` incorrect/partial results.
Квалификация и оставшиеся ограничения: [v0.2.7 release checklist](docs/release-v0.2.7.md).

## Workspace layout

- `.build/` contains CMake build trees and install/consumer staging, such as
  `.build/debug`, `.build/release`, `.build/format`, `.build/benchmark`, and
  `.build/consumer`.
- `.temp/` contains downloaded SDKs, probes, reports, and temporary source
  checkouts. It is not a build directory.
- Future project-owned third-party dependencies belong in direct submodules at
  `external/<name>`, with one documented entry per dependency in `.gitmodules`.
  Do not create an empty `external/` directory or `.gitmodules` file.


## LimiNode Lab

[Сайт лаборатории](https://liminode.github.io/ru/) · [Страница проекта](https://liminode.github.io/ru/projects/tts-front-cpp/) · [Поддержать лабораторию](https://liminode.github.io/ru/support/)

[Исследование Qwen3-TTS](https://liminode.github.io/ru/journal/qwen3-tts-research/)
