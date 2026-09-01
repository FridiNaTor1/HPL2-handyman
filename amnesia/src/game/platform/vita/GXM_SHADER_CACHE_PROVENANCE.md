# Native-GXM shader-cache provenance

`gxm-shader-cache-v1` is the fixed production catalog bundled in the Vita
Release VPK. It contains 19 programs and both stages of each program: exactly
38 `.h2gxp` entries using cache format 1 and compile profile 1.

The baseline catalog was generated on 2026-08-22 by running the Release catalog
through the project's pinned optional developer shader-compiler path on an
isolated Vita3K data root. The appended
`VitaForwardSceneEffectsComposite` and `VitaForwardImageTrailAccum` vertex and
fragment stages were generated the same day by isolated Debug Preview and
standalone cache-harness runs. Five bloom and scene-composite fragment programs
were regenerated on 2026-08-23 after matching the retail blur and luminance
combine. A later dynamic alpha-cutoff experiment changed all six ordinary
forward fragment programs, but deterministic post-intro testing showed that it
could discard world geometry. Those six entries were therefore restored
byte-for-byte to their validated 2026-08-22 versions; decal lighting and the
other renderer improvements remain independent of that shader experiment. On
2026-08-24, the five opaque lit fragment stages were regenerated from their
exact sources after adding the uniform active-light limit used by the Vita
performance policy. The scene composite, scene-effects composite, and image-
trail fragment stages were regenerated in the same refresh after removing the
inactive bloom samples and arithmetic from the no-bloom Vita policy. The
translucent stage did not change in that refresh. A subsequent 2026-08-24
refresh regenerated all six ordinary forward fragment stages and the sky-box
fragment stage so the default gamma path can skip an exponent-one `pow` while
adjusted gamma retains the nonlinear correction. The operator locally supplied
a lawfully obtained shader-compiler module for the cold-generation runs. The
module, its bytes, and proprietary compiler extensions are not included in
this repository, the cache, the source archive, or the VPK. Production uses
only the fixed native GXM cache and needs no shader-compiler module.

On 2026-08-28, six entries were appended for dedicated lit-decal base,
shadow, and shadow/gobo programs. Their fragment sources restore the desktop
renderer's fixed 0.01 decal-alpha cutoff before fog and lighting work, while
the ordinary solid program sources and all 26 existing cache entries remained
byte-for-byte unchanged. The six stages were cold-compiled by the exact-catalog
harness in an isolated Vita3K root, after which the strict 16-program/32-stage
validator accepted the combined catalog. A following compiler-absent warm run
progressed through catalog setup without a cache miss or cache write; the
combined SHA-256 of all 32 cache files remained unchanged.

A second 2026-08-28 refresh replaced exactly six stages. The ordinary solid
and base lit-decal programs now share a fixed one-light vertex path without a
tangent fetch and use fragments without dormant normal/specular-map work or
light slots one through three. The two native-resolution final-composite
fragments replace per-channel exponentiation with the bounded Vita gamma
transfer. The other 26 cache entries remained byte-for-byte identical. An
isolated cold harness run compiled and linked the current catalog and produced
all 32 exact entries. A compiler-absent warm run made no cache write and left
all 32 entry hashes unchanged; Vita3K retained its known harness-teardown host
fault, so this is not recorded as a clean harness process exit.

A third 2026-08-28 refresh replaced the nine fog-capable forward fragments.
Linear fog endpoints and the authored exponent-one and exponent-one-half curves
now avoid a general per-pixel power operation; every other exponent retains the
original bounded power expression. The changed stages were cold-compiled in an
isolated runtime and accepted with the other 23 entries by the strict validator.
The catalog then appended the two stages of
`VitaForwardSolidSharedDiffuseAlpha`, an exact static specialization for
materials whose diffuse and alpha slots reference the same texture object. It
preserves the original raw-alpha cutoff while reducing the two identical
texture reads to one. A second isolated cold run produced those two stages and
the strict 17-program/34-stage validator accepted the final catalog. Finally, a
compiler-free bundled-cache gate with an empty writable shader cache loaded
both Rainy Hall and Cellar Archives without writing an override; the isolated
runtime was restored byte-for-byte afterward. The cold harness retained its
known Vita3K host-teardown fault after cache materialization and is not claimed
as a clean process exit.

A fourth 2026-08-28 refresh appended the vertex and fragment stages for
`VitaForwardTranslucentAdd`. This exact additive permutation removes only the
generic blend-mode uniform and unreachable non-additive branches. An isolated
cold harness run materialized all 36 stages and restored both its application
and writable cache byte-for-byte. The permutation remains disabled until it
passes a physical-Vita image A/B. The same hardware session exposed saturated
yellow alpha-cutout geometry from `VitaForwardSolidSharedDiffuseAlpha`, despite
that program rendering normally in Vita3K. That specialization is now also
disabled and is not even registered at runtime; affected materials return to
the previously validated generic solid program. Both catalog entries are kept
only for isolated investigation, with explicit fail-safe generic fallbacks.

On 2026-09-01, a diagnostics-only `VitaForwardSolidFastLightMath` program
appended two stages without changing the preceding 36 entries or their program
identifiers. Its fragment reuses one squared light distance for both direction
normalization and radial falloff, eliminating the fixed one-light path's
distance reconstruction and duplicate dot product while preserving its
samplers, uniforms, falloff curves, spotlight cone, fog, gamma, and material
output. The two exact stages were cold-compiled by the cache-enabled catalog
harness in the isolated Vita3K root, which materialized the complete 38-entry
cache before its known host-side teardown termination. The isolated runtime's
application and pre-existing writable cache were restored byte-for-byte after
capture. A following runtime-compiler-free full-game gate loaded both new
stages from the bundled `app0:` cache, initialized the forward renderer, and
reached a visible gameplay scene in Vita3K without a writable-cache entry or
shader-cache error; its temporary application swap was restored byte-for-byte.
The program is instantiated and selectable only in diagnostics builds; normal
builds keep the established solid program and incur no renderer-path overhead.

Later on 2026-09-01, the scene-effects composite fragment was regenerated after
replacing its five independent radial scene taps with a three-tap bilinear
approximation. The distortion maps and trigonometric displacement are resolved
once at the center UV; the two symmetric samples use the exact bilinear pairing
of each side's authored 0.1 outer and 0.2 inner weights. The normalized 5:3:3
kernel therefore preserves total energy and the original kernel's first moment,
while gamma, sepia, image trails, texture bindings, and scene count remain
unchanged. An isolated Vita3K cold harness materialized only the new fragment;
the other 37 canonical entries were retained byte-for-byte. The strict catalog
validator accepted the resulting 38-stage cache, and the bounded harness run
reported no shader compilation or linking error before termination.

The entries are bound to the source identities in
`HPL2/core/sources/impl/VitaGxmForwardShaderSources.cpp`. The complete sorted
entry manifest is `gxm-shader-cache-v1/MANIFEST.sha256`; its SHA-256 is:

```text
a68cc7f8202d67190da629a43c8882269c8786aca17c7aefe5e5607c423babe8
```

Release configuration and packaging run
`amnesia/src/BuildScripts/validate-vita-shader-cache.py`. Validation requires
the exact catalog set and checks every full-file SHA-256, cache envelope,
program/stage/source identity, compile profile, reserved field, payload size,
FNV-1a payload hash, GXP signature, and declared size. Symlinked directories or
entries and any missing or extra member fail closed. The generated VPK target
depends directly on the build-time validation stamp.

The baseline catalog covered these passive, no-input Vita3K OpenGL cases before
the two screen-effect programs were appended:

- a cold compile produced every baseline entry;
- a warm writable-cache launch made no compiler-module access;
- with the writable cache entirely absent, every baseline stage loaded from
  `app0`
  and reached the rainy-hall intro without a compiler module; and
- a one-byte-corrupt writable fragment entry was rejected and recovered from
  the matching bundled entry without loading the compiler module or changing
  either file.

For the appended programs, isolated cold starts compiled and validated the exact
screen-effects and image-trail source stages. An early screen-effects fragment
draft was rejected because of an ambiguous shader-language overload and was not
added to the catalog; the corrected source produced the catalog entry recorded
by the manifest. The expanded harness then passed the complete 13-program link
and reflection matrix and advanced through its draw/present checkpoints through
stage 25 in isolated Vita3K paths. The emulator host faulted during teardown
before the guest wrote its final result marker, so this is not claimed as a clean
harness exit. The strict 13-program/26-stage host validator accepts the combined
catalog.

The 2026-08-24 performance refresh used a fresh isolated Vita3K root and the
persistent-cache form of the same exact-catalog harness. The run was passive
and bounded, with no virtual input. Each of the eight changed fragments was
compiled and stored, and the harness continued beyond catalog materialization.
Because it advances only after the current program has linked, had its sampler
contract checked, and torn down, this also exercised those gates for all eight
changed programs. The run was terminated after cache materialization rather
than treated as a clean full-harness exit. The strict validator accepts the
resulting exact 26-stage catalog. A following compiler-absent warm run made no
cache writes and reported no compiler or shader-cache miss before progressing
beyond catalog setup.

The gamma-fast-path refresh used another fresh isolated Vita3K root. Exactly
the seven changed scene fragments were compiled and stored during a passive,
bounded exact-catalog run, which continued beyond catalog materialization. A
following compiler-absent warm run again progressed beyond catalog setup,
reported no compiler or shader-cache miss, and left every cache byte and
timestamp unchanged. Neither run used virtual input.

The expanded catalog has also been exercised in a compiler-free, bundled-cache
Simulacrum launch with the writable cache absent. Corrupt-writable recovery has
not yet been repeated for every regenerated entry. The catalog has not been
validated on physical Vita hardware or through a full campaign playthrough.

The catalog still requires validation on physical Vita hardware and through a
full campaign playthrough. Whenever a catalog source, cache format, or compile
profile changes, capture every changed or new stage and update the exact
38-entry manifest as one reviewed unit. An unchanged entry may be retained only
when its program ID, stage, source identity, compile profile, and validated
envelope all still match exactly.
