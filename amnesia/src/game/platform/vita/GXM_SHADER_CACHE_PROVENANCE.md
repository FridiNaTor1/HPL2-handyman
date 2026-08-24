# Native-GXM shader-cache provenance

`gxm-shader-cache-v1` is the fixed production catalog bundled in the Vita
Release VPK. It contains 13 programs and both stages of each program: exactly
26 `.h2gxp` entries using cache format 1 and compile profile 1.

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

The entries are bound to the source identities in
`HPL2/core/sources/impl/VitaGxmForwardShaderSources.cpp`. The complete sorted
entry manifest is `gxm-shader-cache-v1/MANIFEST.sha256`; its SHA-256 is:

```text
7e6202fafb6d2f8cc6ec68bf125ab70c19e8778c53736fad999892a402423b2b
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
26-entry manifest as one reviewed unit. An unchanged entry may be retained only
when its program ID, stage, source identity, compile profile, and validated
envelope all still match exactly.
