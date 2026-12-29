# R112-04: warning replacement cost

This is a cost-only change on [local numeric ownership](local-numeric-ownership.md)
at `cc3888952ad2bb886f4b14706e0a7bb4c61a0681`. Production change:
`fb2ebe1c0aafba536951d86b4d495926af219b5b`. Gate:
`237b55af4ff22addec5f15f906d72898b024aff6`.

## Ordering invariant

The previous sink erased **every** warning matching the old key, then
appended the new one unless its key was still present. Replacing in place
would change observable ordering. The key is (code, offset, length), not
the message. Source preservation is independent of diagnostic membership.

The existing key table now stores the first live vector index. Erasing
the key retires all of its entries. A later insertion of the same key
starts at the new tail; earlier entries stay retired. Duplicates already
in the supplied vector survive unless their key is retired. During one
stable pass before exposing the vector, skip absent keys and indices
older than their first live entry. When moving the first live entry,
update the table too. No pass is needed without a successful removal.

For N original warnings and R replacements, the warning vector has at
most N + R entries (apart from other adds). Key operations are expected
constant time; the final traversal is linear in entries. This uses more
temporary vector space, up to 2N entries for the probe, instead of shifting
the remaining strings after each removal. This is not a complexity bound
for the whole frontend or a worst-case guarantee on hash operations.

## Evidence

RU defaults, `24×7.` repeated N times with a single ASCII space between
terms. The three text fields are identical to the input. All N warnings
are `UnresolvedNumber`, in order, at byte offset `7*j`, length 5, with
message `Unable to inflect a protected noun continuation`.

| N replacements | Old erase predicate calls | New compaction entries visited |
| ---: | ---: | ---: |
| 800 | 640,000 | 1,600 |
| 1,600 | 2,560,000 | 3,200 |
| 3,200 | 10,240,000 | 6,400 |

These are private instrumented builds counting *vector visits*, not hash
probes. On the same MinGW GCC 16.1 machine the independent end-to-end
probe at 80,000 repetitions took 33.756 s before and 4.169 s after
(medians of three). Its fitted doubling was 3.107x and 2.052x. Pipeline
time alone does not reliably reject the old implementation.

Run both workloads independently or run the same benchmark with no
arguments as in CI:

```sh
cmake -S . -B .build/indexed -DCMAKE_BUILD_TYPE=Release -DTTS_FRONT_BUILD_BENCHMARKS=ON
cmake --build .build/indexed --parallel
ctest --test-dir .build/indexed --output-on-failure
.build/indexed/tts_front_numeric_suffix_benchmark replacement ru
.build/indexed/tts_front_numeric_suffix_benchmark replacement sink
```

The public gate fitted 2.100x (5,000–80,000); the isolated sink fitted
2.194x (800–12,800). The latter rejects the base at 3.891x, compiled
without the new compaction call. The original 66 numeric workloads and
both additions passed at 3.25x. No stack or threshold changes.

All 1,377,872 public records from the behavior replay and 87,988 mixed
component records match the immediate base byte for byte. An additional
seeded sink replay compared ordered warnings and preserved intervals after
16,384 batches of 24 operations each, including seeded duplicate keys
and reuse after compaction. No differences. Debug and Release CTest
passed 119/119 each, including the unchanged corpus and archive audits.
