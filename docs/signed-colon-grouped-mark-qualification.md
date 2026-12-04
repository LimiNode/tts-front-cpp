# Signed-colon grouped-mark qualification

## Compared revisions and method

The independent probe uses only the public `TextFrontend` API. It was compiled
unchanged against separate Release libraries with MinGW GCC 16.1 at:

- Actual main: `8950219c7981e5854a8f5b73218d82985d22ae65`.
- Previous Draft: `fdef4751634eecbcc631f296e96bc9f46ac33906`.
- Reviewed HEAD: `85cb0b836bdce49d0faa99833f618062d57eee00`.
- The grouped-mark corrective, prior to integration with merged #98.

The first three revisions are not interchangeable. In particular, `fdef475`
already contains signed-colon behavior and cannot establish pre-PR provenance.
Main subsequently gained only `.github/FUNDING.yml` in `ff13a98` before #98
merged as `fab7f1b8ee9006438388bfbf23d7467873b6e3c3`.

Each revision has 2,880 observed rows: RU, EN, Auto DominantLanguage and
Auto SegmentCandidates; unsigned, plus, ASCII minus and Unicode minus;
no currency and both dollar/sign orders; ten grouped cores; six tails.
The cores place one or repeated U+0301 marks in the first, intermediate or
final group, include four groups, and have Latin/Cyrillic lexical continuations.
Tails cover EOS, semicolon, exclamation, em dash/prose, an independent following
number, and a numeric slash continuation. Each row records original, normalized
and pronunciation text and ordered diagnostic codes with UTF-8 byte spans.
Generated probe output is evidence, not an approved quality oracle.

| Mode | Rows | main vs reviewed differences | previous Draft vs reviewed | reviewed vs corrective |
| --- | ---: | ---: | ---: | ---: |
| RU | 720 | 483 | 243 | 270 |
| EN | 720 | 187 | 199 | 270 |
| Auto DominantLanguage | 720 | 429 | 235 | 270 |
| Auto SegmentCandidates | 720 | 437 | 235 | 270 |

These are complete-result differences, not counts of regressions. All 720
unsigned observations are byte-identical between main and the corrective.
Relative to reviewed HEAD, the corrective changes exactly 1,080 rows with
bare marks in the first/intermediate groups. The other 1,800 rows, including
ordinary grouping, final-group marks and lexical continuations, are unchanged.

## Exact original reproduction

Input / `original_text`: `OpenAI:-2 002́ 003 задачи; 4` (35 UTF-8 bytes).
Both output fields equal the text below. `A` is `AmbiguousNormalization`;
`U` is `UnresolvedNumber`. Diagnostics are listed in emitted order.

| Revision / mode | normalized and pronunciation text | Ordered diagnostics |
| --- | --- | --- |
| main / RU | `OpenAI:-два 002́ три задачи; четыре` | `U@10:5` |
| main / EN | `OpenAI:-2 002́ three задачи; four` | `U@7:8` |
| main / Auto, Segment | `OpenAI:-два 002́ три задачи; четыре` | `A@0:35; U@10:5` |
| previous Draft and reviewed / RU | `OpenAI:-2 002́ три задачи; четыре` | `U@7:8` |
| previous Draft and reviewed / EN | `OpenAI:-2 002́ three задачи; four` | `U@7:8` |
| previous Draft and reviewed / Auto, Segment | `OpenAI:-2 002́ три задачи; четыре` | `A@0:35; U@7:8` |
| corrective / RU | `OpenAI:-2 002́ 003 задачи; четыре` | `U@7:25` |
| corrective / EN | `OpenAI:-2 002́ 003 задачи; four` | `U@7:25` |
| corrective / Auto, Segment | `OpenAI:-2 002́ 003 задачи; четыре` | `A@0:35; U@7:25` |

Partial rewriting of this reproduction predates #100, but the reviewed version
does not match main exactly. Calling it unchanged inherited behavior was too broad.

## New regression found by neighboring qualification

EN input / `original_text`: `OpenAI:-2́ 002 003 задачи; 4` (35 UTF-8 bytes).
Both output fields are identical in each row.

| Revision | Output | Ordered diagnostics |
| --- | --- | --- |
| main and previous Draft | `OpenAI:-2́ 002 three задачи; four` | `U@7:8` |
| reviewed | `OpenAI:-2́ two thousand three задачи; four` | `U@7:4` |
| corrective | `OpenAI:-2́ 002 003 задачи; four` | `U@7:25` |

This worsens main and therefore cannot be deferred as an unchanged limitation.
The shared scanner now distinguishes bare marks from a lexical suffix when
deciding whether another digit group belongs to the same candidate. It reuses
the numeric surface's existing core and continuation endpoints; it does not
parse digits/UTF-8 again, add a language guard or introduce a string exception.
This also fixes the original reproduction instead of blessing it in the oracle.

## Verification and disposition

The new direct matrix in `signed_colon_tests.cpp` has 2,664 checks across the
four modes, three signs, three currency placements, eight grouped cores and
nine tails, plus intermediate Latin/Cyrillic lexical-boundary controls. Its
expected text and spans use source literals, not production scanner outputs.
Compiled against reviewed HEAD's library, this regression fails on the first
marked grouping. It passes with the corrective. Existing punctuation, ordinal,
noun, dictionary and numeric-neighbor tests remain unchanged.

`check_result()` now checks bounds and decoded codepoint offsets for both ends
of every diagnostic. It no longer compares byte fields copied by
`span_from_bytes()` with those same arguments. Exact golden spans remain.

Pre-integration Debug/Release CTest: 14/14 each. Format-check passes; baseline
remains `776 / 672 / 104 / 0 / 0`, including archive/generator checks. The ninth
marked-group scaling load fits 2.04x (limit 3.25x). Full post-rebase verification
and exact-head CI must be checked separately.

Because production behavior changed, #100 stays Draft for corrective review.
It must not be merged on the strength of the earlier conditional approval.
Issue #95 remains open until verification against merged main. No oracle,
snapshot, published archive, version, tag or release is changed here.

Deferred nonblocking work: selective inference [#101](https://github.com/LimiNode/tts-front-cpp/issues/101),
metadata surfaces [#102](https://github.com/LimiNode/tts-front-cpp/issues/102),
ordinary-path measurements [#103](https://github.com/LimiNode/tts-front-cpp/issues/103),
and the Qwen null-ordinal warning [qwen3-tts-bridge-cpp#343](https://github.com/LimiNode/qwen3-tts-bridge-cpp/issues/343).
