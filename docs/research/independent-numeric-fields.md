# Independent fields and governed groups after #114

Behavior proposal on `d6d0950a726b8965a6351818d47f15f88675f007`.
Reading reference: `4de4e46fda5491aac02efca79582539fa96027dd` (#112).
This does not change the public API, calibration data or published archives.

## Ownership

* **R113-01** (`4ad201e`, `3d9fa36`). The language collectors already identify
  complete unit and currency cores. Admission supplies these and its existing technical,
  calendar and signed-colon barriers to the decimal index before asking for
  grouped extents. A wide integer or fraction does not by itself own the next
  number. Only a complete whitespace-linked triple can start a group. A sign
  attached directly to the fraction is still a continuation. A separate sign,
  a new numeric field such as a date or clock, a percentage, a complete core
  after a supported-width fraction, or a protected neighbor prevents capture.
  Recognition is independent of permission to rewrite: a mixed boundary
  rejection does not undo the boundary of an otherwise complete quantity.
  Other structural rules may still reject an entire range, such as a spaced
  Unicode minus. A suffix cannot split an already ambiguous group.
  The index stores the refusal extent, including attached signs and currency
  prefixes. Both mixed admission and Russian decimal refusal consult it.
* **R113-02** (`e6f51d1`). Preflight still owns complete governed groups.
  When admission sees a fragment, the Russian collector passes its **head**
  in original byte coordinates to the grouping pass. For example, the first
  three digits of an IP can look like another triple before shielding. After
  shielding, use the actual proposed edit and the same genitive support check
  before removing any whitespace. If unsupported, reserve the mapped source
  immediately and emit the warning in the existing genitive phase, interleaved
  with other governed numbers in source order. No sorting across phases,
  change to WarningSink, or repair of rendered strings.
* **R113-03** (`7a8ab7c`). The public probe reads hexadecimal records in
  binary mode. Strip a single CR only if getline consumed a following LF.
  Encoded payload bytes (including 0d and 0a) are not line terminators.
  The original evidence ZIPs are immutable.

## Direct examples

Offsets below are original UTF-8 byte offset:length, not character indices.
Both output fields are checked. Unless noted, the mode is Russian.

| Input | #114 | Proposal |
| --- | --- | --- |
| `Сумма 1234,56 12:30` | refusal 11:10 | read decimal and time independently, as on #112 |
| `Курс 1234,56 22.05.2024` | 9:11 | read decimal and date, no warning |
| `Итого 1234,56 20%` | 11:10 | read decimal and percentage, no warning |
| `Сумма 1234,56 2,5 кг` | 11:9 | read both quantities, no warning |
| `20241,2 3,14%` (field-neighbors 227817) | 0:9 | exact #112 reading, no warning |
| `Сумма 1234,56 100 кг` | 11:11 | separate `сто килограммов` |
| `Сумма 1234,56 100 кг` (NNBSP, Segment, no cleanup) | 11:18 | decimal read, literal `100 кг` with 21:8 |
| `1234,2 000 кѓ` | 0:17 | unchanged, one refusal |
| `Сумма 1234,56 100 000 кг` | 11:15 | unchanged, no partial reading of the final triple |
| `Сумма 1234,2 000 192.168.1.1` | 11:15 | same bytes, 11:10 excludes the IP |
| `после 1 200 192.168.1.1; 4` | `1200`, 11:5 | `после 1 200 192.168.1.1; четыре`, 11:5 |
| `после 2 000:5 ₽` | `2000`, 17:5 then 11:5 | `2 000`, same order; Segment keeps its single 11:11 |
| `после 1 200,15.50 $; 4` | `1200`, 17:7 then 11:5 | `1 200`, same order, independent `четыре` |
| `после 0 123 192.168.1.1; 4` | `ста двадцати трёх` | unchanged, no warning |

Spacing cleanup may normalize whitespace. With cleanup off, NBSP and NNBSP
in a refused group are preserved and counted at their original byte width.

## Verification

The default C++ calendar reproduction went from 150/250 refusals to zero.
The three independent matrices went from 40, 810 and 1,494 failures to
58/58, 1,500/1,500 and 1,494/1,494 passes respectively. The last is a
selection from the 57,495-row stream, not additional independent coverage.
Prior behavior and nonbreaking-space checks passed 34/34 and 125/125.
The original 134-row overlap check passed all 1,072 calls.

| Public streams (sets may intersect) | Calls | Changed vs #114 | Exact #112 among changed | R113-02 only |
| --- | ---: | ---: | ---: | ---: |
| 13 previous main streams | 1,377,872 | 5,927 | 4,982 | 0 |
| mini, nouns, signed, focus | 6,240 | 30 | 13 | 0 |
| neighbors-extra | 459,960 | 24,440 | 14,213 | 1,494 |
| custom | 692,344 | 24,642 | 21,082 | 18 |
| adjacent-fields | 28,416 | 3,684 | 2,970 | 336 |

The main streams include 5,287 text changes and 640 diagnostic-only
changes. Of the 945 changed rows not identical to #112, 62 changed only
diagnostics, 546 now read the fields without a numeric refusal, and 337
still have a local refusal. For example, in Segment mode `Цена: 1234,2 000 MB`
now gets a decimal and `zero megabytes`, not #112's intersecting refusals or
#114's blanket refusal. With a governor (`после 1234,2 000 MB`), the decimal
stays literal at 11:6 while the separate quantity remains readable.

Of 273,959 main-stream rows without a numeric warning on #112, 2,967
had one on #114. 1,408 return exactly to #112 and the other 1,559 are
byte-identical to #114. Not every absence of a warning was a supported
reading: the prior Segment NBSP case `после 2 000 next` could speak part of the
group. Across all 20 streams no previously accepted row on #114 gains a
numeric warning. In the new stream 12 warnings on triples before an IP
narrow in scope where #112 had read a standalone zero across NBSP/NNBSP.
The remaining group is still ambiguous; its warning is retained.

Comparing `4ad201e` with `bf86333` isolates R113-02. All differences
preserve non-whitespace bytes and **ordered** diagnostics. The subsequent
field-boundary simplification changes 1,014 rows across all streams,
only in Segment mode without cleanup. Each now matches #112 exactly.
A further 8,190 comparisons check that the combined result agrees with
both fields in isolation, using the same intervening whitespace and
shifting the right-hand warnings by the byte length of the inserted text.
Neither output loses the governed group on either independent
stream. There are no duplicate or overlapping numeric spans. The 174
pronunciation-only literal mismatches involving technical readings in
neighbors-extra (e.g. `после 1 RTX 4090; 4`) match #114 byte for byte.
They are separately recorded, not counted as passes or fixed by this PR.
F-03 and F-02 remain separate. This is a finite comparison, not a general
claim about grammatical correctness.

Local Windows MinGW GCC 16.1: Debug and Release each passed 120 CTests,
including the transport regression, fixtures and header self-containment.
Both installed consumers and format-check passed. Quality: 776 / 672 / 104 /
0 / 0. Archive checks: 352 / 373 / 399. Matching hashes for 87,988 mixed
component rows and 16,384 warning batches of 24 operations against #114.
In Linux x86-64 (Debian 13 guest, cross-built Clang with libstdc++ 14),
the fixed reader verified 457,968 indep rows against each original
#113 and #114 archive with all 57,246 CRLF record endings intact.

## Reproduce the new controls

From the repository root with Python 3 and a Release build in
`.build/release` (tests and benchmarks enabled):

```sh
python3 -B tools/generate_typed_ownership_probes.py .temp/fields
.build/release/tts_front_public_result_probe .temp/fields/answers.tsv .temp/fields/adjacent-fields.hex
.build/release/tts_front_numeric_suffix_benchmark calendar ru
```

The previous nine generated input streams have unchanged bytes.
`adjacent-fields.hex`: 3,552 unique inputs in eight mode/spacing combinations,
SHA-256 `04f7835642d143f4cf17e3796823af1c3c4ebf5bf8fff9264aa5ba2242478ebf`.
Result SHA-256 `29ced394f11cc554550c819b68d3585fc51604a10974e5d3684e01d786a18f44`
(#114: `0591e3379117c41b6cf7bdce89d7204cc8c52114c0f00511177bed4a62d641ff`).

All 49 prior numeric suffix and 19 Russian typed workloads passed.
Including the new calendar workload, the highest fitted doubling of the
69 was 2.232x (limit 3.25x). The calendar workload verifies both texts
and no warnings for 500 through 8,000 successive `1234,56 22.05.2024`
pairs: 0.071 / 0.144 / 0.297 / 0.620 / 1.233 seconds, 2.049x fitted.
Repeated RU dimensions fitted 2.112x, isolated replacements 2.195x.
A separate three-sample reproduction at 80,000 repetitions of `24×7.`
measured 4.187 s on #114 and 3.653 s here (medians).
These are local results, not cross-machine timing thresholds.

## Follow-up after review of da4cab0

The public result on `da4cab0` could still read only the integer part in
`Сумма 1234,56 100,10 руб.`. The word and symbol currency passes were
treating `56` as a new grouping head; the technical postfix pass did
the same for `$`. The shared scanner now distinguishes a digit run
inside a decimal or clock field from a head that can own spaced triples.
Only grouping uses that distinction. Simple nested currency candidates
are still checked, including the legacy cases from #108.

| Input (Russian, cleanup off) | Result and original byte span |
| --- | --- |
| `Сумма 1234,56 100,10 руб.` | Both fields read completely, no numeric warning |
| `Сумма 1234,56 200,50 ₽; 4` | Read the decimal and final number; preserve the right field at 19:10 |
| `Вес 1234,56 100.5 кг; 4` | Read the decimal and final number; preserve the dotted measurement at 15:10 |
| `Сумма 1234,56+2,5` / `Сумма 1234,56-2.5` | Preserve both operands at 11:11 |
| `Сумма 1234,56−12:30` | Preserve both operands at 11:15 |
| `Сумма 1234,56+12:30/4; 4` | Preserve the compound at 11:15; read the final number |

A dotted measurement has a scanner-owned boundary but no Russian reading.
The Russian preflight retains the extent for grouping and defers the refusal
until complete mixed replacements have been proposed. This preserves the
English reading of `100.5 kg` in SegmentCandidates. Comma measurements,
technical owners and dates keep their existing paths. A sign on a literal
unsupported measurement is included in its span.

An attached sign keeps the full immediately following numeric field,
including comma, dot and clock separators. A completed right-hand field
does not start a new space-grouped number. Attached suffixes and connectors
reuse typed continuation admission with a document-local cursor; a semicolon
still ends the compound. In particular `$/4` must not become readable just
because a longer preceding span is already preserved.

The independent review's 720 currency, 864 neighbor, 1,152 measurement and
432 attached-sign checks pass. The earlier independent tests and the quality
baseline remain unchanged. Two new workloads are in the same scaling gate
with the existing 3.25x limit:

```sh
.build/release/tts_front_numeric_suffix_benchmark adjacent-fields ru
.build/release/tts_front_numeric_suffix_benchmark signed-fields ru
```

The comparison against da4cab0 replays the same 2,564,832 public rows,
including all 20 previous streams. Of 18,604 changed results, 3,358
are due to currency starts, 14,212 to dotted measurements and 1,034
to attached right-hand fields. There are 7,586 text changes and 6,763
new refusals, all new refusals for unsupported Russian dotted measurements.
There are no new duplicate/overlapping spans or missing rejected
strings in these streams. The 174 inherited pronunciation observations
are unchanged. Another 33,600 boundary-neighbor calls in all four modes
account for 3,588 changes. The evidence records both output fields and
the complete ordered diagnostics for every changed row, before and after
each stage. LF and CRLF copies of the 57,246-entry independent stream
produce the same 457,968 results.

This is not a new technical-identifier policy. For example, attached
lexical prefixes such as `АБ-7,1 100,10 руб.` still produce a structural
refusal; neither output partially reads those bytes. The exact extent of
technical ownership and the inherited pronunciation observations remain
separate from these fixes.

## Follow-up after review of 9c08b7e

The scanner owns numeric endpoints; a typed language match supplies a field
boundary independently of whether it has a reading. Those boundaries and
pending Russian dotted-measurement refusals are carried in original byte
coordinates. The structural pass can include a dotted measurement in a
joined range before recording the refusal. Once a formatter has accepted
a complete mixed reading, its generated marker remains opaque. Projection
across original runs allows whitespace removed or normalized by cleanup,
but cannot cross a generated reading or a technical marker.

An adjacent fraction cannot start a second grouping when the scanner can
see a typed right-hand field and a linked lexical decimal to its left.
This also applies before technical shielding of an ASCII identifier and
during mixed-language reconciliation. It is not a new policy for known
technical identifiers. A separate grouped magnitude after a clock or a
decimal is available at its actual head, not at the last digit run of the
preceding field. When the shared continuation endpoint reaches a final
attached integer, its own grouped magnitude is resolved once per endpoint;
a terminal fractional operand does not consume an independent amount.

Key public probes, RU with cleanup off:

| Input | Decision and original byte spans |
| --- | --- |
| `Цена АБ+7,1 100.5 кг; 4` | Keep both fields at 13:4 and 18:10; read the final four |
| `Цена AB-7,1 100,10 ₽; 4` | Keep the prior currency refusal at 16:10 and a distinct lexical refusal at 11:4 |
| `Вес 1 200,50-2.5 кг; 4` | One refusal at 7:17; read the final four |
| `Вес 100.5 кг` / `Вес 100.5 кг` | Literal refusals at 7:11 and 7:12 |
| `Сумма 1234,56+2,5+2,5 100 000 руб.; 4` | Refuse the chain at 11:15; read one hundred thousand rubles |
| `Сумма 1234,56+2+100 000; 4` | The signed integer's triples belong to the same refusal at 11:17 |
| `Сумма 1234,56+2 $/4; 4` | Keep the slash tail at 11:13; read only the final four |

The differential audit checks protection in both directions: the current
warning must describe source bytes still present in both outputs, and a
reduced or removed old warning must not hide a partial rewrite. A previously
overlong span can disappear only where a complete independent field is
now read on its own. The separate technical-identifier and pronunciation
observations remain tracked as F-03/F-04; F-02 is not changed here.

New scaling loads in `tts_front_numeric_suffix_benchmark`: `clock-group`,
`chain-group`, `terminal-group`, `lexical-pair`, and `lexical-latin`.
All carry exact text and diagnostic checks and use the unchanged 3.25x
limit. The release oracle, published audit archives, and public API are
not part of this follow-up.

## Connected groups and adjacent measures (R115-08 to R115-11)

The 12cc6bb review exposed two different ownership errors. A unit matcher
could publish just the last triple, leaving the true start of its field
invisible to the preceding scan. Conversely the decimal scanner could stop
after one grouped continuation, allowing a later formatter to read the
unclaimed triples. A non-overlapping set of warnings did not detect either.

The field index now carries the grouping extent through source projection,
including previously preserved fields. This is boundary information, not
permission to format a substring. Before projection the last triple can
still identify a typed field. The technical and malformed passes share the
same projection. On a miss both forward walks reuse the complete integer
extent rather than searching again from every triple.

A structural range starts with an attached grouped operand. A wide decimal
can already own its first connected field. Both advance over complete
operands (groups, then fractional or clock fields); the decimal prepass
also checks barriers and the language classifier for the final measurement.
It memoizes suffixes by codepoint boundary, not by a fixed number of links.
A connected group is reserved before edits even if a shorter objection
already covered the first digit. Numeric infix recognition of × and ÷
does not change script detection. Separated signs and the operators `=`
and `*` introduce their own field. Postfix connectors can still bind across
a gap. Unsupported chains are not arithmetic or phone-number readings.

Decide that a separated operator starts a field before considering its
operand as a continuation. A sign on that field does not change the split.
The grouped operand and opaque numeric continuation scans both stop at
clause separators (`;`, `!`, `?`), including after a connector and digits.
Postfix validation may extend through numeric material, not across that
boundary. Parenthesized digits inside an opaque token retain their prior
grammar.

| RU input, cleanup off | Original byte ranges and independent readings |
| --- | --- |
| `Вес АБ-7,1; 1 200,50 кг; 4` | `11:4` and `17:8`; the unit stays literal and four is read |
| `Сумма 1234,56+2+100 000+100 000 руб.; 4` | `11:25` covers both groups; four is read |
| `Сумма 1234,56+2 =100 000; 4` | `11:9`; both one hundred thousand and four are read |
| `Сумма 1234,56+2 =-100 000 руб.; 4` | `11:9`; the signed sum and four are read separately |
| `Сумма 1×2.5+1 200%; 4 руб.` | `11:13`; the amount after the semicolon is read |
| `Вес 1 200,50-2 500.5 кг; 4` | `7:21` covers both amounts and the unit, not the next clause |

The signed and whitespace matrix includes both cleanup modes and all four
language paths. The stricter foreign-unit check keeps its 448 pre-existing
EN differences visible: `см` is not an English stem, so the warning owns
the complete number but not that word. This is not a new unit policy.
A terminal sentence dot and an already owned IP address are not pieces
of the numeric operand. Shorts and removals are compared against the old
source bytes as well as against the complete constructed operands.

`operand-depth` exercises one growing chain in RU, EN, Auto and Segment.
`shared-tails` interleaves wide decimals and groups. `untyped-triples`
measures repeated triples after an embedded lexical decimal with no unit.
The gates check both texts and one exact warning through 8,192 repetitions,
at the same 3.25x limit as the previous loads.
