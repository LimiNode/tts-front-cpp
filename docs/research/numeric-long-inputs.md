# Long numeric inputs: F-01 verification

This change builds on the boundary refactor (`c987f33`, #111). It targets
the remaining workloads in [the #109 report](numeric-suffix-scan-robustness.md).
It does not redefine admission, change the public API or update the quality
corpus and published archives.

## What changes

* Input-length digits, grouped fields, decimal fractions and whitespace
  are consumed iteratively. Bounded suffix and calendar matches keep their
  language-specific spellings. A recognizer still supplies a **core**, not
  the extent of a rejection: edge and continuation decisions belong to
  `scan_admission`. Consumed delimiters still participate in source mapping.
* The mixed scanner retains the original byte-oriented delimiter classes.
  A fallback such as the integer in `$1.2x` is significant even if another
  pass subsequently shields the whole candidate. A mixed test needs both
  scripts outside technical tokens to exercise segmented processing.
* Repeated exponent starts reuse the numeric and contextual cursors.
  Literal marker collisions are indexed once instead of searching the whole
  document for each protected range. Adjacent marker lookups use sorted
  source runs. Preserving one warning for an entire `1e+x` chain is not a
  substitute for preserving the separate, ordered ranges of `1e+2x`.
* Decimal owner and continuation queries use an index of fields instead of
  walking backwards. The mixed owner cutoff on multibyte text is reproduced
  for compatibility, not generalized. A change to this cutoff would need
  its own behavior review.
* Decoding is scoped to an immutable input. No document is decoded for
  every match; candidate-free formatter passes can skip decoding entirely.
  The text can change between passes (e.g. technical shielding), so an
  index must never retain a view into a replaced buffer.

## Public replay

Use [the boundary replay](numeric-boundary-admission.md#differential-replay)
from this checkout with two additional sets: append `numeric-paths` and
`mixed-fields` to the loop. The generator and probe in this tree supply
all inputs. Repeat with `c987f3390ab927076223941acacfc9f205b3b016` as the
reference to compare just this change. The seven original output hashes
are unchanged. Additional file hashes (SHA-256):

| Set | Calls | SHA-256 |
| --- | ---: | --- |
| numeric-paths | 22,176 | `b1cc11eb955bd8cc252778e093903c50adf0d154bf4a8f338a39ed3d3a61ca78` |
| mixed-fields | 49,152 | `39a41e908e1f24b2f348c2a78fbc2820a9adb49f8754dcc2e6565442432d2e58` |

All 368,040 records matched across the three builds, including source bytes,
both output strings, stress and dictionary metadata, ordered diagnostics and
their byte spans. For example, in RU the warning in `xВ 2024 году9` starts
at byte 1 and spans 17 bytes; in segmented Auto the numeric warning follows
the global diagnostic and covers 4:14. Merely checking text misses this case.

**Not a clean bill of health for diagnostics.** In `numeric-paths`, 14
distinct inputs with both cleanup settings still have overlapping numeric
warnings in SegmentCandidates (28 calls, also on the two references).
For `1234,2 000 кѓ`, the result stays literal with `7:10` (mixed candidate)
then `0:10` (Russian decimal). Other examples include `Цена: 1234,2 000 mm`
and `Цена: -1234,2 000 MB`. Changing the owner or suppressing a warning here
would change public behavior. Review those separately before release.

## Mixed component replay

This supplemental comparison covers both language scanners, malformed
ranges and the formatters. It is not a substitute for public replay. It
runs 37,988 generated cases and 50,000 seeded mixtures. After normalizing
line endings to LF the output of each build has SHA-256
`cb4ef758d63a6f611de0c694fd52a50c630f56fb43f5f5f5a6af66448725878f`.
Use the worktrees and static libraries from the public replay:

```sh
c++ -std=c++17 -O2 -I.temp/ref-441/src tests/mixed_numeric_probe.cpp .build/ref-441/libtts_front.a -o .build/ref-441/mixed
c++ -std=c++17 -O2 -Isrc tests/mixed_numeric_probe.cpp .build/boundary/libtts_front.a -o .build/boundary/mixed
python3 -B tools/compare_mixed_numeric.py .build/ref-441/mixed .build/boundary/mixed
```

## Scaling and standard-stack tests

```sh
cmake -S . -B .build/long -DCMAKE_BUILD_TYPE=Release -DTTS_FRONT_BUILD_BENCHMARKS=ON
cmake --build .build/long --parallel
ctest --test-dir .build/long --output-on-failure
.build/long/tts_front_numeric_suffix_benchmark
.build/long/tts_front_benchmark --russian-typed-scaling
```

The numeric suffix gate retains the original sizes and 3.25x limit, restores
the previously excluded English / Auto / segmented digit tails and adds
complete exponents, malformed decimals and long fields. There are now 47
suffix and 19 Russian typed measurements. CTest runs both cleanup settings
in four modes; the diagnostic checks include exact byte offsets, lengths,
counts and ordering. The long tests do not raise stack limits. The MinGW
executable here has a 2 MiB stack reserve. CI also runs GCC 14 with 8192 KiB.

Representative local MinGW GCC 16.1 Release results (seconds at largest
size, fitted growth across five sizes, no guarantee about other machines):

| Full pipeline | Largest case | Seconds | Doubling |
| --- | ---: | ---: | ---: |
| `plain ru` | 100,000 bytes | 0.204 | 1.99x |
| `complete ru` | 20,000 repetitions | 1.161 | 2.07x |
| `complete_mixed segment` | 20,000 repetitions | 1.067 | 2.12x |
| `decimal ru` | 8,000 fields | 0.653 | 2.02x |
| `decimal segment` | 8,000 fields | 0.940 | 2.09x |
| `magnitude en` | 100,000 digits | 0.113 | 2.09x |
| `governed ru` | 100,000 digits | 0.291 | 1.98x |
| `version segment` | 100,000 digits | 0.141 | 2.15x |
| `tail segment` | 100,000 letters | 0.154 | 2.04x |

For `plain ru` the 100,000-byte measurement is additional; the slope
uses the original 1,000–16,000 repetitions. As a negative control, building
this same benchmark against #111 and running `complete ru` failed the
3.25x gate (3.33x; 50.91 s for 100,000 bytes under concurrent load). This
is evidence about the tested families, not a bound for arbitrary inputs.
