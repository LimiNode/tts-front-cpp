# Numeric suffix reuse: continuous invalid exponent chains

Base: `ea230db640c83b40d19f09685f770a25486fee24` (Draft #108).
This is a stacked, partial F-01 corrective. #108 stays Draft; no merge or
release is requested. Public API, language policy, oracle, and archives stay
unchanged. Working quality baseline: `776 / 672 / 104 / 0 / 0`.

## Contract and scope

Overlapping numeric starts can query the same invalid exponent, lexical suffix,
and continuation repeatedly. Reuse those endpoints in a single immutable
`Utf8Document` and surface kind, without skipping any nested numeric start.
Each start retains its own sign, digit core, exponent state, and byte span.
The cache is discarded before changing text or candidate kind.

The shared scanner owns reuse. Language callers do not introduce connector,
numeric-boundary, or special-input guards. `AdmissionCursor` uses the same suffix
cache instead of maintaining a second implementation. Technical initial
punctuation without a lexical stem cannot reuse a stem-dependent endpoint.
The scientific source index creates its cache only after finding an exponent;
ordinary text without scientific candidates needs no new index there.
Space is O(codepoints + combining marks), independent of candidate count.

Russian combining admission consumes its already-scanned `CandidateSurface`.
It no longer repeats the surface scan or computes a full admission result that
cannot be used when no relevant combining mark exists. Its pre-existing
numeric-continuation fallback remains exclusive to the full RU prepass; mixed
and genitive discovery retain their narrower contracts.

Positive controls include signed and unsigned exponent chains, marks inside
and outside the candidate, units/currency, lexical and connector tails, and
independent punctuation. Neighbors include ordinary words after a mark,
Cyrillic and ASCII suffixes, EOS, grouped numbers, URL/email/technical tokens,
and dictionary overrides. No diagnostic is added, removed, or reordered as an
intended behavior change.

## R109-01 / R109-02: growing suffixes

The shared admission cursor and RU combining-path changes are now in #108.
On top of that base, the numeric cursor stores the result of a scan by **start
codepoint and grammar**. Numeric continuations with and without lexical
consumption use separate tables. The run following a slash or percent sign
admits digits as well as letters and marks, unlike an ordinary lexical run.
Only nonempty lexical and whitespace runs share a table: their first
codepoints are disjoint. Each table is allocated on demand and is bounded by
the number of document codepoints. Debug checks enforce document and surface
kind. Nothing persists across edits.

Keeping just the last result fails when complete and invalid exponents alternate:
`1e+x1e+2x` repeated plus a long word alternately queries a local word and
the shared final word. The scanner-only gate deliberately visits every
numeric start, checks that every invalid exponent reaches the end, and
checks their count. Scanner-only timing excludes frontend policy and is
reported separately from public timing.

## Initial evidence on c89be25 vs 7c0afcc

Windows local toolchain: Winlibs GCC 14.2.0, Release `-O2 -g1 -DNDEBUG` and
Debug; default stack unchanged. These local runs are not Linux 8 MiB-stack
evidence. The existing CI GCC 14 Debug/Release jobs check that separately.

- 100,000 bytes of continuous `1e+x` through actual `TextFrontend::process()`:
  base approximately 24.2 s, corrective approximately 0.19 s in RU. Text is
  byte-identical with one `UnresolvedNumber` at `0:100000` and message
  `Unsupported numeric-like candidate preserved verbatim`.
- The committed full-pipeline scaling gate rejects the actual base library:
  RU plain chain, 1,000 / 2,000 / 4,000 / 8,000 / 16,000 repetitions took
  40 / 145 / 541 / 2,122 / 8,407 ms; fitted doubling 3.81x, exit 1.
- All 12 corrective scaling workloads pass: plain, mixed-script, and marked
  suffix in RU, EN, Auto, and SegmentCandidates, with fitted doubling
  1.92–2.11x. Median of three samples at each of five sizes; 3.25x limit
  unchanged. These are full public calls, not scanner-only timings.
- GCC 14 Debug and Release CTest: 54/54 each. The 12 new subprocess cases use
  100,000-byte chains, test both spacing options, exact text, ordered diagnostic
  codes/messages/byte spans, and marker leakage; each has a 30-second timeout.
- Cursor/uncached parity: 42,456 inputs, eight surface kinds, every codepoint,
  including invalid starts and punctuation without a lexical stem. Every
  `CandidateSurface` field and continuation endpoint is compared.
- The committed public harness runs 39,560 calls: the former #108 matrix plus
  exponent/lexical-chain neighbors and deterministic generated strings, in four
  modes with spacing cleanup on/off. All public fields, ordered warnings,
  messages, spans, words, dictionary/rewrite metadata and stress decisions are
  serialized. No exceptions; base and corrective streams are byte-identical:
  `ef6c0703b9d1e2123cd80523ac7e121740d9d443ec9f5af50090e58e666caeab`.

The same small ordinary-text probe found no slowdown in sampled short and
16 KiB Russian / 11 KiB English documents. This is a regression check, not a
claim to fix ordinary-path performance.

## Evidence after synchronizing with ea230db

Local Windows GCC 14.2 Release, median of three, five sizes (1,000 to
16,000 repetitions), same fitted doubling limit of 3.25x. The CI benchmark
without arguments checks 29 public and five scanner workloads, including
the original twelve. All 34 pass. The typed prepass gate also passes 19/19.

| Input | Layer | c89be25 | Corrective | Time at 16,000 (old → new) |
| --- | --- | ---: | ---: | --- |
| `1e+x` × n + ` 1` × n | RU | 3.79x | 2.16x | 14.01 s → 228 ms |
| `1e+x` × n + ` /` + `x` × n | RU | 3.07x | 2.06x | 1.48 s → 144 ms |
| Same numbers | Scanner | 4.09x | 2.15x | |
| Same slash | Scanner | 3.96x | 2.22x | |
| Alternating exponents + word | Scanner | 3.57x | 1.97x | |

The old public slash timing alone did not trip the threshold on this host.
The isolated gate rejects both old paths. Independent GNU linker counters
at n=2,048 also show the difference: digit checks for numbers fell from
25,698,368 to 528,450 and letter checks for slash from 8,634,410 to 245,800.
At n=1,024 the new counts were 264,258 and 122,920 respectively.

GCC Debug and Release pass 79/79 tests each. The 37 public chain tests
exercise both spacing policies with the original 30 s timeouts. They cover
both reported tails in all four modes, neighboring percent/word/digit-leading
tails, and a following sentence with an independently rewritten number.
The uncached comparison now checks 42,465 inputs, including interleaved
numeric endpoint queries with lexical consumption off, on, then off again.

Compared with both previous heads and the synchronized base: no differences
or exceptions in 117,464 public calls (not unique inputs). The 39,560-call
project stream retains the SHA-256 above. The review's independent 66,640
calls, 384 tail probes and 10,880 additional calls were also compared.
This includes pre-existing partially rewritten amounts and overlapping
warnings: parity does not approve their behavior. Ownership changes belong
in a separate corrective.

## Reproduce the public differential

The harness is checked in as `tests/public_result_probe.cpp`; evidence does
not depend on an untracked `.temp/ru108-public/` directory. It writes one
byte-encoded record per call directly to an explicit output file. Compile the
same source against each actual library, not extracted scanner copies.

Example commands (choose the same compiler and flags for both libraries):

```sh
mkdir -p .temp/numeric-differential/base
git archive --format=tar --output=.temp/numeric-differential/base.tar ea230db640c83b40d19f09685f770a25486fee24
tar -xf .temp/numeric-differential/base.tar -C .temp/numeric-differential/base
cmake -S .temp/numeric-differential/base -B .build/numeric-differential-base -DCMAKE_BUILD_TYPE=Release -DTTS_FRONT_BUILD_TESTS=OFF -DTTS_FRONT_BUILD_EXAMPLES=OFF -DTTS_FRONT_BUILD_BENCHMARKS=OFF
cmake --build .build/numeric-differential-base --parallel
cmake -S . -B .build/numeric-differential-new -DCMAKE_BUILD_TYPE=Release -DTTS_FRONT_BUILD_BENCHMARKS=ON
cmake --build .build/numeric-differential-new --parallel
c++ -std=c++17 -O2 -I.temp/numeric-differential/base/src tests/public_result_probe.cpp .build/numeric-differential-base/libtts_front.a -o .temp/numeric-differential/base-probe
.temp/numeric-differential/base-probe .temp/numeric-differential/base.txt
.build/numeric-differential-new/tts_front_public_result_probe .temp/numeric-differential/new.txt
cmp .temp/numeric-differential/base.txt .temp/numeric-differential/new.txt
ctest --test-dir .build/numeric-differential-new --output-on-failure
.build/numeric-differential-new/tts_front_numeric_suffix_benchmark
```

For negative controls, repeat the archive/build step for the previous head
`c89be255df2fdf0c9929714cbbee819f965a6c63`. Compile the **current**
`benchmarks/numeric_suffix_benchmark.cpp` against that revision's headers
and library together (the cursor layout changed). Run `numbers scanner`,
`slash scanner`, and `interleaved scanner` individually. Each failed the
same fitted-growth limit in the negative-control run.

## Remaining work

F-01 is **STILL_OPEN**. The Russian generic/percent/decimal recognition and
English mixed malformed regex conversions remain separate work. Actual GCC 14
public probes still crash in the English measurement prepass on 50,000 digits,
in English mixed malformed discovery on a mixed long version, and in Russian
genitive discovery on `после <50,000 digits>%`. No stack increase, truncation,
input masking, or stage disabling is used here.

The related `digits en` case in `tts_front_numeric_chain_tests` reproduces
the English measurement regex stack failure on a single 16,000-digit run
after a slash, on both c89be25 and the corrective. It is not a passing
English gate. That full run is tested for RU and the shared scanner;
all four public modes check a digit-leading `/12` plus 16,000 letters.

This is not a proof of linearity for arbitrary whole documents. The adjacent
`1e+2x` repeated chain still shows quadratic full-pipeline work: 4,000 / 8,000
repetitions measured approximately 1.48 / 5.47 s after this change. Its many
separate diagnostic/protection ranges distinguish it from the one atomic
invalid chain. It is not marked fixed or silently dropped from the report.
F-02/F-03 and the other audit findings remain separate tasks. The duplicate
suffix catalogs noted in #108 are not changed in this corrective.
