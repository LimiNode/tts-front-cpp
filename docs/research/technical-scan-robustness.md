# Technical scanner robustness: first F-01 corrective

Baseline: `6e3b100737e36b48761f2ea85eabb7524b7e4d1c` (v0.2.7).
Investigation and fixture adaptation date: 2026-12-04.

## Scope and contract

This is the technical-pattern portion of F-01, not a complete regex robustness
fix or a completed repository audit. Replace the technical catalog's execution
mechanism, preserving its byte grammar, alternative priority, greedy endpoints,
and leftmost non-overlapping ranges. Admission, source mapping, diagnostics,
dictionary precedence, and pronunciation policy are unchanged.

`technical::scan_pattern_ranges()` owns all eleven technical grammars. Its
internal `Pattern` enum replaces regex-address dispatch. URL, dotted numeric
components, and identifiers now use iterative scanning; the two existing
iterative email implementations use the same typed entry point. A maximal
identifier run caches its endpoint and delimiter information, so failed starts
do not rescan the remaining suffix. Numeric-percent admission retains its
special dollar alternative's priority over the general identifier alternative.

The alternative of retaining regex execution leaves both the recursive-stack
failure and failed-search quadratic behavior. Increasing the stack, truncating
input, and language-wrapper guards do not meet the contract. A new regex engine
or generic parsing framework is unnecessary for these fixed byte grammars.

This does not change whole-token technical pronunciation boundaries (F-04),
marker ownership (F-03), or the repeated protection passes (F-07). In particular,
the existing partial-pronunciation cases must not be presented as fixed here.
Public API, working oracle, published archives, Qwen, and #101/#102 semantics
are untouched.

## Actual baseline reproduction

The probes link the real library, not extracted copies of the algorithms.
Local toolchain: Winlibs GCC 14.2.0, x86-64 MinGW UCRT, Release `-O2 -g1
-DNDEBUG`. The default PE stack is 2 MiB and was not changed. These local runs
are not Linux 8 MiB-stack evidence.

With 50,000 payload bytes, baseline public `TextFrontend::process()` crashes
for plain ASCII letters, a long URL, `v1.` followed by digits, and a digit run
in RU. The actual RU percent and generic-number regex components also crash.
GDB reports SIGSEGV in recursive libstdc++ `_Executor::_M_dfs` /
`_M_handle_repeat` / `_M_rep_once_more`. The saved evidence contains individual
traces, the probe source, binaries, build settings, and compiler provenance.

For `technical::scan_protected_ranges()` on a failed identifier search, both
libraries and probe binaries use GCC 14 Release `-O3 -DNDEBUG`. Three samples
of at least 35 ms per size give the following median milliseconds:

| ASCII letters | Baseline GCC 14 Release | New GCC 14 Release |
| ---: | ---: | ---: |
| 500 | 5.321 | 0.00819 |
| 1,000 | 22.019 | 0.01584 |
| 2,000 | 96.431 | 0.03185 |
| 4,000 | 403.263 | 0.06278 |

Fitted doubling growth is **4.25x before / 1.98x after**: the same 3.25 threshold
rejects the baseline and accepts the corrective. The maximum comparison size
is 4k because the old implementation exhausted the unchanged Windows stack at
8k. This is a technical-discovery comparison, not a whole-frontend speedup or a
portable latency guarantee. The committed gate also covers public paths.

## Compatibility and resource checks

- `technical_scanner_tests.cpp` compares the ordered offset/length ranges for
  every grammar with independent, pinned v0.2.7 regex literals on bounded
  inputs. It covers exhaustive strings, Cartesian neighbors, all 256 byte
  values next to tokens, and deterministic grammar-piece inputs: **54,905
  inputs / 603,955 range comparisons**. The old recursive regexes run only on
  short test inputs; production does not use them.
- Separate component regressions use 100,000-byte runs for URL, version, HTTP,
  GPU whitespace, identifiers, hash digits, and signed-dollar admission.
- Sixteen timeout-bounded CTest subprocesses exercise 100,000-byte letters,
  URL, valid identifier, and invalid identifier through the public frontend
  in RU, EN, Auto, and SegmentCandidates. They require exact original,
  normalized, and pronunciation text, no warnings, and no replacements.
- An actual-base/new public-result differential covers **9,072 calls**:
  seven technical/URL/email prefixes, four signs, nine numeric/grouped/
  currency/unit cores, nine combining/lexical/connector/punctuation tails,
  and all four modes. Every third row enables a dictionary override. The
  serializer compares all public result fields, including metadata and
  ordered diagnostic messages/codes/byte spans. Both serialized outputs have
  SHA-256 `929096d8a228082829a977b6cc0f106a2a01fd392165c2469f2c49becafbb453`.
  These are compatibility observations, not a new semantic oracle.
- `tts_front_benchmark --technical-scan-scaling` measures two scanners and
  three public workloads in four modes (14 loads), at 1k/2k/4k/8k payload
  bytes. Each size uses three samples of at least 35 ms; the median enters a
  fitted log growth calculation. A doubling factor over 3.25 fails. Local
  GCC 14 factors were 1.91–2.46; GCC 16 factors were 1.99–2.18. Other local
  builds overlapped some measurements; absolute timings are not compared
  between toolchains. The old document scaling gate is still an F-13 issue.

Local GCC 14 Debug and Release CTest: **31/31 each**, with the unchanged
default Windows stack. This includes fixture, header, corpus, and strict
archive checks. Format-check and install-consumer pass. Working baseline:
**776 / 672 / 104 / 0 / 0**. Linux GCC 14 at 8 MiB, MSVC, Clang, and real
Silero/ORT checks require exact-head CI; local Windows results do not replace
those gates. Consult the Draft PR checks for their current status.

## Remaining F-01 failure: not hidden by the passing tests

The new technical component handles `v1.` plus 100,000 digits, but the complete
frontend does not yet do so safely. After this change, GDB still reproduces a
SIGSEGV on `v1.` plus 50,000 digits in RU, inside the language-owned
`protect_typed_continuations()` measurement-regex prepass, before technical
shielding. A GCC 16 end-to-end attempt also exceeded a 30-second timeout.
The test executable accepts `version ru` as a manual reproducer, but this is
not registered as a passing CTest and is not included in the sixteen safe
public workloads above. Unbounded digit-run handling also remains unfinished.

The next F-01 slice must replace the language-owned numeric/capture recognition
using the shared numeric scanner/admission interfaces while preserving capture
semantics, boundaries, and source spans. It must include numeric/currency/mixed
paths, not add a special guard for long versions or move protection ad hoc.

The accompanying [inventory](technical-scan-regex-inventory.csv) records the
baseline definitions and this batch's disposition. There are 58 definitions,
50 with syntactically unbounded repetition. This batch replaces 11 technical
definitions (8 unbounded; 2 emails were already iterative). **47 regex
definitions remain, 42 unbounded.** Those counts are a static inventory, not
proof that every remaining expression has independently crashed.

## Remediation ledger

Statuses distinguish this investigation from the supplied independent audit.
No unimplemented finding is marked fixed solely because baseline CI is green.

| Finding | Current status | Evidence and next boundary |
| --- | --- | --- |
| F-01 regex robustness | REPRODUCED; STILL_OPEN | Actual-library stack traces; technical portion corrected here, language paths above remain. |
| F-02 Silero n-gram resources | STILL_OPEN | Supplied component evidence; not independently rerun against production in this slice. Separate model-derived bounded n-gram corrective, exact accumulation/inference parity required. |
| F-03 protected integrity | STILL_OPEN | Supplied collision evidence; no claim of independent public-API reproduction here. Separate mapped-range ownership corrective. |
| F-04 technical pronunciation | STILL_OPEN | Existing boundary policy deliberately retained; public-API confirmation and common whole-token boundary fix are separate. |
| F-05 rewrite metadata | STILL_OPEN | Supplied loop analysis; not independently profiled in this slice. Ordered sweep/lookup needs metadata parity. |
| F-06 duplicate rendering | STILL_OPEN | Supplied source analysis; no pipeline restructuring here. One pronunciation plan is separate. |
| F-07 repeated indices | STILL_OPEN | Technical protection still reconstructs document/index per pattern. No stale-index reuse introduced. Ordinary-path research is in Draft #105. |
| F-08 decimal document scans | STILL_OPEN | Language callbacks unchanged. Corrective belongs with #103, not this technical matcher. |
| F-09 dictionary indexing | RESEARCH_ONLY | Size/load/lookup benchmarks required before an index decision. |
| F-10 diagnostics coupling | RESEARCH_ONLY | Preservation/publication contract must be documented before changing it. |
| F-11 JSON nesting | STILL_OPEN | Reported static risk; actual parser/loader subprocess reproduction still required. |
| F-12 numeric ownership | RESEARCH_ONLY | Bounded simplification proposal needed; no global rewrite authorized. |
| F-13 test/scaling quality | STILL_OPEN | This batch adds technical end-to-end and fitted-growth coverage, not a complete test-infrastructure fix. |

The regex-address dispatch was a consequence of patch accumulation: two email
correctives selected behavior by regex identity while leaving the broader
catalog recursive. This batch removes that dispatch and the runtime regex
catalog instead of adding another address exception. It does not claim that
all scanners should collapse into one parser or that line-count growth alone
proves architectural debt. Existing UTF-8, edit/source-map, language-domain,
and oracle contracts are retained.

## Reproduction and evidence

For ordinary builds (no runtime/network dependency added):

```sh
cmake -S . -B .build/technical-review -DCMAKE_BUILD_TYPE=Release
cmake --build .build/technical-review --parallel
ctest --test-dir .build/technical-review --output-on-failure
.build/technical-review/tts_front_benchmark --technical-scan-scaling
```

Use the existing `gcc14-standard-stack` CI jobs for actual Linux GCC 14 Debug
and Release with `ulimit -s 8192`; do not increase the stack. The actual-base
probe uses a source export of the exact baseline, not a second Git worktree.
Its source and commands are preserved with the traces outside temporary
directories under `C:/_repoz-backups/tts-front-cpp/technical-scan-robustness/`.
Compiler provenance: Winlibs release `14.2.0posix-12.0.0-ucrt-r3`, asset
`winlibs-x86_64-posix-seh-gcc-14.2.0-mingw-w64ucrt-12.0.0-r3.7z`, verified
against publisher SHA-256
`0475a96b4d687a3b85dd979a982883ed9172c55b2516e953664232d46471096f`.
User-supplied independent probe ZIP SHA-256:
`78926f50c3bb3b9f682363c17971f269aef8922cfbaba37bde4e47b5f4783f96`.

All corrective PRs remain Draft for independent review. No merge, release,
tag, archive rewrite, or v0.3.0 feature work is part of this batch.
