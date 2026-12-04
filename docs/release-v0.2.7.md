# v0.2.7 release qualification

## Scope and status

This release PR changes version/package metadata and documentation only. It
does not change production code, public declarations, dependencies, tests,
working oracle data or published quality archives. CMake `PROJECT_VERSION`
is the version source for the installed package; the public include remains
`<tts_front.hpp>` and the exported target remains `TtsFront::tts_front`.

The integrated implementation was qualified on actual merged main
`fc08a9664c88d4b024e0d46b43cc2978f7562ec1`, tree
`87ef567a2417cdee2da820887de583a0e468a47f`. That tree equals approved #100
HEAD `5710be5ff8556b3884d34911e7a0e4e9025ad84d` and includes #97–#100.
[Post-merge CI](https://github.com/LimiNode/tts-front-cpp/actions/runs/47275632482)
passed all 14 jobs. These are merged-main results, not a claim about a future
release merge or tag.

## Integrated qualification (2026-12-04)

| Check on merged main | Result |
| --- | --- |
| Fresh local Debug / Release CTest | 14/14 in each configuration |
| Fresh local ONNX Release CTest with real Silero bundle | 14/14 |
| Ordinary / ONNX installed-package consumer | Both build and run |
| Format check / `git diff --check` | Pass |
| Quality generator, audit, immutable archive integrity and smoke | Pass |
| Working baseline | 776 / 672 / 104 / 0 / 0 |
| ASCII-email fitted doubling slopes (three loads) | 1.89–1.95x |
| Signed-colon fitted doubling slopes (nine loads) | 1.99–2.09x |
| Grouped-mark public-API matrix | 2,880 rows identical to reviewed integration HEAD |
| GCC 14 standard 8192 KiB stack, Debug / Release | Both pass in exact merge CI |
| GCC / Clang / MSVC and native ORT parity | Pass in exact merge CI |

The local compiler was MinGW GCC 16.1.0; GCC 14 standard-stack evidence comes
from the separate named CI jobs, not that local compiler. CTest includes fixture,
header-self-containment and umbrella-header checks. Local builds/staging are
under `.build/v027-main-*`; probe and CI receipts are under `.temp/v027-*`.

The real-bundle tests used pinned Silero source
`d38096cae9bf3ac846bbb88705428f3ed3801b96`, model SHA-256
`aecb207df9db34a079de2ba91edba2a9333839ad24de0cf17e7bc82424876786`,
and ONNX Runtime 1.30.0. The Windows runtime DLL SHA-256 was
`7e39e2bdbba836d98071ef28620735ba36a47c554cf794585269aecc50fab0da`.
The combined regression exercises homograph selection, ordinary-word stress
exclusion, numeric preservation and dictionary ownership of combining marks.

Issue #95 was reproduced against a fresh build of merged main before closing:
`OpenAI:−2 задачи` in Auto/SegmentCandidates keeps all three text fields
byte-exact, with ordered `AmbiguousNormalization @0:24` then
`UnresolvedNumber @7:17`. ASCII signs, first/intermediate grouped accents and
independent following numbers also passed. See the [closure receipt](https://github.com/LimiNode/tts-front-cpp/issues/95).

## Compatibility and limitations

- `AutomaticHomographsOnly` is opt-in. `DictionaryOnly` remains default and
  `Automatic` is unchanged. No model is downloaded or bundled with the library.
- [Text/effective-text checks](automatic-homographs-only.md) do not establish
  correct audio or infallible contextual stress. No voice/profile selection or
  Ephi audio acceptance is part of this release.
- [Russian noun agreement](russian-noun-catalog-behavior.md) is surface-local
  and catalog-bounded, not general morphology or mismatch repair. Governors,
  unknown nouns and ordinals retain their separately documented boundaries.
- [Signed-colon preservation](signed-colon-preservation.md) does not claim
  support for arbitrary numeric syntax. Its [grouped-mark qualification](signed-colon-grouped-mark-qualification.md)
  records comparisons against the original main as well as previous PR heads.
- [#101](https://github.com/LimiNode/tts-front-cpp/issues/101),
  [#102](https://github.com/LimiNode/tts-front-cpp/issues/102) and
  [#103](https://github.com/LimiNode/tts-front-cpp/issues/103) remain deferred.
  [Qwen #343](https://github.com/LimiNode/qwen3-tts-bridge-cpp/issues/343) is an
  adapter diagnostic follow-up, not a frontend metadata workaround.

## Remaining release gates

1. Qualify the exact release PR HEAD: Debug/Release, real ONNX bundle,
   installed package version 0.2.7, audits, format and push/PR CI.
2. Obtain final developer review of this release PR. Do not tag from a green
   branch push or use implementation approval as release approval.
3. After approval, merge and verify the exact release merge SHA and post-merge
   CI. Tag that verified commit and publish GitHub Release v0.2.7; verify tag
   dereference, source archives, availability and integrity.
4. Only after publication verification, perform the separately authorized
   branch/worktree/build cleanup with an exact-SHA manifest and preservation
   checks. No cleanup or release publication is performed by this PR.
