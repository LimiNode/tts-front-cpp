# Ordinary-path performance research (#103)

Research date: 2026-12-04. Production baseline: v0.2.7. This is a measurement
report, not an optimization or a new normalization contract. The accepted release
and cleanup are not reopened. Working oracle remains `776 / 672 / 104 / 0 / 0`.

**Result:** a repeatable explicit-language regression exists against `8950219`:
about 52 microseconds on the short RU/EN examples (+9.4% / +20.4%). The newly
unconditional technical preflight index is the leading incremental cost. Auto
already built that index and shows a much smaller increase. This is not a blanket
slowdown against v0.2.6: intervening changes had reduced several existing costs.
No production optimization was made.

## Scope and reproducibility

| Label | Exact production commit |
| --- | --- |
| v026 | `45c259d6ece497e3033b0e306235fc67976ce49f` |
| pre027 | `8950219c7981e5854a8f5b73218d82985d22ae65` |
| v027 | `6e3b100737e36b48761f2ea85eabb7524b7e4d1c` |

The [standalone harness](../../benchmarks/ordinary_path/README.md) compiles the
same C++17 consumer against each unchanged source tree. No production source,
public API, normalization semantics, oracle, release archive, or runtime
dependency changes. No implementation of #101, #102, or Qwen #343.

Machine: Windows 11 Pro 10.0.26100, two Intel Xeon E5-2696 v4 @ 2.20 GHz,
88 logical processors. Compiler: MinGW-w64 GCC 16.1.0, UCRT/posix/seh r3;
`-O3 -DNDEBUG -std=c++17`, no LTO. Deterministic measurement processes inherit
affinity bit 16 (one group-relative logical processor). There is no frequency,
NUMA, thermal, or OS-background-task control. Results are not portable latency
guarantees and cannot establish behavior on GCC 14, MSVC, or a different CPU.

There are 31 independently assembled workloads and four separate modes: explicit
RU, explicit EN, Auto DominantLanguage, and Auto SegmentCandidates. Conversation,
LLM-style instructions, technical explanations, mixed text, numeric/date/unit/
currency text, URL/email/version/identifier text, explicit accents, dictionary
overrides, and length are represented. Opposite-script explicit-mode rows are
controls, not realistic weighted traffic. No single traffic-mix average is used.
Ordinary calls use DictionaryOnly, normalization/spacing/stress resolution on,
diagnostic stress metadata/initialism expansion off; only language, mixed policy
and dictionary pointer vary. Those executables have ONNX disabled.

Three rotated version-order rounds use 300 calls per row after ten warmups;
pooled distributions have 900 calls per case/mode. Raw call latency stops before
result destruction. Loop throughput includes destruction and timer/observer
bookkeeping, but excludes serialization. Constructor, fresh-process first call,
and warmed process are separate. Quantiles are empirical nearest-rank; p99 has
only nine upper-tail observations. Round median ranges are drift checks, not
confidence intervals. Cold means a fresh process, not flushed file/CPU caches.
There are 103 fresh-process observations per cold case/mode (100 supplemental
processes and one in each main round). Constructor cold values pool 412 processes
per version. The deterministic dataset has 334,800 warmed process calls, plus
2,700 constructor measurements.

The latency executable has no allocation hooks. A separate counter executable
captures C++ new/new[] requested bytes on the calling thread. MinGW libstdc++ is
static **only in that executable**; a heap-backed string/vector startup probe
verifies interception. The initial dynamic-library counter pilot failed this
coverage requirement and its allocation results were discarded. C malloc,
native ORT allocations, peak/live memory, and other threads are not counted.
Requested bytes are cumulative traffic, not resident memory. Counter timings
must not be compared with the uninstrumented latency executable.

## Localization method

Isolated kernels measure UTF-8 decode/document creation, original source mapping,
tokenization, technical index construction, pronunciation candidate scanning,
dictionary lookup, and result/word-container copies. Current signed-colon
measurement includes mapping construction and temporary-warning destruction.
These are non-additive microbenchmarks, not exclusive pipeline-stage timers.

An optional main-thread instruction-pointer sampler provides a second kind of
evidence. It does not instrument production functions or trace other processes.
For `ru_short/ru`, 30,000 calls yielded 1,093 PCs; 807 (73.8%) resolve to regex code
or inlined regex containers, 116 (10.6%) to ntdll, 28 (2.6%) to libstdc++, and
the remaining PCs to mapping, UTF-8, tokenization, other containers/application
code, and UCRT. This is a flat, scheduling-sensitive sample, not a call tree;
DLL allocator PCs cannot be charged to their callers. Its perturbed latency is
not used as an absolute result. MinGW gprof was attempted but produced an empty
profile, so no gprof attribution is claimed.

The source explains where rescans occur:

- [frontend.cpp](../../src/tts_front/frontend.cpp): validation, technical index,
  signed-colon preparation, two tokenization passes, unconditional pronunciation
  Utf8Document, technical-pronunciation scan, word/rewrite metadata.
- [technical/admission.cpp](../../src/tts_front/technical/admission.cpp): the
  preflight index runs the ten-pattern technical catalog. `protect()` later runs
  that catalog again and constructs a document/numeric index per pattern.
- [normalizer_support.hpp](../../src/tts_front/normalization/normalizer_support.hpp):
  numeric regex replacement decodes the text before matching; language normalizers
  invoke multiple passes. No-match replacements still materialize mapped output.
- [frontend.cpp](../../src/tts_front/frontend.cpp): phrase entries are tokenized
  per call; phrase matching creates substrings inside nested token/entry loops.
- [pronunciation_dictionary.cpp](../../src/tts_front/dictionary/pronunciation_dictionary.cpp):
  token lookup traverses entries; folded lookup repeatedly lowercases candidates.

These source observations alone are **not** a finding that each rescan should be
removed. Measurements distinguish a changed cost from an existing hotspot.

## Warm deterministic results

Microseconds per call; 900 samples per cell. All rows below have identical
observed text and diagnostics against `pre027`. Cross-language explicit rows
(EN on RU input and RU on EN input) are included as controls.

| Workload / mode | Bytes | v026 median | pre027 median | v027 median | v027 p95 | v027 p99 | v027 loop calls/s |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| ru_short / RU | 80 | 613.0 | 555.9 | 608.2 | 691.9 | 883.2 | 1,624 |
| ru_short / EN | 80 | 335.8 | 310.9 | 368.0 | 432.4 | 666.9 | 2,610 |
| ru_short / Auto | 80 | 666.2 | 598.2 | 613.3 | 698.0 | 774.5 | 1,599 |
| ru_short / Segment | 80 | 821.0 | 741.6 | 754.1 | 848.8 | 1,079.2 | 1,302 |
| en_short / RU | 53 | 536.6 | 451.1 | 504.3 | 584.5 | 662.5 | 1,952 |
| en_short / EN | 53 | 299.2 | 257.4 | 309.8 | 366.3 | 399.0 | 3,142 |
| en_short / Auto | 53 | 366.0 | 303.9 | 314.4 | 382.0 | 445.8 | 3,076 |
| en_short / Segment | 53 | 429.7 | 349.3 | 362.5 | 425.6 | 522.5 | 2,674 |

Native explicit-mode round-median ranges do not overlap: RU `547.4–566.6` versus
`601.5–619.3` microseconds, EN `256.5–259.9` versus `306.2–316.5`. This is larger
than observed round drift, not an isolated p99 event. RU Auto/Segment ranges do
overlap; their +2.5%/+1.7% pooled changes do not support the same strong claim.
EN Auto/Segment increased +3.5%/+3.8%, with disjoint round-median ranges.

Other representative medians (v026 / pre027 / v027, microseconds):

| Workload / mode | Bytes | Medians |
| --- | ---: | --- |
| RU instructions / RU | 329 | 2,267.3 / 2,051.8 / 2,249.1 |
| EN instructions / EN | 193 | 990.0 / 835.2 / 1,008.8 |
| Mixed conversation / Segment | 98 | 1,054.1 / 934.7 / 952.0 |
| RU web/technical / RU | 133 | 1,422.6 / 1,258.9 / 1,371.6 |
| EN web/technical / EN | 110 | 775.0 / 688.7 / 783.9 |

Full case/mode distributions and round medians, including numbers, currency,
dates, units and technical explanations, are in the result CSVs. Throughput is
the median of three measured loop-throughput values, not reciprocal median latency.

### Length

Whole-sentence repetition, explicit RU; medians in milliseconds:

| Repetitions | Bytes | v026 | pre027 | v027 |
| --- | ---: | ---: | ---: | ---: |
| 1 | 157 | 1.129 | 1.014 | 1.128 |
| 4 | 628 | 4.204 | 3.788 | 4.169 |
| 16 | 2,512 | 16.514 | 14.911 | 16.420 |
| 64 | 10,048 | 66.678 | 60.114 | 66.291 |

The longer v027 steps grow approximately 4x for 4x the text; this workload does
not reveal a quadratic ordinary-prose regression. At 10,048 bytes, the explicit
RU increment against pre027 is 6.18 ms (+10.3%); Auto is +1.38 ms (+2.1%). This
does not replace the separately accepted pathological scaling gates.

### Constructor and cold path

Warmed `TextFrontend` construction is around 0.1 microsecond on all three builds,
near the 0.1-microsecond timer floor. It requests one C++ allocation / 80 bytes.
Do not interpret tiny constructor percentile ratios as meaningful speedups.

Fresh-process first-call median / p95 / p99, microseconds:

| Workload / mode | v026 | pre027 | v027 |
| --- | --- | --- | --- |
| ru_short / RU | 1,714.0 / 1,833.8 / 1,891.8 | 1,655.4 / 1,814.6 / 2,518.5 | 1,731.0 / 1,900.2 / 1,965.0 |
| en_short / EN | 1,134.3 / 1,235.5 / 1,263.6 | 1,096.0 / 1,246.0 / 1,309.6 | 1,150.1 / 1,291.4 / 1,323.4 |
| mixed_short / Auto | 1,988.4 / 2,128.8 / 2,188.1 | 1,871.9 / 2,014.5 / 2,029.1 | 1,904.2 / 2,040.4 / 2,182.8 |
| mixed_short / Segment | 2,495.8 / 2,614.5 / 2,643.9 | 2,409.5 / 2,591.9 / 2,658.5 | 2,391.9 / 2,596.0 / 2,612.3 |

Cold initialization is a separate millisecond-scale cost. With 103 samples,
cold p99 is only the second-largest observation; the pre027 RU outlier is not
evidence of an initialization improvement in v027.

## Allocation and dictionary cost

Corrected C++ allocation counts / cumulative requested bytes for default,
dictionary-free native short calls:

| Case | v026 | pre027 | v027 |
| --- | ---: | ---: | ---: |
| ru_short / RU | 942 / 229,251 | 909 / 230,412 | 980 / 246,148 |
| en_short / EN | 637 / 203,036 | 601 / 195,132 | 676 / 213,640 |

For the same 95-byte text, explicit RU, v027 dictionary-size effects are:

| Dictionary | Entries | Median us | C++ allocations | Requested bytes |
| --- | ---: | ---: | ---: | ---: |
| Exact token | 0 | 737.1 | 1,009 | 254,621 |
| Exact token | 1,024 | 765.6 | 1,015 | 255,149 |
| Folded token | 0 | 742.1 | 1,009 | 254,621 |
| Folded token | 1,024 | 2,194.6 | 2,039 | 286,893 |
| Phrase | 0 | 736.0 | 1,009 | 254,621 |
| Phrase | 32 | 784.2 | 1,410 | 286,621 |
| Phrase | 256 | 1,128.7 | 5,031 | 523,743 |
| Phrase | 1,024 | 2,367.7 | 18,880 | 1,378,665 |

Dictionary construction is excluded. Nonempty generated dictionaries have a
last-entry match plus misses; the size-zero case has no replacement. Folded and
phrase traversal are real size-dependent hotspots already present before v027,
not evidence that #98 introduced a new dictionary algorithm. No cache/index is
justified for small dictionaries by this experiment. Direct lookup microbenchmarks
and exact-token/Auto/EN neighbors are preserved in CSVs.

## Findings and proposed focused PR

1. **Proven changed cost: explicit-language signed-colon preparation.** In
   `frontend.cpp`, pre027 builds the technical index for Auto detection, while
   v027 also builds it for explicit RU/EN before signed-colon protection. This
   happens for plain conversation with no colon, numeric candidate, or dictionary.
   For `ru_short`, the isolated v027 index costs 43.6 us and 48 allocations /
   8,168 requested bytes, versus a 608.2-us complete call (~7.2%). The measured
   complete-call increment is 52.3 us. This index accounts for the scale of most
   of that increment, although the isolated timing is not exclusive attribution.
2. **Smaller new costs:** the same-text signed-colon pass **including mapping**
   costs 2.7 us (~0.4% of the full RU call); pronunciation Utf8Document costs
   1.1 us, 7 allocations / 3,048 bytes (~0.2%). New barrier preparation also
   decodes the text in Auto's existing index. Removing only the pronunciation
   document would not recover the explicit-mode regression.
3. **Existing hotspots:** regex work dominates the sampled ordinary call.
   Pronunciation-candidate scanning costs 19.8 us on `ru_short` (~3.3%), tokenizing
   the original text 1.8 us (~0.3%), initial mapping 0.2 us, result copy 0.4 us,
   and word-container copy 0.2 us. These last copies do not measure all metadata
   construction. There is no exclusive metadata-stage attribution and no evidence
   supporting a broad container/source-map redesign. Repeated technical and
   numeric scans are real, but removing them all is not a scoped corrective.

Recommended next PR, **only after review of this report**: defer explicit-mode
technical-index/barrier construction until the existing shared scanner establishes
that a signed-colon surface might require it. Keep the full typed endpoint and
technical shielding authoritative; a cheap impossibility check must never define
new boundaries. Reuse an existing Auto index. No language-wrapper regex/guard,
public API, global cache, dictionary index, normalization/oracle change, or shared
dependency reversal.

Expected opportunity is tens of microseconds on the short explicit-language
examples, and milliseconds on long explicit prose, on this host. It is not a
measured speedup of an implementation that does not yet exist. Benefit for Auto
will be much smaller. Main risk: a shortcut could omit protected/ambiguous signed
colon candidates and change spans. Require the existing Cartesian boundary matrix
in RU/EN/Auto/Segment, URL/email/technical shielding, byte-identical complete
results/ordered diagnostics versus v027, the quality/archive gates, and a repeat
of this paired benchmark before accepting it.

An independent later dictionary PR could investigate allocation-free phrase
comparisons and reused per-call phrase spans for large dictionaries. Do not mix
that work into signed-colon preparation. Full UTF-8 sharing, broad regex dispatch
refactors, and metadata-container changes remain hypotheses, not approved work.

## Silero / ONNX separation

Pinned source `d38096cae9bf3ac846bbb88705428f3ed3801b96`, exported source-model
SHA-256 `aecb207df9db34a079de2ba91edba2a9333839ad24de0cf17e7bc82424876786`.
The verified full native bundle has a 117,110,399-byte homosolver graph, 126,523
embedding entries of dimension 16, and 83,830 WordPiece vocabulary entries.
ORT 1.30.0 is copied beside the executables and checked by the production owner;
its DLL hash is `7E39E2BDBBA836D98071EF28620735BA36A47C554CF794585269AECC50FAB0DA`.
All three sessions use CPU execution, optimization ALL, intra/inter-op threads
one. Final measurements use the same affinity as the ordinary path. An initial
unfixed-affinity ONNX pilot was preserved separately and excluded.

The 122-byte sentence is `Дверной замок закрыт. Старый замок виден из окна.
Документы готовы.` No dictionary or explicit accents. Native semantic backend
timings include routing, embedding/WordPiece preparation and rendering, not only
inference. Backend construction includes bundle validation, runtime-data and
model/session load; its three observations are shown as medians, not reliable
tail estimates.

| Phase / mode | v026 median ms | pre027 median ms | v027 median ms | v027 p95 ms | v027 p99 ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| Backend construction/load (3 samples) | 1,268.14 | 1,237.95 | 1,272.91 | not estimated | not estimated |
| First backend call (3 samples) | 4.786 | 5.369 | 5.131 | not estimated | not estimated |
| Warm semantic backend / Automatic (300 samples) | 4.115 | 4.035 | 4.154 | 5.008 | 5.190 |
| Warm frontend, deterministic / RU (300 samples) | 0.735 | 0.653 | 0.771 | 1.021 | 1.062 |
| Warm frontend / Automatic (300 samples) | 4.969 | 4.859 | 5.246 | 6.006 | 6.268 |
| Warm semantic backend / selective (300 samples) | unavailable | unavailable | 4.011 | 4.837 | 5.118 |
| Warm frontend / selective (300 samples) | unavailable | unavailable | 5.105 | 6.104 | 6.582 |

A separate v027 executable prepares real tensors outside the timer: classifier
shape `22 x 16`, homograph sequence `1 x 18` with validated marker indices. It
reuses the production session owner. Three rounds of 300 warmed `Session::Run`
calls give:

| Graph | Median us | p95 us | p99 us |
| --- | ---: | ---: | ---: |
| stress | 25.1 | 37.8 | 44.7 |
| yo | 23.7 | 30.6 | 41.3 |
| homosolver | 1,560.4 | 1,913.3 | 2,063.3 |

Those are individual API calls with tensor/name preparation outside the timer;
output allocation remains inside, destruction outside. They are not an exclusive
breakdown of the semantic sentence call, whose routing can invoke graphs a
different number of times. Subtracting pooled medians would not provide that
breakdown. The model assets are identical across baselines. No isolated ONNX
regression is established here, and the modest selective/Automatic difference
does not prove avoided inference. #101 remains a separate investigation.

## Observed outputs and verification

Against pre027, 120/124 case-mode observations match original/normalized/
pronunciation text, ordered warning codes/messages/byte spans, word counts and
replacement counts. Only the four signed-colon controls differ (six changed
fields in total). Against v026, differences are confined to signed-colon,
RU-numeric and mixed-numeric controls: 18 changed fields, reflecting the already
accepted cardinal catalog and signed-colon behavior. These are stored in
`output-differences.csv`, not promoted to a new quality oracle. Per-word stress
metadata is not exhaustively serialized by this performance harness; #102 is
not silently adjudicated by an output-equality flag.

Local verification: root format-check, Release CTest **14/14**, Debug CTest
**14/14** (including corpus, archive, fixture, header and boundary checks), and
the standalone harness CTest **1/1 in each of six builds**. Allocation interception
passes both direct-new and string/vector coverage checks. Real bundle/session
and nonempty finite inference-output checks pass. No local install-consumer
rerun is claimed; the production/package inputs are unchanged.

The report's CSVs preserve pooled and per-round statistics, allocation/kernel
measurements, cold summaries, ONNX summaries and input/output differences.
Full raw timing samples, cold runs, output snapshots, build/test logs, source and
binary hashes, manifest and sampler evidence are preserved separately with
SHA-256 checks. No latency threshold is added to CI.

## Evidence and handoff

Curated data (342,549 bytes across 19 files):

- [Pooled distributions](ordinary-path-103/pooled.csv),
  [individual rounds](ordinary-path-103/rounds.csv),
  [baseline comparisons](ordinary-path-103/comparisons.csv).
- [Allocation counters](ordinary-path-103/allocations.csv),
  [kernel timings](ordinary-path-103/kernels.csv),
  [cold summaries](ordinary-path-103/cold-summary.csv).
- [ONNX distributions](ordinary-path-103/onnx-pooled.csv),
  [Session::Run distributions](ordinary-path-103/session-pooled.csv),
  [observed output differences](ordinary-path-103/output-differences.csv).
- [Sampling categories](ordinary-path-103/pc-categories.csv),
  [binary hashes](ordinary-path-103/binaries.csv),
  [harness input hashes](ordinary-path-103/harness-inputs.csv),
  [full raw-file checksums](ordinary-path-103/raw-files-SHA256.csv).

Complete evidence archive: 4,897,525 bytes, SHA-256
`87235D550290AB57CCA72AED69D7788A7F535817241C9A91D68D77FD9D1ACE32`.
It includes raw samples, observation snapshots, build/test/cache metadata,
symbolized PC locations and the exact profiled executable, harness sources,
and the separately labeled discarded counter/affinity pilots. Both copies match:

```text
C:/_repoz/tts-front-cpp/.temp/ordinary-path/performance-103-evidence.zip
C:/_repoz-backups/tts-front-cpp/performance-103/2026-12-04/performance-103-evidence.zip
```

After saving and verifying the evidence, the two newly created detached comparison
worktrees (`v026`, `pre027`) were removed cleanly. They can be recreated from the
pinned Git commits using the README commands. The primary worktree, existing SDK/
bundle, original release evidence and unique local branch remain. No permanent
extra clone or source worktree was left behind. Builds remain only under `.build`.

The next step is review of this research and the scoped optimization proposal,
not an automatic merge, production rewrite, or another release corrective cycle.

## Deferred decisions

No production optimization is included. Selective inference (#101), stress
metadata consistency (#102), Qwen warnings (#343), voice selection, and audio
quality remain separate. No runtime/model data provider or dictionary generator
was introduced.

## Preservation follow-through

Release evidence was copied to permanent storage outside `.temp`:

`C:/_repoz-backups/tts-front-cpp/v0.2.7/release-evidence/`

All 63 original files (17,138,329 bytes) were SHA-256 checked before/after copying;
the destination has an additional `BACKUP-SHA256.csv`. The copied all-refs Git
bundle passes `git bundle verify`. Its SHA-256 is
`D559F2263C02A112759033C6AE75390C44A43B9B02D307A0FC0837EE84D90D18`.
The original `.temp/release-evidence-v0.2.7/` is also retained. No accepted cleanup
was repeated.

The retained local branch is `behavior/russian-bounded-noun-agreement`, HEAD
`7037ea7d59ecb59d1ec013532922825d2209040b`. Its four commits unique against the
accepted main are:

| Commit | Content / disposition |
| --- | --- |
| `103eacb3c705fbaa4416fd1166b849e1cd03f5ce` | Old bounded noun-agreement prototype: separate noun module, normalizer/pattern changes, tests/inventory; 7 files, 350 insertions / 32 deletions. |
| `e4757b8358a73ed17da230a157f9b5e97253d6a0` | Technical numeric-neighbor atomicity correction in the old normalizer; 12 insertions / 4 deletions. |
| `2811434fa808ce113508cd15b66af998e36d5c0d` | Old oracle/baseline, fixtures/generator/snapshot/inventory adjustments; 38 insertions / 36 deletions. |
| `7037ea7d59ecb59d1ec013532922825d2209040b` | Ordinal characterization inventory (52 rows) and test harness; 186 insertions. |

This is an older implementation/oracle/characterization experiment overlapping
subsequently accepted work, not an automatically mergeable feature. Its semantic
and oracle changes still require a separate decision. The branch was neither
deleted, rebased, nor merged.
