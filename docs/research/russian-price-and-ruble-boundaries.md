# Russian price agreement and ruble boundaries (TF-R1-01/02)

Branch base: `3253eadf701d2400c9a0a267ff417c6937152f33` (Draft #115).
The two workstreams are separate. This patch does not change the public
API, published archives, quality oracle, TTS runtime, voices, or Qwen pin.

An accepted integer or decimal price uses the same ruble/kopeck formatter
in the Russian and mixed paths. It preserves the major-unit rules and
chooses the feminine form of kopecks, including the teens and zero
omission. A standalone preceding `за`, matched case-insensitively and
ignoring the written acute, selects the accusative forms at the thousands
scale and in the minor units. An attached prefix such as `из-за` neither
selects this case nor introduces a general inflection policy.

The suffix scanner distinguishes an accepted core, an edit endpoint, and
a malformed extent. The numeric scanner still owns continuation and
left-boundary admission. A terminating quote or parenthesis is outside the
amount; a lexical or combining continuation is not evidence that the shorter
unit can be read. Known malformed full-unit tails are preserved with an
original-byte warning. Short `руб` inside a Cyrillic word such as `рубежей`
is not a currency suffix. Supported signs and precision do not expand:
e.g. `+2,50 руб.`, `−2,50 руб.`, `1 250,50 руб.`, and `2,500 руб.`
keep their existing refusals.

The numeric owner of a malformed ruble tail includes preceding digit fields
and complete grouping parts, even if a lexical match arrived at the last
triple. It never uses the fractional tail of a preceding clock or decimal
as a grouping head. The mantissa/exponent core and its speculative lookahead
are distinct: a lookahead cannot mask the next rejected amount, and an
attached dotted numeric tail cannot authorize edits within an exponent-led
currency candidate. Once a complete currency refusal is known, the mixed
path makes its span opaque to later candidate discovery, as the RU path
already does. This leaves an adjacent malformed percentage visible in its
own right instead of treating it as part of an overlapping proposal.
Legacy sign/precision/₽ refusal anchors are not this signal: their ranges
can identify only an interior run, so existing ownership is retained.
Optional left expansion over a currency prefix respects the existing
technical and signed-colon owners. A symbol already ending a left proposal
must not drag the independently rejected right field into that earlier
owner. For example, `1e+2 ₽ 2рубx; 3` diagnoses `2рубx` at `11:8`;
an ordinary `1 ₽ 2рубx; 3` can still be rejected as one compound.
If the right refusal starts immediately after a legacy anchor owned
on the left, its boundary wins over that anchor's speculative extension.
An attached `×` or `÷` takes the entire following numeric operand
without extending over an independent clause. Operator signs in unrelated
arithmetic do not change under this currency policy.

## Extent before formatting (R117-01/04)

The structural and refusal paths enter the same iterative operand walk.
Only a structural entry must establish grouping on the first operand.
After a rejection, each operand contributes its sign, triples and
fraction, whether or not a formatter could read that number. The same
endpoint applies after the optional abbreviation dot. For example:

| Input | Rejected bytes (offset:length); following field |
| --- | --- |
| `Тариф 2 руб.×1 250+2 500 рублей за месяц.` | `11:22`; no edit inside either amount |
| `Цена 2 руб×2+3+100 000; 4` | `9:21`; four is read |
| `Цена 2 руб1,2-2 500,50 кг; 4` | `9:20`; the external unit is not a second amount |
| `1e+2рубx; 3 руб.` | `0:11`; the last amount is read in Russian |

When the indexed numeric core includes an exponent, a malformed suffix
belongs to the mantissa as well. The longer technical lookahead is not a
license to extend a refusal beyond a clause separator. The currency-depth
benchmark checks both texts and one exact interval, through 8,192 operands
in RU and SegmentCandidates, with the existing 3.25x limit.

## Ownership of adjacent fields (R117-02/03/05)

A technical identifier is a single field, including during pronunciation.
The former tests for `v1.2 ₽2руб.́` and `192.168.1.1 ₽2руб.7кг` expected
additional warnings on `2 ₽`, `1` or `1.1 ₽`. These spans split a known
identifier and contradict its isolated reading. The rejected right amount
alone is numeric here, as it is after `HTTP/2` and `RTX 4090`. The latter
two keep their normal whole-token pronunciation in the selected language.
An exponent such as `1e+2` is different: its own unsupported-number
diagnostic remains valid. The former `1e+2 ₽ 2рубx` test suppressed it
when a space followed the symbol. A change of spacing between fields
cannot turn the exponent into a technical token. Report the typed right
refusal first and the same `0:4` exponent refusal as in isolation.

In `v1.2 ₽2 500,45руб.7кг` the legacy ruble symbol ends the left proposal;
the rejected amount starts at the first digit (`8:20`). In `v1.2$2руб.7кг`
the dollar is a prefix of the adjacent amount (`4:14`), not part of the
version. Likewise `Итого:−2 $2 500 руб.7кг` has two independent refusals
(`11:4`, `16:19`), not a colon refusal ending within the second amount.
An attached `−2$2 500 руб.7кг` remains one rejection. In `1e+ $2руб.7кг`
the plus still belongs to the exponent (`0:3`); in `1e + $2руб.7кг` the
separate unary sign belongs to the amount. An identifier ending partway
through a prefixed amount is not proof of ownership of the entire sum.

The suffix scanner reports raw anchors separately from confirmed refusals.
The same currency owner check is used in RU and mixed admission. A technical
anchor can shield a token without issuing another numeric warning. A
confirmed refusal survives removal of speculative overlaps with signed
colon fields. Intersecting connected fields are reconciled before edits;
touching spans keep their separate owners. Mixed formatters cannot accept
the first or last group alone. Grouping returns the admitted start, including
a connecting prefix when it established the boundary; it never consults a
second prefix policy to reclaim a postfix belonging to the previous field.

These are source-extent rules, not a new spelling or reading policy for
arbitrary technical identifiers, mixed currencies or English units.
In particular, the English formatter can leave a Russian abbreviation
dot or percent outside its warning, just as on the isolated field.

## Punctuation and supported readings

A single abbreviation dot before ordinary following text keeps the old
reading (`1 руб. сегодня` → `один рубль сегодня`). A dot after a full
currency word belongs to the sentence, and an ellipsis is not an
abbreviation dot. The ambiguous `руб. Потом` case keeps the preexisting
policy. The currency matcher does not change RU measurement or genitive
pronunciation policy. A malformed projected abbreviation is rejected as a
surface, not promoted to an accepted genitive amount.

| Input | Result or required original byte span |
| --- | --- |
| `За 1250 рублей; цена 1250 рублей.` | `За одну тысячу двести пятьдесят рублей; цена одна тысяча двести пятьдесят рублей.` |
| `За 1,21 руб.` | `За один рубль двадцать одну копейку.` |
| `5,50 рублей. Спасибо!` | `пять рублей пятьдесят копеек. Спасибо!` |
| `«5 руб...»` | `«пять рублей...»` |
| `За 1250 рублейка; 3` | Keep `1250 рублейка` (`5:21`); read only the final three |
| `За 5 рубежей; 3` | `За пять рубежей; три`, with no currency warning |

The historical component parity test retains the pinned regex expectations
for unchanged shapes. Its intentional currency deltas now check exact
Unicode spans, with no exception based on a scanner's actual output. The
public tests independently check both texts and the diagnostics in RU, Auto,
and SegmentCandidates, with both cleanup settings.
