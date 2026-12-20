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

- Measurement and currency discovery reuse the shared sign/digits prefix
  scanner and bounded Russian suffix matchers. Only shared admission walks
  continuations after a recognized core.
- `scan_unsupported_currency()` now scans numeric/grouped cores and the existing
  Russian ruble/symbol forms without regex backtracking. It keeps unsupported
  currency surfaces atomic and lets shared `scan_admission()` own continuations.
  A monotonic cursor retains the grouped suffix once per chain; it does not skip
  nested starts. Raw matches are qualified separately from expanded spans.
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
- The earlier 9,072-call technical-scanner matrix is historical coverage; it
  did not establish Russian grammar parity. The grammar-specific comparison
  below uses actual builds of the base and corrective.
- Unknown workload and language arguments in the long-input harness now fail
  with exit code 2 instead of silently selecting a fallback case.
- The dedicated bounded differential uses the three exact literals from
  `af3bbc4`: 6,324 inputs with eight comparisons each, plus ten pinned
  combining-projection cases. It checks full discovery, raw and expanded
  unsupported-currency ranges, anchored endpoints and genitive classification.
- The scaling gate checks recognition results as well as fitted growth through
  8,000 repetitions. It covers grouped misses and nested hits, combining tails,
  exponent chains, repeated ordinary genitive and mixed malformed candidates,
  long valid and malformed numeric surfaces, and protected Russian versions.
  All 14 workloads passed on GCC 14.2 Release (1.93–2.21× fitted growth per
  doubling); the existing 3.25× threshold is unchanged.

## Second corrective: evidence and review reconciliation

The supplied extracted probe (SHA-256
`17435d99ae8183da530c20b2c198a7c26d10cf8899023d0ab01cf38da082a54d`)
motivated the cases below. Findings were checked against actual GCC 14.2
Release builds of `af3bbc4`, reviewed head `072fdc0` and the corrective.

The grammar-derived public comparison ran **22,888** calls with RU, EN,
Auto/DominantLanguage and mixed SegmentCandidates, with spacing cleanup on
and off. It serialized all public result fields, including ordered warning
codes, messages and byte spans, words, dictionary replacements, automatic
rewrites and stress decisions. The reviewed head differed in **2,331** calls
(641 text changes); the corrective output is byte-identical to the base
(SHA-256 `aa21d7b4589ff53040c9169a29772622e86e0b726776574bd7b81b74675a67e4`).
The local comparison source and result records are under `.temp/ru108-public/`.
This is bounded evidence, not a proof of equivalence for all input.

| Findings | Result on corrective | Evidence |
| --- | --- | --- |
| R108-01 / C01 | Retain eligible nested currency starts; advance by only the matched raw core or current digit run. | For `1 001 ₽`, `1 001 001 ₽`, and `1 001,1,234 руб.` the recovered raw/expanded spans are `2:7`, `6:7`, and `6:13`. Full RU text and warning assertions match the base; 8,000-group hits are about 0.42 ms. |
| R108-02 | Bounded unit catalog retained; no enumeration over combining prefixes. | Component mark-tail and full range parity tests. |
| R108-03 / C04 | Restore original match ordering and byte lookahead, and remove beginning-only sign expansion. | Full grammar and public differential above. In particular `+2 кгfoo` returns the old warning span `1:9`, and `2 кѓа` is again preserved with warning `0:10`. |
| R108-04, R108-05 / C02, C06 | Use existing decoded document and one bounded combining projection in genitive. Reuse literal, space and ruble matching and typed protection. Remove all three replaced production regex definitions. | At 1,000 calls the anchored genitive lookup took 171.46 → 0.63 ms, and actual mixed malformed discovery 201.56 → 7.81 ms (five-run medians). |
| R108-06 / C03 | Use the shared prefix endpoint without entering scientific or lexical continuations in discovery. | All three typed scans over 8,000 repeats of `1e+x`: about 1.77 s → 2.34 ms. A separate public-path cost in the inherited combining prepass is still open; this number measures only the converted scanners. |
| R108-07, R108-08 | Keep exact text and empty warnings on long protected version, with a 30-second CTest timeout. | Dedicated long-input test, plus genuinely mixed technical controls in four modes. |
| C05 | Restore legacy ASCII whitespace before the currency suffix; grouping still requires one space or tab per group. | Independent ranges, public results in both cleanup modes, and direct `2\n₽` preservation with warning `0:5` when cleanup is disabled. |

## Currency-chain corrective (review of 7c0afcc)

Discovery was linear, but each raw core could expand the same long tail again.
The neutral scanner now shares attached endpoints and completed admission
outcomes within one document, kind and grammar. It separates typed-core tails
from candidate-surface tails and never reuses a plain continuation outcome
when the original dollar prefix changes the stopping rule. Debug checks guard
these lifetimes. No nested start is skipped: in `+1руб+2 руб./4` raw ranges
`0:8` and `8:10` yield `0:20`. The second core reaches beyond the first.
The year pass asks the existing prefix scanner whether it needs a full surface.
Mixed discovery and combining admission share surfaces and mark positions;
otherwise a preserved chain would be visited again in the Russian pass.

Run `tts_front_benchmark --russian-typed-scaling` on a Release build with
benchmarks enabled. GCC 14.2 Windows, 500–8,000 repetitions, median of three
samples, fitted growth per doubling, unchanged 3.25× limit:

| Workload | 7c0afcc | Corrective | Corrective at 8,000 |
| --- | ---: | ---: | ---: |
| Raw `+1руб` | 2.10× | 2.41× | 2.51 ms |
| Expanded | 4.01× | 2.11× | 3.25 ms |
| Public RU | 3.62× | 2.03× | 81.4 ms |
| Public SegmentCandidates | — | 1.98× | 363 ms |
| Public RU `1кг/…/1кг` | — | 2.04× | — |

All 19 workloads passed. In addition to the prior parity suite, 280
connector/amount pairs compare cached and uncached admission at every
codepoint (unit, currency and contextual kinds). Debug and Release CTest
passed 41/41 each. The 22,888-call comparison still has the digest above.
The #109 public harness at `c89be25` (39,560 calls), the independent review
matrix (66,640), growing tails (384) and signed neighbors (10,880) were
byte-identical to both reviewed builds. These are compatibility checks,
not approval of partial grouped-currency reading or overlapping warnings;
those ownership changes belong to a separate behavior PR.

## Open status

F-01 remains **STILL_OPEN**. The next language-owned slice must address the
remaining reachable generic/percent/decimal recognition and English mixed
malformed paths through shared numeric admission, with bounded differential
tests and exact diagnostics. Long-input tests must stay subprocess- and
timeout-bounded; stack size must not be increased.
The continuous `1e+x` chain also still grows quadratically through inherited
full-pipeline work, including `protect_combining_suffix_candidates()`. The
public scaling control uses independent short malformed exponent candidates;
only the typed scanner gate covers the continuous chain.

F-02 through F-13 remain separate findings. In particular, Silero n-gram
resource safety and protected-span integrity are not coupled to this change.

## Ownership cleanup

The production `admission_measurement`, `admission_currency`, and
`admission_unsupported_currency` regex members are removed.
`classify_genitive_surface()` uses the same bounded suffix matchers as the typed
prepass. The separate percent regex remains reachable there. The three
converted literals are retained as executable references only in the
independent parity test.
