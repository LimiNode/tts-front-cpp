# Local numeric ownership after #112

Base: `4de4e46fda5491aac02efca79582539fa96027dd`. Production changes end
at `6bd811e539d4c318125e0718b94247d81c8628af`; the characterization update
is `4101900530f3380ee7d84793afce10d5a0e16918`. This is a behavior proposal.
It doesn't change the public API, quality corpus or published archives.

## What owns the bytes?

* **R112-01** (`76bc45c`). Look up a local byte interval for an actual
  fractional field. Its immediate grouping gap is relevant, not the
  document length. A dot without an adjacent digit terminates a sentence.
  A field with a long right side also matters, e.g. `345,1234 567`.
* **R112-02** (`247361f`). Use the shared group-space predicate throughout
  a numeric continuation. One NBSP or NNBSP anywhere in a run matters,
  including after a dash. This does not change whitespace classification
  for ordinary lexical tokens.
* **R112-03** (`6bd811e`). Determine compound, governed, marked and mixed
  refusals before accepting competing proposals. Intersections have one
  owner; adjacent ranges do not merge. A sign, an attached currency prefix
  or a grouped head must not be stranded by rejection of a tail. For an
  English calendar reading retain the anchor as a constraint but render
  only the numeric fields. Keep technical and signed-colon barriers.
  An accepted mixed reading is opaque to later numeric passes but keeps
  its lexical edge. Preflight grouped candidates before removing separators,
  including English dollar amounts the formatter cannot render. Preserve
  diagnostic phase order (typed, marked, local, then formatter), not a
  global sort or an after-the-fact deletion of conflicting warnings.

Offsets below are original UTF-8 byte **offset:length**. Only numeric
warnings are shown. Global mixed-language diagnostics still come first.
Spacing cleanup defaults to true; false keeps the exact input whitespace.

| Input / mode | #112 | Proposal |
| --- | --- | --- |
| `Курс 2024. Вес 2 kg. И всё.` / Segment | `2 kg`, 22:4 | `two kilograms`, no numeric warning, also without the final sentence |
| `Цена 2 000 – 3 000 ₽; 4` / Segment, cleanup off | `две тысячи` before the dash, 20:9 | `Цена 2 000 – 3 000 ₽; четыре`, 9:20 |
| `после 2 000 руб.` / RU | `после 2000 руб.`, 11:13 | original bytes, 11:13 |
| `1234,2 000 кѓ` / RU and Auto | spoke the decimal, 7:10 | original bytes, 0:17 |
| Same / Segment | 7:10 and 0:10 | original bytes, 0:17 |
| `после 2 2 kg` / Segment | `после 2 two kilograms`, 11:6 | `после двух two kilograms`, no numeric warning |
| `Размер 3×4; 2 кг.` / RU | 13:7, swallowed the next number | `Размер 3×4; два килограмма.`, 13:4 |

In the signed-number characterization 18 of 720 readings used to remove
a group space (4) or read a rejected triple in SegmentCandidates (14).
The noun test keeps the previous observations and explicitly selects
the source for 34 readings: four grouped `#4` / `/4` cases in three modes,
and 22 signed grouped SegmentCandidates cases with terminal connectors.
No inputs, codes, offsets, lengths or approved gender changes were replaced.
For example, `OpenAI +1 002 задачи` used to say `OpenAI +1 два задачи`
despite the same 7:6 preservation warning.

## Public replay on MinGW GCC 16.1

Follow [the replay commands](numeric-boundary-admission.md#differential-replay)
using the base above. In addition to the seven sets run `numeric-paths`,
`mixed-fields` and the new `neighbors` (5,873 distinct inputs;
input SHA-256 `3deb635eaca542a6d8707721eb0871d8f5b01edfeddda4ccf91a230bde1b3f04`).
The full evidence replay includes these sets plus the field-neighbor
stream, the independent generated and language inputs. Each input runs
in four modes with both values of cleanup. Sets can share inputs.

| Public sample | Calls | Changed | Overlap calls before → after |
| --- | ---: | ---: | ---: |
| Nine previous sets including default | 368,040 | 4,074 | 28 → 0 |
| Field neighbors | 376,888 | 4,834 | 237 → 0 |
| Independent generated | 457,968 | 8,230 | 340 → 0 |
| Independent language | 127,992 | 5,169 | 99 → 0 |
| New neighbors | 46,984 | 12,204 | 358 → 0 |

Of 1,377,872 calls on 171,370 distinct inputs, 18,094 changed text.
For unchanged text the first differing property was the numeric span
sequence (15,454), order only (587), or message only (376). The evidence
file `deltas.jsonl` gives the before/after texts, ordered diagnostics,
source fragments and causal steps per changed record. Effects of the
three commits are not additive. Comparing each to its immediate parent
gives 657, 1,945 and 32,495 differences respectively.

The independent 34 checks and 125 space checks pass. On the separate
134-input reproducer, 265 of 1,072 calls had intersecting numeric warnings
before, none after. Across all 13 sets, exact UTF-8 endpoints, duplicate
keys and intersections were checked. An additional check looked for each
warned fragment, once per occurrence and in source order, in both text
fields after the requested whitespace cleanup. No violations were found
on the proposal. This check is a necessary condition, not proof of correct
pronunciation or general language coverage. The 87,988 [mixed component
comparisons](numeric-long-inputs.md#mixed-component-replay) are unchanged.

## Current coverage, not a rewrite of earlier reports

| Path | Last checked | Check | Remaining limit |
| --- | --- | --- | --- |
| [Russian typed admission](ru-typed-prepass-regex-disposition.csv) | `4101900` | Russian parity and 19 scaling families | Not general morphology |
| [Numeric suffixes](numeric-suffix-scan-robustness.md), [percent, generic, mixed, exponents](numeric-long-inputs.md) | `4101900` | 47 numeric suffix measurements, long CTests | Named F-01 inputs only |
| [Grouping and refusal ownership](typed-candidate-ownership.md) | `4101900` | Typed ownership tests, public replay | Unrelated policies such as the inherited segmented reading of `1st` are unchanged |
| Repeated RU `24×7.` | `4101900` | 800 / 1,600 / 3,200 repetitions: 640,000 / 2,560,000 / 10,240,000 predicate visits | Quadratic warning replacement; separate performance change |

Debug and Release each passed 119 CTests, including 51 fixture cases,
self-contained headers, the 776 / 672 / 104 / 0 / 0 corpus and the
352 / 373 / 399 archived cases. Both install-consumer smokes and formatting
passed. The largest fitted doubling among the 66 numeric measurements
was 2.163x (limit 3.25x). This is not integrated release qualification.
