# Russian typed-continuation prepass: second F-01 slice

Baseline before this slice: merge `af3bbc480901b7ac1ace943c0a5b1ba654235ddc`
(PR #106 on top of #107). Working oracle remains `776 / 672 / 104 / 0 / 0`.
This Draft changes no public API, oracle, release archive, or Qwen code.

## Scope

The first technical-scanner corrective removed recursive execution from the
technical catalog, but a long Russian input still entered language-owned
`protect_typed_continuations()` before technical shielding. The first reachable
path was `admission_measurement`; after that path was removed, the same
long-input probe reached `scan_unsupported_currency` and `admission_currency`.

This slice replaces recognition for those three typed-admission families with
iterative, language-owned functions in `russian/admission.cpp`:

- `scan_admission_measurements()` reuses `NumericSurface`, a bounded admission
  unit catalog matching the old grammar, and shared admission for continuations.
  It does not infer units from suffixes or copy the broader Russian surface
  classifier into the normalizer.
- `scan_unsupported_currency()` now scans numeric/grouped cores and the existing
  Russian ruble/symbol forms without regex backtracking. It keeps unsupported
  currency surfaces atomic and lets shared `scan_admission()` own continuations.
- `scan_admission_currencies()` handles the supported ruble admission boundary;
  formatting and currency semantics remain unchanged.

The normalizer still uses the existing typed `WarningSink`, protected spans,
source edits, overlap checks, and `scan_admission`. Year, generic-number,
percent, decimal, measurement-formatting, and mixed-language regexes are not
converted in this PR. No universal parser or 47-regex translation is proposed.

## Reproduction and result

Using the actual GCC 14 Release library with the unchanged Windows stack,
`v1.` plus 50,000 digits previously crashed in the Russian typed prepass. On
this slice the public probe returns the original text unchanged in about 75 ms
with no warning. A 100,000-byte Russian version regression is registered as a
separate CTest and requires exact original/normalized/pronunciation text.

The direct component probes for Russian `percent` and `generic_number` with
50,000 digits still crash when invoked directly. They are intentionally not
claimed fixed: those formatter/admission paths are the next F-01 slice.
The remaining English mixed malformed scanner can likewise fail on a long
mixed version; the existing mixed URL/identifier workloads exercise only the
safe technical paths. This PR does not hide those open defects.

## Compatibility checks

- Existing full `tts_front_tests` currency, combining, sign, grouped-number,
  and lexical-neighbor expectations pass without oracle changes.
- The complete local Release CTest has **41/41** passing tests, including the
  quality corpus, immutable archive checks, the new 100k Russian version
  regression, and genuinely mixed Cyrillic/Latin URL and identifier workloads
  in RU, EN, Auto, and SegmentCandidates.
- The existing 9,072-call public-result differential remains line-identical
  after this slice when compared as serialized records (the generated local
  file encoding differs, so byte hashes are not compared). No working oracle
  update is included.
- Unknown workload and language arguments in the long-input harness now fail
  with exit code 2 instead of silently selecting a fallback case.
- A dedicated bounded differential compares the old pinned measurement and
  currency regex ranges with production at-match scanners, including signs,
  whitespace, punctuation, combining marks, and malformed grouping.
- A new fitted-growth gate covers grouped-number misses, combining-mark tails,
  and long Russian versions. All three local slopes are below 2.1x.

## Open status

F-01 remains **STILL_OPEN**. The next language-owned slice must address the
remaining reachable generic/percent/decimal recognition and English mixed
malformed paths through shared numeric admission, with bounded differential
tests and exact diagnostics. Long-input tests must stay subprocess- and
timeout-bounded; stack size must not be increased.

F-02 through F-13 remain separate findings. In particular, Silero n-gram
resource safety and protected-span integrity are not coupled to this change.

## Ownership cleanup

The production `admission_measurement` and `admission_currency` regex members
are removed. `classify_genitive_surface()` now calls the same bounded at-match
owners as the typed prepass; only the separate percent regex remains in that
function. The original regex literals remain only in the independent parity
test, where they are reference data rather than runtime code.
