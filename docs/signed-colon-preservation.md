# Atomic signed-colon preservation (#95)

## Proposed corrective contract

This Draft implements the separately authorized general preservation option,
not a new pronunciation for Unicode minus. On base `d565769` the mixed local
collector rejected a sign following `:` before advancing its numeric cursor;
the unsigned interior could then be rewritten. Rejecting digit restarts alone
also exposed an ASCII-minus fallback and was rejected as unsafe.

Before any language or mixed-candidate rewrite, preserve an attached signed
numeric/currency candidate after a nonnumeric colon. ASCII plus, ASCII minus
and U+2212 use one path. Both currency/sign orders, grouped cores, scientific
cores, combining marks, and attached/spaced numeric continuations are admitted
as one source span. Emit exactly one `UnresolvedNumber` for that span, after
any existing global ambiguity diagnostic. The sign/currency prefix belongs
inside the span; the colon does not.

An independent following number and a phrase after `;` remain independent.
Terminal `.`, `,` and ordinary spaced em/en dash before a phrase are punctuation.
An incomplete terminal numeric connector (`%`, `-`, `#` and their supported
spaced forms) belongs to this preserved candidate. The explicit internal
`SignedColon` admission kind supplies that endpoint; existing `Contextual`
admission and its legacy noun controls are unchanged.

The first lexical run following the numeric core belongs to the candidate.
A separate ordinary lexical word after that run is not silently pulled into
its diagnostic merely because the first run has a combining accent.

Terminal-connector inclusion above is limited to end-of-string. For example,
`OpenAI:-2 задачи%; 4` keeps the signed candidate's source bytes, but its
`UnresolvedNumber@7:15` does not include `%` before the semicolon. This Draft
does not widen the existing interior punctuation endpoint policy.

`original_text` remains byte exact. Both output fields preserve the candidate;
the existing independent spacing cleanup, technical pronunciation and explicit
dictionary overrides still operate under their existing contracts. No public
API, oracle, snapshot, archive, version, or morphology policy is changed.

## Exact before/after observations

Text below applies to both output fields unless noted. `A` abbreviates
`AmbiguousNormalization`; `U` abbreviates `UnresolvedNumber`. All spans are
UTF-8 source bytes, not codepoint positions.

| Mode and input | Base `d565769` | Draft result | Ordered Draft diagnostics |
| --- | --- | --- | --- |
| Segment `OpenAI:−2 задачи` | `OpenAI:−два задачи`, only `A@0:24` | source preserved | `A@0:24;U@7:17` |
| Segment `OpenAI:+2 задачи` | `OpenAI:+два задачи`, only `A@0:22` | source preserved | `A@0:22;U@7:15` |
| RU `OpenAI:-2 задачи` | `OpenAI:-два задачи`, no warning | source preserved | `U@7:15` |
| EN `OpenAI:-2 задачи` | `OpenAI:-two задачи`, no warning | source preserved | `U@7:15` |
| Auto `OpenAI:-2 задачи` | `OpenAI:-два задачи`, only `A@0:22` | source preserved | `A@0:22;U@7:15` |
| Segment `OpenAI:-2 задачи /4` | source preserved, `A@0:25;U@8:17` | source preserved | `A@0:25;U@7:18` |
| RU `OpenAI:-2 задачи /4` | `OpenAI:-два задачи /четыре`, no warning | source preserved | `U@7:18` |
| Segment `OpenAI:-$2 задачи /4` | `OpenAI:-$2 задачи /четыре`, `A@0:26;U@7:3` | source preserved | `A@0:26;U@7:19` |
| Segment `OpenAI:-2 задачи%` | `OpenAI:-два задачи%`, only global ambiguity | source preserved | `A@0:23;U@7:16` |
| Segment `OpenAI:-2 задачи; 1 книга` | `OpenAI:-два задачи; одна книга` | `OpenAI:-2 задачи; одна книга` | `A@0:36;U@7:15` |

The initial Draft's base/current boundary probe records `original_text`, both output fields
and ordered codes/spans for 2,688 rows: four prefixes (`OpenAI:`, `OpenAI `,
`текст:`, `id:`), four signs including unsigned, three plain/grouped/currency
cores, fourteen tails, and EN/RU/Auto/SegmentCandidates. Exactly 1,182 rows
change intentionally inside the attached signed-colon slice. All 1,506 other
rows are byte-identical, including every unsigned and space-prefix neighbor.
No original-text changes, duplicate diagnostics or overlapping distinct
`UnresolvedNumber` spans were found. Additional exact probes cover numeric-left,
both currency/sign orders, scientific/hash overlap and protected neighbors.

The committed [direct tests](../tests/signed_colon_tests.cpp) independently
specify the preserved bytes, source spans, ordered warnings and independent
next-token output; their gold strings are not read from the production catalog.
The existing 720 signed-number observations remain unchanged.

## Audit corrective: typed sentence boundaries

The exact pre-corrective comparison base is rebased `fdef475` (the same
behavior as reviewed `a8b8735`). Signed-colon admission now consumes the typed
surface before broad malformed structural analysis. The typed kind propagates
through scientific/connector tail scans, rather than trying to shorten an
already overlong structural result. One shared dash classification is used by
attached, spaced, and combining-mark continuation entry points. Em/en dashes
before prose stop the candidate; attached ASCII hyphen words retain their
previous continuation contract.

The following spans apply to RU, EN, Auto and SegmentCandidates unless qualified.
`U` is the candidate warning; mixed Auto/Segment inputs still have their
existing leading `A@0:<input byte length>`. Original text remains byte-exact.
Both output fields match each other in these probes.

| Input | Base U span | Corrected U span | Output observation |
| --- | --- | --- | --- |
| `OpenAI:-2; 3` | `7:3` | `7:2` | unchanged: RU reads `три`; EN/Auto/Segment read `three` |
| `OpenAI:-2! 3` | `7:3` | `7:2` | same independent-number readings |
| `OpenAI:-2) 3` | `7:3` | `7:2` | same independent-number readings |
| `OpenAI:-2 — текст` | `7:17` | `7:2` | source preserved in both fields |
| `Итого:-2; далее 3 задачи.` | `11:14` | `11:2` | unchanged: RU/Auto/Segment read `три`; EN reads `three` |
| `OpenAI:-2e+; 3` | `7:7` | `7:4` | base preserves `3`; corrected RU reads `три`, EN/Auto/Segment `three` |
| `OpenAI:-2—текст 3 задачи.` | `7:15` | `7:2` | independent `3` keeps its existing mode-owned reading |
| `OpenAI:-2 задачи—текст 3 задачи.` | `7:28` | `7:15` | only the immediate noun belongs to the warning |
| `OpenAI:-2 002 003 задачи; 4` | `7:23` | `7:23` | grouped core preserved; independent `4` is still read |
| `OpenAI:$+2 002 003 задачи; 4` | RU/EN/Auto `7:11`; Segment `7:7` | `7:24` | Segment previously rewrote `003` to `три`; typed admission now preserves the whole signed core and still reads independent `4` |
| `OpenAI:-2 задачи%; 4` | `7:15` | `7:15` | `%` before `;` is outside the warning, unchanged |
| `OpenAI:-2 задачи%` | `7:16` | `7:16` | EOS `%` is included, unchanged |

The direct matrix also varies all three signs, currency/sign orders, one and
multiple digit groups, combining-mark/ordinary-word neighbors, Latin/Cyrillic
attached continuations, EOS and independent phrases. Gold expectations are
constructed from source literals and language-mode expectations, not from
production scanner results. The final corrective adds malformed-exponent,
attached-dash and marked-number dash controls. A previous green CI on
`170beea` did not cover those neighbors and is not evidence for this final head.
An unsigned neighbor remains an observation, not a new policy: `OpenAI:2; 3`
has no diagnostic and keeps `2` unchanged, reading `3` as `три` in RU and
`three` in EN/Auto/SegmentCandidates, exactly as the comparison base.

The initial comparison with `fdef475` did not establish provenance against
main: that commit already contained seven commits of this PR. Independent
qualification against actual `main@8950219` confirmed the original partial
rewrite was inherited, but also found a worsened first-group-mark neighbor in
EN. The grouped admission corrective therefore keeps collecting digit groups
across bare combining marks, stopping at a lexical suffix instead. The example
`OpenAI:-2 002́ 003 задачи; 4` now preserves the entire grouped candidate with
`U@7:25` and independently reads `4`. Exact three-revision observations and the
corrective are recorded in [the qualification report](signed-colon-grouped-mark-qualification.md).

## Ownership and excluded legacy cases

Core scanner prefix admission distinguishes a numeric-led left surface from
a lexical owner ending in digits (`id2`, `OpenAI2`, `строка2`). A clock/ratio or
malformed numeric-led surface does not gain a new independent sign after its
colon. In particular, `1.2:-2` retains full preservation with `U@0:6` in all
four modes. The inherited partial readings of `12:-2`, `1:+2`, `1:−2 задачи`
and `1.2a:-2 задачи` are explicitly outside this bounded corrective; this PR
does not claim to solve all colon syntax.

Common admission reuses the shared typed numeric/continuation scanner before
broader malformed structural analysis. Technical ownership is established first: one catalog
scan builds both the unchanged ordinary technical ranges and admission
barriers. Numeric-owned generic scientific/hash tails are not opaque barriers;
actual URL/email/protocol/identifier ranges are. Barriers mask classification
points only, leaving original bytes and offsets unchanged. A technical neighbor
therefore cannot be absorbed into a numeric warning, and the next number after
`HTTP/2` remains independent.

The scientific-index fast prefilter is a separate performance-only commit.
Its committed differential test compares exact ranges with the previous
implementation on 1,152 deterministic signed/grouped/scientific/continuation
inputs. It avoids walking an ordinary connector chain's entire remaining tail
for every non-scientific start.

## Stacked dependencies and performance gate

This Draft is rebased onto `main@8950219`, after the #97 (`1ce7257`) and
#99 (`8950219`) merges and green post-merge CI. Those email correctives preserve their
previous exact ranges. Technical range collection must keep using
`scan_pattern_ranges()` after the rebase, not reintroduce recursive email
matching through a direct regex iterator.

`--signed-colon-scaling` times technical-index construction plus early common
admission for whitespace, a digit run, an unsigned connector chain, signed
semicolon-separated candidates, signed slash-separated candidates, an excluded
numeric-colon chain, a long numeric owner followed by that chain, and distinct
malformed-exponent owners (`1e:-2!` repetitions). Each load uses
1,000/2,000/4,000/8,000 units, checks original text and mapping,
warning count and exact source spans, and rejects a fitted doubling slope of
3.25 or greater. It runs separately from the ASCII email matcher gate.

An additional dependency review found a repeated backward owner walk on the
excluded `1:-2:-2:...` shape: 800/1,600/3,200/6,400 components took roughly
3.8/15/59/229 ms in early admission alone. Skipping those candidates or changing
their preservation policy would hide rather than fix that cost. The shared
scanner instead carries a per-document forward owner cursor and classifies
each owner once, including long initial numeric cores. No language-wrapper
guard or candidate endpoint changes are involved.

A separate performance-only corrective compares cached prefix results with
the exact previous backward algorithm on 1,540 deterministic source strings,
querying all codepoints both forwards and backwards. The existing 164-row
independent frontend probe remains byte-identical.

Independent review then found that sign/validity queries still invoked the
full numeric-surface parser, whose invalid-exponent tail can cross multiple
distinct owners. Repeated `1e:-2!` took 3.3/12/46/190/793 ms at
400/800/1,600/3,200/6,400 components. The existing sign/digit prefix scan is
now one private helper reused by both the unchanged full parser and these
prefix-only queries. All seven full `NumericSurface` fields match the exact
previous function in 7,318 independent comparisons, including out-of-range
starts and malformed suffixes. The same early-admission probe now takes
0.23/0.44/0.83/1.77/2.97 ms with identical text and zero warnings.

The final eight-load gate fits 1.96x--2.06x locally, including the new
malformed-exponent-owner load at 2.00x.

The grouped-mark corrective adds a ninth load with repeated
`OpenAI:−2 002́ 003 задачи` candidates, validating complete source spans as
well as timing. The corrected nine-load gate fits 1.97x--2.05x locally; the
marked-group load fits 2.04x. The ASCII-email gate also remains below its limit.
