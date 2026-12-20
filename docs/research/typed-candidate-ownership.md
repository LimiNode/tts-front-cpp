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

## Evidence and reproduction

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

The committed `tts_front_typed_candidate_ownership_tests` runs 2,322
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
