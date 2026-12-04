# Changelog

## 0.2.7

- Added data-driven Russian cardinal agreement for a bounded catalog of 14
  nouns. Already-agreed source forms select the numeral's gender, including
  compound numbers; mismatched forms, governors and Russian digital ordinals
  do not acquire a new repair policy. Existing `ошибка` compatibility remains.
- Fixed overlapping signed-number edits in `SegmentCandidates`.
- Replaced recursive UTF-8 email matching and quadratic ASCII email searches
  with iterative matching that preserves the existing byte grammars. Added
  GCC 14 Debug/Release gates with the standard 8192 KiB stack and email scaling.
- Added opt-in `StressMode::AutomaticHomographsOnly`, using Silero's existing
  homograph routing. `DictionaryOnly` remains the default; `Automatic` is
  unchanged. Explicit accents and dictionary overrides retain priority; an
  unavailable backend keeps dictionary behavior and the existing diagnostic.
- Dictionary replacements consume trailing source combining marks rather than
  attaching them to replacement text. Replacement `stressed_vowel` metadata,
  when present, controls its stress; explicit accents without a dictionary
  replacement remain unchanged.
- Added atomic preservation of signed numeric/currency candidates after a
  nonnumeric colon, with one complete `UnresolvedNumber` span. Grouped cores
  remain atomic across combining marks; independent following phrases/numbers
  remain outside the candidate. Added scanner scaling and real Silero
  stress/dictionary/numeric integration regressions.
- Expanded the separately reviewed working oracle from 751 to 776 cases:
  `672/104/0/0` (correct transformation / justified preservation / unnecessary
  refusal / incorrect or partial). Published `v0.2.x` archives are unchanged.
- Verified text/effective-text stress handling and the real Silero/ORT bundle;
  this is not an audio-quality or contextual-prediction guarantee. Selective
  inference optimization, stress metadata clarification and ordinary-path
  overhead remain separate work (#101–#103); Qwen adapter warning #343 is
  outside this library. See [release qualification](docs/release-v0.2.7.md).

## 0.2.6

- Added configurable technical-pronunciation fallback for `Language::Auto`;
  the default remains English, while `std::nullopt` and invalid
  `Language::Auto` fail closed by preserving the technical token.
- Added bounded local ownership for `SegmentCandidates`: punctuation/newline
  segments, nearest reliable lexical owners, and preservation when ownership is
  absent or ambiguous. Mixed-script lexical runs are not treated as owners.
- Technical pronunciation changes only `pronunciation_text`; normalized text,
  diagnostics, UTF-8 byte spans, dictionary precedence, and the 751-case
  working baseline remain unchanged. Published `v0.2.x` quality archives are
  immutable.
- Adding `auto_fallback_language` preserves source compatibility for aggregate
  initializers that omit trailing fields, but changes the public struct layout;
  binary/ABI compatibility is not guaranteed.

## 0.2.5

- Added atomic fail-closed handling for Russian four-digit leading-zero years,
  including `В/За/Архив 0999`, signed forms, continuations and unsupported
  year ranges; each preserved candidate keeps its UTF-8 byte span and emits one
  `UnresolvedNumber` diagnostic.
- Preserved technical neighbors and existing contextual year behavior while
  extending regression coverage to RU, Auto and SegmentCandidates.
- Updated the working EN/RU quality baseline to 751 cases: `651/100/0/0`
  (correct transformation / justified preservation / unnecessary refusal /
  incorrect or partial).
- Public API, CMake targets and published quality archives were unchanged.

## 0.2.4

- Added Russian contextual date agreement after `до`, including UTF-8-aware
  whitespace and boundary handling for spaces, tabs, newlines, and NBSP.
- Preserved fail-closed behavior for malformed dates and unsupported
  continuations with complete source spans and `UnresolvedNumber` diagnostics.
- Consolidated Russian ordinal-day nominative and genitive forms into one
  behavior-preserving formatter table.
- Standardized documented workspace paths: CMake builds and staging use
  `.build/`, while SDKs, probes, reports, and temporary checkouts use `.temp/`.

## 0.2.3

- Исправлена атомарная обработка currency-prefix форм для `$`, `€`, `£` и `¥`, включая знаки, пробелы, grouped и decimal values.
- Устранены partial rewrites после currency и unit candidates для connectors `#`, `/` и `%`; неподдержанные поверхности сохраняются целиком с одним `UnresolvedNumber`.
- Продолжены fail-closed combining-suffix и scanner-first boundary policy в EN/RU/Auto/SegmentCandidates.
- Добавлены regression tests для currency-prefix и continuation matrix. Подтверждены Debug/Release, GCC/Clang/MSVC, ONNX и install-consumer CI.
- Quality oracle и опубликованные архивы `v0.2.0`–`v0.2.2` не изменялись; baseline продолжает наследоваться от `v0.2.2`.

## 0.2.2

- Improved English spoken dates and year rendering (`January second`, ordinal days,
  and conversational years).
- Added Russian contextual agreement for counts and genitive decimal contexts,
  and expanded unit formatting for decimal measurements.
- Preserved terminal punctuation and normalized bracketed numeric values without
  unnecessary warnings.
- Clarified mixed-language dominant-language detection and recorded the reviewed
  399-case EN/RU quality baseline (`345/54/0/0`) in an immutable archive.

## 0.2.1

- Исправлены fail-closed границы signed и scientific numeric candidates, включая Unicode-знаки, continuation и embedded cases.
- Технические URL, email и идентификаторы (`RTX`, `CUDA`, `GPU`, `API`, `C++`) сохраняются целиком даже при наличии scientific-подстрок.
- Устранены частичные переписывания и квадратичный путь в technical numeric admission.
- Зафиксирован строгий EN/RU quality baseline: 373 кейса (`324/34/2/13`); оставшиеся 15 mismatch-ID явно сохранены в snapshot для следующего quality-цикла.

## 0.2.0

- Добавлена opt-in политика `MixedLanguagePolicy::SegmentCandidates` для локальной нормализации поддержанных числовых, валютных и единичных конструкций в смешанном тексте.
- Технические диапазоны строятся единым индексом, а восстановление вложенных technical markers выполняется одним sweep без повторной пересборки всего текста.
- Укреплён fail-closed admission: malformed foreign candidates сохраняются целиком с единым `UnresolvedNumber`, включая Unicode punctuation, signed currency и attached lexical suffixes.
- Проектная версия и CMake package version обновлены до `0.2.0`.

## 0.1.0

First stable release of `tts-front-cpp`.

- deterministic Russian and English normalization, including dates, times,
  decimals, currencies, units, grouped numbers and protected technical spans;
- fail-closed numeric and technical admission with UTF-8-aware boundaries;
- UTF-8 source-mapped diagnostics and preservation of unsupported input;
- pronunciation dictionary, phrase matching and explicit rewrite precedence;
- semantic stress representation with conservative Russian initialism support;
- optional, parity-verified Silero automatic stress backend through ONNX Runtime;
- verified bundle provenance/hash validation and persistent private sessions;
- CMake install/export package and install-consumer support;
- cross-platform GCC, Clang and MSVC CI coverage.

The Silero/ONNX backend is optional. The verified model bundle is not included
in this release and is not downloaded by the library; applications configure its
root through `TextFrontendOptions::silero_bundle_path` or
`TTS_FRONT_SILERO_BUNDLE`.

Document-scale throughput, allocation reduction, broader normalization and
additional languages remain planned post-v0.1 work.
