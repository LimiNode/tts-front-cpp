# Ordinary-path research (#103)

Intent: measure ordinary text processing, not change its contract. This standalone
consumer links unchanged source trees at v0.2.6, `8950219`, and v0.2.7. Its owner
is benchmarks/research; it does not participate in the installed library or root
build. No production, API, oracle, release archive, or runtime dependency change.
Short conversation, independently authored explanatory prose, numeric and web
surfaces, mixed scripts, explicit accents, length, and dictionary cases are kept
in `workloads.hpp`. These are workloads/observations, not new gold expectations.

## Reproduce on Windows / MinGW

Put `c++`, CMake and Ninja on PATH. From the repository root:

```powershell
git worktree add --detach .temp/ordinary-path/v026 45c259d6ece497e3033b0e306235fc67976ce49f
git worktree add --detach .temp/ordinary-path/pre027 8950219c7981e5854a8f5b73218d82985d22ae65
./benchmarks/ordinary_path/run.ps1 -Build -Samples 300 -Rounds 3
./benchmarks/ordinary_path/cold.ps1 -Samples 100
python benchmarks/ordinary_path/analyze.py .temp/ordinary-path/results .temp/ordinary-path/analysis
```

The v027 source must be v0.2.7 plus research-only files; the runner verifies source,
root CMake and package CMake files against the pinned baseline before a build.
It accepts a research commit only if those production inputs are unchanged.
Do not silently benchmark later production changes. No worktree is created
or deleted by the runner. After preserving results, remove only these temporary
worktrees with `git worktree remove`.

The standalone CMake project also works as an ordinary C++17 consumer on other
platforms. The runner's logical CPU 16 pin is specific to this research machine;
adapt and report affinity on other hardware. Do not compare absolute timings
between machines/compilers. Re-run in reverse order when a small delta matters.

## Measurement definitions

- `ordinary_latency` has **no allocation hooks**. `ordinary_allocations` replaces
  global C++ new/new[] including aligned and nothrow forms. Its selfcheck directly
  verifies three calls and 835 requested bytes. A startup coverage probe also
  requires heap-backed std::string and std::vector allocations to reach the hooks.
  MinGW links libstdc++ statically **only in this counter binary**: otherwise DLL
  string allocations bypass the replacements. The latency binary keeps its
  original dynamic linkage. It counts calls on the measuring thread resolved to
  these replacements, not C malloc, peak/live memory, other threads, or native ORT
  allocations. Ignore timings from this instrumented binary. The initial
  dynamically linked allocation pilot was discarded after this coverage check.
- Each timed call ends when the result is returned. Result destruction and the
  observer run outside call latency. `loop_calls_s` includes destruction, timer,
  sample bookkeeping and a constant-size observable sink; serialization and
  sorting are outside that interval. It is measured loop throughput, not the
  reciprocal of a percentile. Clock-floor rows bound tiny kernel measurements.
- Ten warmup calls precede each deterministic row. Case/mode order is shuffled
  with the same seed across versions. Version order rotates across rounds.
  Constructor and first process in a **fresh process** are separate. A cold
  process is not a cold OS file cache or a cold CPU. The main runner collects
  three first-call samples; the supplemental `cold.ps1` adds 100 fresh processes
  per case. Cold p99 still has only one or two observations in its upper tail.
- Raw samples are preserved; pooled quantiles use the empirical nearest-rank
  definition. With 900 calls, p99 has only nine observations in its upper tail.
  Round median ranges help distinguish drift from stable differences, but are
  not confidence intervals. No pass/fail latency threshold is imposed on CI.
- Dictionary construction is outside process latency. Sizes 0/32/256/1024 include
  one matching entry at the end and otherwise misses; exact token, folded token,
  and phrase dictionaries are separate. Direct lookup microbenchmarks distinguish
  absent/present tokens. Length cases repeat whole ordinary sentences, not one
  adversarial token. EN-on-RU and RU-on-EN rows are controls, not a weighted
  production traffic mix.
- Kernel timings use the same source revision but are **non-additive**. E.g.
  `signed_colon_with_mapping` includes mapping construction and destroys temporary
  warnings before return. It is not the exclusive cost of that production stage.
  Copies of result/word containers measure materialization, not all metadata
  construction. No attribution is inferred just by summing these rows.
- `outputs` saves exact original/normalized/pronunciation bytes and ordered
  warning codes, messages and byte spans. Version differences are observations
  requiring classification, not a reason to edit quality golds.

## Optional Silero measurement

Use the pinned verified bundle and ORT 1.30.0 SDK from the release evidence:

```powershell
./benchmarks/ordinary_path/run.ps1 -Build -Onnx -Samples 100 -Rounds 3
```

The runner places the SDK DLLs beside each executable to prevent a different ORT
on PATH from taking precedence. The backend constructor (hash validation, runtime
data and model/session load), first backend call, warmed semantic backend, and
warmed frontend are separate. The semantic backend includes tokenization, data
lookup, tensor preparation and model work; it is **not pure Session::Run time**.
Selective mode is measured only where available, without implementing #101/#102.
No voice, Qwen runtime, or audio-quality claim is involved.

`ordinary_inference` separately prepares real embeddings/WordPiece tensors for
the same sentence outside the timer, then times just the ORT `Session::Run` API
(including its output allocation, excluding output destruction). Session names,
tensor wrappers, model/data load and validation are outside that measurement.
It uses the production session owner: graph optimization ALL, intra/inter-op
threads both one. From a results directory under `.temp`, run the absolute path
to `.build/ordinary-v027-onnx/ordinary_inference.exe BUNDLE 300`. It writes
`session-raw.csv` in the current directory; preserve it under a distinct filename
before another run. This isolates three graph calls, not a reconstruction of the
semantic backend's routing or a claim that every frontend call runs each graph.

## Optional localization sampler

MinGW `gprof` returned an empty profile on this machine; it is not attribution
evidence. The optional `RESEARCH_WINDOWS_SAMPLING=ON` build uses a main-thread-only
instruction-pointer sampler (no system-wide tracing). Build flags are the same
`-O3 -DNDEBUG -std=c++17`, plus `-g1`. Run from an evidence directory under `.temp`:

```powershell
cmake -S benchmarks/ordinary_path -B .build/ordinary-sampling -G Ninja -DCMAKE_BUILD_TYPE=Release -DRESEARCH_WINDOWS_SAMPLING=ON
cmake --build .build/ordinary-sampling -j 8
# from .temp/ordinary-path, using an absolute executable path:
# ordinary_latency.exe calls 30000 1 ru_short/ru
```

`sampling.csv` records module/RVA. Add the executable's PE preferred image base
before passing its addresses to `addr2line -f -C -i -e ordinary_latency.exe`.
DLL PCs have no source attribution without matching symbols. Sampling is a flat
PC distribution, not a call tree or exclusive stage accounting. Scheduling and
suspension perturb this build: never use its latency as an absolute result.

Selfchecks cover fixture encoding/count, dictionary sizes, quantiles, allocation
forms, and a public processing smoke. Format the C++ files using the repository
formatter; root format-check sees them through the existing benchmark glob.
