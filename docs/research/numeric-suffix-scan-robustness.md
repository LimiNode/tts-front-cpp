# Numeric suffix reuse: continuous invalid exponent chains

Base: `7c0afccabcc4fab55463efb3ad4c796e4cc1819d` (Draft #108).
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
numeric-boundary, or special-input guards. `AdmissionMemo` uses the same suffix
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

## Evidence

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

## Reproduce the public differential

The harness is checked in as `tests/public_result_probe.cpp`; evidence does
not depend on an untracked `.temp/ru108-public/` directory. It writes one
byte-encoded record per call directly to an explicit output file. Compile the
same source against each actual library, not extracted scanner copies.

Example commands (choose the same compiler and flags for both libraries):

```sh
mkdir -p .temp/numeric-differential/base
git archive --format=tar --output=.temp/numeric-differential/base.tar 7c0afccabcc4fab55463efb3ad4c796e4cc1819d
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

To qualify the gate against the base, compile
`benchmarks/numeric_suffix_benchmark.cpp` against the base library and run
`plain ru`; it must fail the fitted-growth limit. Do not change the limit to
make an old implementation pass.

## Remaining work

F-01 is **STILL_OPEN**. The Russian generic/percent/decimal recognition and
English mixed malformed regex conversions remain separate work. Actual GCC 14
public probes still crash in the English measurement prepass on 50,000 digits,
in English mixed malformed discovery on a mixed long version, and in Russian
genitive discovery on `после <50,000 digits>%`. No stack increase, truncation,
input masking, or stage disabling is used here.

This is not a proof of linearity for arbitrary whole documents. The adjacent
`1e+2x` repeated chain still shows quadratic full-pipeline work: 4,000 / 8,000
repetitions measured approximately 1.48 / 5.47 s after this change. Its many
separate diagnostic/protection ranges distinguish it from the one atomic
invalid chain. It is not marked fixed or silently dropped from the report.
F-02/F-03 and the other audit findings remain separate tasks. The duplicate
suffix catalogs noted in #108 are not changed in this corrective.
