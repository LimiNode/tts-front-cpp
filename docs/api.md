# API design

`TextFrontend` has no mutable global state and is safe to reuse from multiple
threads. Configuration is passed through `TextFrontendOptions`; dictionaries are
non-owning `const` pointers and must outlive the call.

`TextFrontendResult` contains the original, normalized and pronunciation texts,
pronunciation metadata, and warnings.

## Pronunciation text and rewrite intervals

Use `pronunciation_text` as the ready-to-consume frontend output. It includes
dictionary replacements, applied built-in rewrites, and any rendering produced by
the requested stress backend. Don't reconstruct it by concatenating `words`.
`WordPronunciation` describes individual tokens in `normalized_text`, not the
sequence of edits. The first token in a replaced span can carry the output for the
entire span; a later token can have empty `pronunciation` because the span already
covers it.

In `dictionary_replacements` and `automatic_rewrites`, each entry replaces the
half-open interval `[offset, offset + input.size())` in `normalized_text` with
`output`. These are UTF-8 byte coordinates in the same string, **not** in
`original_text` or in the progressively rendered output. With explicit Russian
language, for example:

| `normalized_text` | One rewrite (offset:length) | `pronunciation_text` |
|---|---|---|
| `RTX 4090` | `0:8`, including the space and digits | `эр ти икс сорок девяносто` |
| `HTTP/2` | `0:6`, including the slash and digit | `аш ти ти пи два` |

Neither list is guaranteed to be sorted. For custom rendering, combine the two
lists and sort the combined edits by increasing byte offset in `normalized_text`.
For example, with Russian, initialism expansion and dictionary replacements for
`HTTP/2` and `замок`, the input `HTTP/2 и замок, RTX 4090 и МГУ` can yield
dictionary offsets `10, 0` and automatic offsets `34, 22`. Replay the edits at
`0, 10, 22, 34` to obtain `протокол и крепость, эр ти икс сорок девяносто и эм гэ у`.

Walk the unchanged source once: copy the gap before each interval, emit its
replacement once, and advance to its end. Skip words, separators, and combining
marks already covered by the interval. Preserve bytes outside the
intervals, including explicit accents. Both technical defaults and optional
initialism expansion can produce `automatic_rewrites`; technical reading does
not require `expand_initialisms`.

`stressed_vowel` is a zero-based vowel ordinal, never a byte or Unicode code-point
offset. A dictionary entry that leaves a token's spelling unchanged can still
provide an ordinal without a `dictionary_replacements` entry. For a changed token,
its dictionary ordinal applies to the replacement, not the original spelling.
A phrase's dictionary stress decision can carry the ordinal for the phrase
replacement rather than a value on each covered word. An explicit U+0301 in
the text is separate from semantic ordinals. With `diagnostics=true`, the result
can include explanatory stress decisions without an ordinal; these aren't
requests to insert an accent.

The [installed-package consumer](../tests/consumer/main.cpp) replays the
deterministic intervals and compares them with `pronunciation_text` in
`DictionaryOnly` mode. The two rewrite lists do not describe all automatic
stress backend output; for that output, use `pronunciation_text` directly.

## Warning source coordinates

`TextWarning::offset` and `TextWarning::length` use UTF-8 byte coordinates into
`TextFrontendResult::original_text`. They are not offsets into `normalized_text`,
cleanup intermediates, protected-marker text, or regex-stage inputs.

For a warning tied to a concrete source fragment, `length > 0` and the pair selects
the exact original byte range. A zero `length` means that the diagnostic is global
and has no concrete source span, for example `UnsupportedLanguage` or unavailable
automatic stress. Whole-input diagnostics such as invalid UTF-8 may cover the full
original input, including a range beginning at byte offset zero.

The normalization pipeline preserves source provenance through cleanup, protected
technical spans, grouped-number collapse, and length-changing replacements before
emitting span-based warnings.

`TextFrontendResult::has_uncertainty()` is true whenever processing emitted a warning,
including invalid UTF-8, unsupported language, unresolved numeric candidates, and an
unavailable automatic stress backend.

## Dictionary

Dictionary files use a dependency-free JSON array:

```json
[{"pattern":"Qwen","pronunciation":"квен","match":"case_insensitive"},
 {"pattern":"замок","pronunciation":"замок","stressed_vowel":1}]
```

The same entries can be added with `add_token`, `add_case_insensitive_token`, and
`add_phrase`. Loading is transactional and fail-closed: syntax errors, duplicate
keys, invalid UTF-8, and invalid schema do not mutate an already loaded dictionary.

Phrase entries match complete token sequences, choose the longest match, and do not
rescan dictionary output.

## Pipeline

Processing runs once in a fixed order: UTF-8 validation, optional spacing cleanup,
language detection, language normalization with protected technical spans, explicit
dictionary replacement, built-in technical pronunciation and optional
conservative initialism expansion, then stress resolution. Dictionary matches
take precedence over overlapping built-in rewrites. The core has no network,
Python runtime, or TTS-engine dependency.

## Automatic initialisms

`TextFrontendOptions::expand_initialisms` is disabled by default. When enabled,
only a small Russian allowlist is expanded (`ВК`, `ООО`, `РФ`, `МГУ`, `ФСБ`,
`МФЦ`, and `ИП`). The expansion is case-sensitive and applies only to the exact
uppercase forms. Ambiguous lexical acronyms such as `НАТО`, `МИД`, and `ЗАГС`,
lowercase words, mixed-case forms, Latin abbreviations, punctuation, and opaque
Unicode spans are preserved unchanged. Each applied expansion is reported in
`TextFrontendResult::automatic_rewrites`; it is intentionally separate from
`dictionary_replacements` and does not encode backend-specific stress markers.

For model-specific spelling or brand names, use an explicit dictionary entry, for
example a word replacement for `CUDA` or a phrase replacement for `Visual Studio`.
The frontend keeps these semantic replacements separate from any future TTS adapter
rendering (such as `+` or combining-accent syntax).

For `Language::Auto`, the default `MixedLanguagePolicy::DominantLanguage` keeps
the conservative whole-input behavior: Cyrillic selects Russian and input without
Cyrillic selects English. Mixed Cyrillic/Latin input uses the Russian policy and
emits an `AmbiguousNormalization` warning.

Applications that need explicit foreign-language number/unit candidates to be
normalized locally can opt into `MixedLanguagePolicy::SegmentCandidates`. The
policy keeps technical identifiers and surrounding prose in the dominant language;
only recognized currency/unit candidates are delegated to the matching formatter.
Ambiguous mixed input still emits `AmbiguousNormalization`, and unsupported or
malformed candidates remain fail-closed with their source warning.
