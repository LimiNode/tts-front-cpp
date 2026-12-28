# Numeric boundary admission: equivalence record

The behavior baseline is `441aab82e0825b78a6db5acdd147b4b0b038619e`.
The PR stacks on `d17a8a0`, its formatting-only CI follow-up. No output,
diagnostic, public-header or quality-contract change is intended.

## Ownership

* Before protection a typed core supplies its source span. The scanner
  resolves the prefix and any attached, spaced or punctuated continuation.
  A partial prefixed currency match (e.g. `$1` in `$1,234`) is a fragment,
  not a new rejected amount. A connected mixed core owns its leading
  operator and must not be handed to the formatter.
  When a typed matcher has already established its start, the continuation
  overload accepts the first codepoint after that core. In particular a
  governed year need not pass the standalone mixed left-delimiter test.
* After protection, generic and grouped matches consume the **same**
  admission result. Only the exposed edges matter here: a digit between
  fields is not a standalone match (`1.2` vs `1. 2`); a matched suffix
  terminates the digit run. Re-admitting the whole unshielded tail against
  marker bytes would give a different answer. The scanner owns both phases;
  no language wrapper rechecks the match edges.
* The neutral structural pass lives in `core/numeric_scanner_structure.cpp`.
  It asks for two decisions: is the dotted percentage rejected, and is
  the lexical suffix known and valid? Normalization gets those answers from
  language classifiers, applies the preservation policy, emits diagnostics
  and coordinates source edits. It no longer expands malformed extents.
* Horizontal spacing, grouping (including U+00A0/U+202F), and word-context
  spacing are intentionally not interchangeable. The shared UTF-8 predecessor
  reads at most one codepoint. Cleanup still controls whether the group is
  rewritten; warnings continue to use original byte offsets.

The structural move does not resolve F-01 (stack depth or repeated traversal
on long numeric, mixed and exponent inputs). It does not broaden the accepted
grammars, change the working oracle or regenerate any release archives.

## Differential replay

Use this branch's probe source on both sides. The baseline binary predates
the optional hex replay. The built-in stream uses a dictionary and expands
initialisms. The other streams run without that dictionary. All streams
enable diagnostics and cover RU, EN, Auto and Auto/SegmentCandidates, with
cleanup off and on. They serialize original, normalized and pronunciation
bytes, uncertainty, ordered warning codes, byte spans and messages, words,
dictionary replacements, automatic rewrites and stress decisions.

One reproducible sequence from the PR root (GCC, static library, no ORT):

```sh
git worktree add --detach .temp/ref-441 441aab82e0825b78a6db5acdd147b4b0b038619e
cmake -S .temp/ref-441 -B .build/ref-441 -DCMAKE_BUILD_TYPE=Release
cmake --build .build/ref-441 --target tts_front
cmake -S . -B .build/boundary -DCMAKE_BUILD_TYPE=Release
cmake --build .build/boundary --target tts_front_public_result_probe
c++ -std=c++17 -O2 -I.temp/ref-441/src tests/public_result_probe.cpp .build/ref-441/libtts_front.a -o .build/ref-441/replay
python3 tools/generate_typed_ownership_probes.py .temp/boundary
set -e
for set in default extra owners-2352 stress boundaries structure calendar-fields
do
    set --
    if [ "$set" != default ]; then
        set -- ".temp/boundary/$set.hex"
    fi
    .build/ref-441/replay ".temp/boundary/$set.old" "$@"
    .build/boundary/tts_front_public_result_probe ".temp/boundary/$set.new" "$@"
    cmp ".temp/boundary/$set.old" ".temp/boundary/$set.new"
    sha256sum ".temp/boundary/$set.new"
done
```

All **296,712** records matched, with no exceptions or leaked internal
markers. No distinct unresolved-number ranges overlapped and no duplicate
numeric diagnostics were observed. Output SHA-256 (both sides, binary LF):

| Replay | Calls | SHA-256 |
| --- | ---: | --- |
| default | 39,560 | `8c49e65c98ffdf45a2eaefeecddaf689e1438e7283f4929c93a1514130eb93ed` |
| extra | 10,880 | `2393489d773e2cda2e89d96b6c9de2f4e734a09422af864b37501e47f10c3391` |
| owners-2352 | 18,816 | `19c2ac62477a8f9ce5d239567df3949a63752f7b75f96e0399ac276627b2d876` |
| stress | 86,144 | `ae4a9d156f35def3bc9fd4669e8f097bd77621f562210a6d8073badc9db4159d` |
| boundaries | 92,160 | `0f9a9f693089441a009d917491d46f8cc0abc8413f28555429e6a5339d2c7743` |
| structure | 24,576 | `d32863de73606d63b231af2f25705e0df2d5f12e52758f065d3cd219948aedcb` |
| calendar-fields | 24,576 | `c2788a20676cbb6172b1293406ff748d828de446f4cd5b9513b3364449fddd0c` |

The added calendar stream caught 84 differences at `1dcc370` with cleanup
disabled. In `В\v\f2024\v\fгоду` the Russian governor already consumed the
whitespace. Rechecking the year as a standalone mixed core had rejected it.
The fixed pass preserves both whitespace runs, reads the year in the
locative and emits no warning, matching the baseline. Adding `/4` still
rejects the whole numeric continuation (4:16). In contrast,
`Тест English\v\f5kg` in SegmentCandidates must retain its independent
mixed boundary warning (18:3), in addition to the global mixed warning.

The boundary stream crosses signs, ASCII space / NBSP / NNBSP, groups,
decimals, currencies, known suffixes, combining marks, ASCII and Cyrillic
continuations, punctuation and independent tokens. The structure stream adds
phones, dollar prefixes, dates, clocks, percents, exponents, URLs, email and
identifiers. The direct ownership test pins both text fields and ordered
diagnostics separately from this replay. For example, with cleanup off
`до 2\u00a0000 руб.` stays literal with one numeric warning at byte 5:
length 6 in RU/Auto, 13 in EN and 14 in SegmentCandidates. U+202F adds
one byte to each length. With cleanup enabled RU/Auto/SegmentCandidates
produce `до две тысячи рублей.` without warnings; EN keeps the normalized
space and the original source span. These are compatibility observations,
not additional pronunciation rules or a replacement for the quality corpus.
