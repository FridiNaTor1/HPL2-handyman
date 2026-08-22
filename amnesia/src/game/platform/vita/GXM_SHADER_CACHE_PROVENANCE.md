# Native-GXM shader-cache provenance

`gxm-shader-cache-v1` is the fixed production catalog bundled in the Vita
Release VPK. It contains 11 programs and both stages of each program: exactly
22 `.h2gxp` entries using cache format 1 and compile profile 1.

The current set was generated on 2026-08-22 by running the Release catalog
through the project's pinned extension-free vitaShaRK 1.5 path and the base
SceShaccCg compiler on an isolated Vita3K data root. The operator supplied a
lawfully extracted shader-compiler module for that cold generation run. The
module, its bytes, and SceShaccCgExt are not included in this repository, the
cache, the source archive, or the VPK.

The entries are bound to the source identities in
`HPL2/core/sources/impl/VitaGxmForwardShaderSources.cpp`. The complete sorted
entry manifest is `gxm-shader-cache-v1/MANIFEST.sha256`; its SHA-256 is:

```text
7274cf86bb25355dab9c651e70c9033c02446d0759edb37c2fb233ac4e3cbf5d
```

Release configuration and packaging run
`amnesia/src/BuildScripts/validate-vita-shader-cache.py`. Validation requires
the exact catalog set and checks every full-file SHA-256, cache envelope,
program/stage/source identity, compile profile, reserved field, payload size,
FNV-1a payload hash, GXP signature, and declared size. Symlinked directories or
entries and any missing or extra member fail closed. The generated VPK target
depends directly on the build-time validation stamp.

Runtime validation covered these passive, no-input Vita3K OpenGL cases:

- a cold compile produced all 22 entries;
- a warm writable-cache launch made no compiler-module access;
- with the writable cache entirely absent, all 22 stages loaded from `app0`
  and reached the rainy-hall intro without a compiler module; and
- a one-byte-corrupt writable fragment entry was rejected and recovered from
  the matching bundled entry without loading the compiler module or changing
  either file.

The catalog still requires validation on physical Vita hardware and through
the full campaign. Whenever a catalog source, cache format, or compile profile
changes, regenerate all 22 entries and update the complete manifest as one
reviewed unit; never mix entries from different generations.
