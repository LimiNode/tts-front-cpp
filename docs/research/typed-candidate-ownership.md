# Typed candidate ownership: proposed behavior after #109

Base: `a011be574b12450e563b933bc13dcc6aa823aed6`. This is a separate
behavior proposal. The performance work in #108/#109 intentionally retained
the old public results, including the errors below.

## Ownership rule

The old admission loop processed units, currencies and years in different
passes. A later source position could already be in the edit list when a
different family proposed an earlier candidate. The last-edit check then
discarded that earlier candidate. Separately, a mixed formatter could speak
a suffix before the main language had rejected the full surface.

* Signed-colon admission keeps first ownership. The dominant and mixed
  scanners then propose intervals on one unchanged UTF-8 document, using
  the technical ranges for that same input. No local replacement is applied
  while candidates are being collected.
* An overlapping rejection owns the entire compound, including the sign,
  horizontal spaces and complete three-digit groups. This is a boundary
  decision, not a new spelling or parsing rule. A foreign formatter must
  consume the whole grouped core. A native formatter can still accept
  `2 001 руб.` as `две тысячи один рубль.`.
* A technical-only anchor cannot trigger a mixed warning by itself.
  Calendar admission keeps a recognized English year from being reinterpreted
  as a unit prefix. Rejected date tails can intersect another rejected surface.
* Merge intersections, **not** touching half-open spans. Publish the disjoint
  typed candidates in source order. Mixed messages describe the surviving
  anchor; a boundary error in a nested fragment is not a boundary error at
  the newly recovered left edge. Only independent proposed edits survive.
* Later technical and grouping passes respect prior owners. This is not a
  global sort, suppression or post-hoc merge of diagnostics. Signed-colon,
  generic admission and `replace_warning()` keep their pipeline order.

## Examples against the base

`offset:length` is measured in original UTF-8 bytes. The table shows
`UnresolvedNumber` only. Unchanged global ambiguity warnings precede
these. “Preserved” means both normalized and pronunciation text equal the
input for the examples shown.

| Input / mode | Base | Proposal |
| --- | --- | --- |
| `+2,50 руб./2 и 2 ГБ/день`, RU/Auto | `+2,50 руб./два и 2 ГБ/день`, 19:15, 0:12 | Preserved, 0:15, 19:15 |
| `2 ГБ/день и +2,50 руб./2`, RU/Auto | Preserved, 0:15, 19:15 | Unchanged |
| `1 250,50 руб. и 2 ГБ/день`, RU/Auto | Preserved, 20:15, 0:8 | Preserved, 0:16, 20:15 |
| `В 2024году. Вес 2 кг/сутки.`, RU/Auto | Preserved, 24:17 | Preserved, 3:12, 24:17 |
| Same, SegmentCandidates | Preserved, 24:17, 3:12 | Preserved, 3:12, 24:17 |
| `Тариф 2 000 ₽.`, RU/Auto | `Тариф два 000 ₽.`, 13:7 | Preserved, 11:9 |
| Same, SegmentCandidates | Preserved, 13:7, 11:9 | Preserved, 11:9 |
| `RTX-4090 — 1 250,50 руб.`, SegmentCandidates | Preserved, 13:16, 3:18 | Preserved, 13:16 |
| `Report 2 001 руб.`, SegmentCandidates | `Report two один рубль`, none | Preserved, 7:13 |
| `Тариф 2 001 kg`, SegmentCandidates | `Тариф два one kilogram`, none | Preserved, 11:8 |
| `1$#x:-1,$—x́`, all modes | Preserved, 5:4, 0:15 | Preserved, 5:4, 0:4 |
| `January 2, 2024/2 kg/4`, EN | Preserved, 0:17, 21:1 | Preserved, 0:22 |

Explicit EN still does not select Russian currency or noun rules. For
example, `+2,50 руб./2` remains `+2,50 руб./two` with 0:12 in EN.
The tests also distinguish `Тариф 1 23 ₽` (two numbers) and
`Тариф 1. 200 ₽` (sentence boundary) from full groups. In
`Тариф\t−2  \t000 ₽; 4`, spacing cleanup changes the displayed spaces
but not the warning at 11:14. The last 4 remains independent.

### Existing observations changed intentionally

Three Russian prepass controls now preserve the entire rejected amount:
`1 001 ₽` (was `один 001 ₽`, 2:7 → 0:9), `1 001 001 ₽` (was
`одна тысяча один 001 ₽`, 6:7 → 0:13) and `1 001,1,234 руб.`
(was `одна тысяча один,1,234 руб.`, 6:13 → 0:19).

Eight SegmentCandidates observations in the signed-number characterization
now keep `OpenAI <sign>1 002 задачи/4` and the spaced `задачи /4` form
intact. Previously only the final triple and tail were protected and the
first group was spoken. The candidate starts at 7 instead of 9, 10 or 12;
lengths are 20/21 (unsigned), 21/22 (ASCII plus or minus), 23/24 (Unicode
minus), attached/spaced respectively. The other 712 rows are unchanged.
This does not change successful noun agreement or set a new policy for
ordinary grouped nouns. No quality-oracle or archive data was edited.

## Evidence for the initial review head (`59437b5`)

Build the same GCC 14.2 Release configuration for the base and proposed
head. Use the same probe source and flags as in
[numeric suffix scan robustness](numeric-suffix-scan-robustness.md),
substituting `a011be574b12450e563b933bc13dcc6aa823aed6` for the
archive revision. Compare records, not just totals: these are intended
differences from #109, not a byte-parity claim.

| Public calls, four modes × both spacing options | Calls | Changed text | Other changed records | Calls with intersecting unresolved spans, before → after |
| --- | ---: | ---: | ---: | ---: |
| Project public probe | 39,560 | 202 | 406 | 46 → 0 |
| Independent review inputs | 66,640 | 1,788 | 3,600 | 462 → 0 |
| Extra signed unit and currency neighbors | 10,880 | 1,364 | 956 | 40 → 0 |
| Growing suffixes | 384 | 0 | 0 | 0 → 0 |

Other changes include warning bounds, order, message and the derived
uncertainty flag. The independent stream is from the review evidence
(`records/inputs.hex`), not a new project dependency. Its 48 explicit
checks have 18 failures on the base, none on the proposal. A separate
10,768-input stress sample checked for warning intersections, markers
and edited warned fragments in the four modes with cleanup disabled.
No such failures were observed. These samples do not certify every
possible boundary or every inherited language policy.

On that revision, `tts_front_typed_candidate_ownership_tests` ran 2,322
checks over 301 distinct inputs. It compares all three text fields and
the exact warning sequence, including codes, messages and original byte
spans. The currency matrix crosses four signs, plain and grouped integer
and decimal forms, attached and spaced connectors, combining marks, Latin
and Cyrillic continuations, sentence punctuation, end of text and an
independent number. Linking this test to #109 instead fails on the first
amount-before-unit example.

```sh
ctest --test-dir .build/release -R 'typed_candidate|typed_prepass|signed_colon' --output-on-failure
.build/release/tts_front_quality_corpus_audit
.build/release/tts_front_quality_archive_smoke --strict v0.2.2
.build/release/tts_front_numeric_suffix_benchmark
.build/release/tts_front_benchmark --russian-typed-scaling
```

The working baseline is unchanged at 776 / 672 / 104 / 0 / 0. This
proposal is not a morphology expansion, an approval of the remaining
punctuation policies or a complete F-01 fix. In particular it does not
replace the remaining recursive regexes or resolve the many-diagnostic
`1e+2x` chain.

## Review corrective: R110-01, R110-02 and R110-03

The corrective builds the same group index for mixed replacements and
rejection expansion. It discovers raw mixed rejections before English
calendar admission, then scans the free segments between technical,
accepted calendar and signed-colon owners. The signed-colon pass records
its original byte positions in the working text, separately from
diagnostic offsets mapped back through spacing cleanup.

Start a group with one to three digits and at least one following triple.
A lexical comma or colon can introduce a signed or unsigned group without
whitespace. A separator inside a numeric compound, repeated numeric
punctuation or a currency suffix is not such an introduction. This is
ownership, not a change to the local cardinal left-boundary rule.
Within a free segment, two complete grouped operands joined by a numeric
dash can form one rejected surface. An attached minus after whitespace
can still be the sign of a separate number. The scan does not cross a
clause separator or an existing owner.

| Input / mode | `59437b5` | Corrective |
| --- | --- | --- |
| `Тариф,−2 000 ₽`, SegmentCandidates | `Тариф,−два 000 ₽`, 16:7 | Literal input, 11:12 |
| `January 2, 2024 100 km/h`, EN | `January two, 2024 100 km/h`, 11:13 | `January second, two thousand twenty four 100 km/h`, 16:8 |
| `Видеокарта RTX 4090 256 mm`, SegmentCandidates | Ends in `двести пятьдесят шесть mm` | Ends in `two hundred fifty six millimeters`, no numeric warning |
| `RTX 4090 100 000 ₽`, RU | Literal amount, warning 4:16 includes the model digits | Literal amount, warning 9:11 covers only the amount |
| `Цена 1 000–2 000 ₽; 4 000 ₽.`, SegmentCandidates | The left group collapses to `1000` | Literal input, 9:17 and 28:9 |
| `OpenAI:-1 000–2 000 kg/4`, all modes | Preserved on the reviewed head | Preservation retained with 7:10 then 18:8; grouping cannot merge the two owners |

The 64 review checks (28 failures on `59437b5`) and the preceding 48
checks all pass, including the rejected date-tail control. RU/Auto
amounts with a malformed four-digit grouping head, for example
`1234 001,5 рублей`, still keep their text; the previous genitive
diagnostic can reappear instead of a typed grouped warning. Outside this
corrective, the two nonbreaking spaces U+00A0/U+202F with cleanup disabled
can still partially read a grouped amount. Explicit EN may still read
the first operand of a ruble amount range with a spaced ASCII hyphen.
Ranges with only one grouped operand, normalization of those Unicode
spaces and the remaining F-01 cases are not changed here.

The following comparisons cover complete public records. Each pair of
counts is (changed normalized/pronunciation text, changes to other fields
only). Diagnostic differences include bounds and selection of the
language-specific or mixed reason, e.g. the Russian typed year in
`В 2024 году/2. Report: 2 ГБ/день`. The two text-fix families in the
94,952-call matrix include calendar/technical owners followed by an
independent unit, and complete groups recovered after lexical punctuation
or across numeric dashes. No comparison is substituted for the exact
expectations on the 64 review checks.

| Stream | Calls | vs #109 | vs `59437b5` |
| --- | ---: | ---: | ---: |
| Project probe | 39,560 | 202, 190 | 0, 224 |
| Previous independent inputs | 66,640 | 1,788, 3,156 | 0, 532 |
| Reviewer's added neighbors | 94,952 | 14,564, 7,451 | 4,134, 3,755 |
| Growing tails | 384 | 0, 0 | 0, 0 |
| Supplementary extra inputs | 10,880 | 1,364, 956 | 0, 0 |

These streams have no observed duplicate or intersecting numeric warnings,
invalid UTF-8 endpoints or marker leakage on the corrective. A separate
signed-colon/calendar/technical cross-check covered 2,352 inputs in four
modes and two spacing settings. The grouping scanner itself was timed on
1,000–32,000 repeats of `CUDA 12 100 000–200 000 ₽; 2 000 ₽.`, with the
model masked by a barrier. It returned exactly two groups per repeat;
the median rose from 6.70 ms at 16,000 to 13.96 ms at 32,000 on local
GCC 14.2. The existing 53 scaling checks retain their 3.25× threshold.

### Regenerate the supplementary inputs

Use the independent `evidence/public.cpp` from the review of `59437b5`,
compiled against the selected revision's installed library and public
headers. The generator is part of this branch; it needs Python 3 and
does not touch the working oracle or archived corpus. For example:

```sh
python3 -X utf8 tools/generate_typed_ownership_probes.py .temp/typed-inputs
c++ -std=c++17 -O3 -Isrc .temp/review/evidence/public.cpp .build/release/libtts_front.a -o .temp/typed-inputs/probe
.temp/typed-inputs/probe < .temp/typed-inputs/extra.hex > .temp/typed-inputs/extra.jsonl
.temp/typed-inputs/probe < .temp/typed-inputs/stress.hex > .temp/typed-inputs/stress.jsonl
```

| Hexadecimal input stream | Inputs | Calls | SHA-256 |
| --- | ---: | ---: | --- |
| extra.hex | 1,360 | 10,880 | `0da2e20b632e544eac4524b6360d7784f5db0384e8140c3b128b2121a870b1fe` |
| stress.hex | 10,768 | 86,144 | `dd8d9aefa28f21eaa2eccf9a604eef5e2a277777abad978dd1b009cd81e0615c` |

Each input yields four modes (RU, EN, Auto, Auto SegmentCandidates) times
two cleanup settings. Count calls with any intersecting pair of distinct,
nonempty `UnresolvedNumber` spans, not the number of pairs. For each
record, check UTF-8 endpoints against the original bytes and deduplicate
by (code, offset, length). Adjacent half-open spans do not intersect.
Stress fragment checks use cleanup off (43,072 calls) to avoid counting
intentional spacing edits as missing bytes.

With LF record endings the supplementary extra JSONL is identical to
`59437b5`: `07bafb8af116a94b9c069148a23602aebed222fb81f2de6b6873a568dc9224fa`.
The stress JSONL changes from
`edcc2af17b2e3c67669d8936bc713563bf55cbe7e64ee17abf7d3a6732eb7533`
to `045df7d93562dfa9e20332e46f52f71d110eb0ba1c736f3a6c8c66118bfbce1e`.

## Review corrective: R110-01b, R110-04 and R110-05

The grouping scan records both valid groups and malformed extents. A
head wider than three digits followed by a triple is part of the extent,
but is not a valid group for formatting. A typed unit or currency core
within that extent can cause the whole group to be preserved. Calendar
and technical boundaries still split the scan; recognizing an English
calendar boundary in RU does not select English as the reading language.

A sign after a comma or colon can start a new grouped extent after a
label number or currency suffix. A field in an existing decimal or clock
compound is not a label. If an earlier signed-colon owner stops at the
head of a group, the scanner recovers the remaining triples and suffix
without moving the earlier warning. A signed group after that suffix and
a list separator remains independent, as does a number after `;`.
Combining marks inside the right operand do not truncate its malformed
decimal extent. The dot in `руб. /4` belongs to the rejected suffix
because a connector follows; in `руб. далее 4`, the next phrase is
independent. The same typed scanner decides both boundaries.

| Input (SegmentCandidates) | `49c0c58`: normalized/pronunciation | Corrective: normalized/pronunciation; ordered numeric byte spans |
| --- | --- | --- |
| `Тариф №2,−2 000 ₽` | `Тариф №два,−два 000 ₽` | `Тариф №два,−2 000 ₽`; `16:12` |
| `Цена 1234 567 ₽` | `Цена одна тысяча двести тридцать четыре 567 ₽` | Original bytes; `9:12` |
| `Вес +1234 567 kg` | `Вес +1234 five hundred sixty seven kilograms` | Original bytes; `7:12` |
| `Price:-1 000 — 1 250 руб.` | `Price:-1 000 — 1 двести пятьдесят рублей` | Original bytes; `6:12`, `19:10` |
| `Price:-1 000 — 1 250 руб.,−3 000 ₽; 4` | Partial reading of the right-hand amounts | `Price:-1 000 — 1 250 руб.,−3 000 ₽; four`; `6:12`, `19:11`, `31:12` |
| `Price:-1 000 — 1 250́,50 руб. /4` | Original bytes | Original bytes; `6:12`, `19:19` |

The review's public C++ reproducer passes 18/18 (6/18 on `49c0c58`).
The 108/108 checks are a reconstruction from the published report and
reproducer; the review's data archive was not available locally. The
previous 64 and 48 checks, 22 calls at the published stress indices and
432 additional checks of right-hand grouped operands also pass.
The dotted-suffix follow-up checks all four modes and both spacing
settings: 9,360/9,360 against 2,016/9,360 before that follow-up (`0d41935`).
It covers attached and spaced connectors, marks before and after the
fraction, and ordinary words or punctuation followed by an independent
integer. The C++ test asserts exact warnings and byte spans for the
spaced slash, attached slash and spaced hash plus the next-phrase control.

| Public replay vs `49c0c58` | Calls | Changed text | Other fields only |
| --- | ---: | ---: | ---: |
| Independent inputs | 66,640 | 396 | 488 |
| Review neighbors | 94,952 | 8 | 2 |
| Supplementary extra inputs | 10,880 | 0 | 0 |
| Stress | 86,144 | 234 | 58 |
| Growing tails | 384 | 0 | 0 |
| Signed-colon, calendar and technical neighbors | 18,816 | 174 | 290 |
| Reconstructed cases and identified stress inputs, all modes and spacing settings | 520 | 172 | 70 |

No replay call gained overlapping or duplicate numeric warnings, invalid
UTF-8 spans, leaked markers, or a missing warned fragment. The fragment
check still reports 82 inherited cases. It found 748 calls that now
preserve the complete input and none that lost complete preservation.
The separate 39,560-call project stream with dictionary settings is
identical to `59437b5`; against `49c0c58` it has 224 differences, all in
fields other than normalized or pronunciation text.

The same generator above now emits `owners-2352.hex` with the exact
2,352 inputs used in the earlier signed-colon/calendar/technical check
(18,816 calls, SHA-256
`57e7a66859303add47fc6922f96471b83476dcca85337cb0179e029067c4eeb7`).
Replay it with the same public probe as `stress.hex`; the existing two
input streams are unchanged.

## Corrective: R110-06 and R110-07

The shared scanner now keeps a malformed decimal owner and its grouped
continuation atomic. `collapse_grouped_numbers()` uses the same boundary
classifier as admission, while the Russian decimal formatter reports the
original malformed core (`11:11`, `11:10`, and `3:11` in the three review
examples) and preserves any attached continuation without rewriting it.
Mixed-language candidates whose start is owned by that malformed decimal
are rejected before a foreign formatter can rewrite their tail.

An attached signed grouped operand after `/` is admitted as one grouped
extent. This makes `January 2, 2024,2 000/−4 001 руб.` preserve the tail
`22:16`; the preceding candidate remains `0:21`, and the ordered warnings
remain disjoint. The mixed rejection path uses the shared source-range
index so a rejected range blocks later replacement proposals without adding
a second diagnostic.

Direct regressions cover RU and Auto SegmentCandidates with cleanup both
off and on. They assert original, normalized and pronunciation text,
warning code/message/order, and UTF-8 byte spans for the three malformed
decimal families and the signed-slash family. The existing reproducer and
the previous 64/64 and 48/48 matrices remain unchanged.
