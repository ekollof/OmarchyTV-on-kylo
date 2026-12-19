# Procedural saver objects and morphs

Status: current
Last verified: 2026-12-19
Evidence class: host / qemu / on-TV
Supersedes: the cube/sphere-only source implementation; the prior deployment in
[UI-SAVER-REVIEW](UI-SAVER-REVIEW-2026-12-19.md) records the previous TV install.

Owner request: pyramids, demoscene ducky, GL teapot, toroids and demoscene
morphs/transforms. These are native Omarchy decorative objects, not a recovered
firmware contract or a stock-UI parity claim. No new hardware API is involved.

## Objects and rendering

The fourth demo stage now cycles cube, sphere, square pyramid, procedural rubber
duck, classic Utah/GLUT teapot, torus and (2,3) trefoil torus knot. Palettes remain
theme-derived, including the duck's body/bill; its eyes have a dark material.

Every model uses 32 patches, each sampled on a 3×3 grid. The common index order
supports continuous interpolation of positions and materials, with a 2.8 s hold
and a 1.6 s smoothstep morph. The object clock derives from elapsed saver time,
offset by theme, and keeps advancing while the other demo stages are visible.
It is independent of the existing 9 s / 2.2 s four-stage schedule. Morph weights
for the polygon models are continuous; the older twelve-step stage crossfades
are unchanged.

Morphs include a short deterministic patch explosion and height-dependent twist;
held and morphing objects tumble in yaw/pitch/roll, bob, and squash/stretch.
Differing patch connectivity intentionally opens into shards mid-morph and
reassembles into the next object. It is not a closed manifold throughout a
transition. The floor is stationary. Face normals are recomputed after all
geometry transforms, and the copied mesh still precedes wordmark/clock quads.

There are exactly **774 vertices / 258 triangles** per submission: 256 object
triangles and two floor triangles. This remains below the unchanged display-v4
1536-vertex limit. Unit samples are cached once per object per DSO lifetime
(32,256 bytes for all seven sampled models); generation uses fixed stack arrays,
precomputes global rotation trigonometry per frame, and skips per-point twist
trigonometry during holds. No per-frame heap allocation is added to the generator.
The existing GLES worker still sorts triangles, uploads them and depth-tests.
Backface culling remains disabled: the morphs expose and invert surfaces.
No native TV frame-rate improvement is claimed from the CPU-side changes.

If mesh submission is unavailable or rejected, the saver depth-sorts 128 samples
from the same transformed mesh and draws point sprites. Thus the CPU fallback
shows the new objects/morphs as well. Fades, per-paint lookup/release and the
public saver/display service ABIs are unchanged.

## Teapot provenance

The model uses the classic ten bicubic patches, reflected to 32 patches, from
[FLTK release-1.4.4 freeglut_teapot_data.h](https://github.com/fltk/fltk/blob/release-1.4.4/src/freeglut_teapot_data.h).
Upstream file SHA256:
`6898a8e4becaaffbe579c5cd362e1541a13401ec7b123a9937b5d5db4a545c43`.
`openaurora/modules/saver/teapot_data.h` retains the upstream freeglut and Silicon
Graphics permission notices; adaptations are const float control points, byte
indices, local names and removal of unused texture coordinates. No external GLU,
GLUT library, runtime asset parser or new deployment asset is required.
The duck and other models are procedural project geometry.
Adapted header SHA256:
`51ac090c8224d8b8a2fc0c2a3730c3a681f2421a3640e8e7f1f446b0db43ff9b`.

## Verification

```sh
make -C openaurora CC=cc BUILD=/tmp/tvhack-saver-objects check-saver saver-mesh-mesa
make -C openaurora CC=cc BUILD=/tmp/tvhack-saver-review check-ui-skin scene-gles-mesa
make -C openaurora CC=cc BUILD=/tmp/tvhack-saver-objects-sanitize \
  CFLAGS='-std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined -fno-omit-frame-pointer' \
  LDFLAGS=-fsanitize=address,undefined check-saver
```

Host tests and ASan/UBSan/LeakSanitizer pass. The real DSO test adds 1,088 polygon
paints across two DSO lifetimes, checking exact cardinality, finite positions,
normalized-or-degenerate normals, changing geometry and deterministic reload.
Previous seven-theme, fade, release and fallback checks remain active.

`tests/saver_mesh.c` supplements the DSO test with model-specific invariants:
sphere radius, six planar cube faces, convex outward winding, pyramid apex/base,
duck eye materials, teapot reflection/bounds/index validity, torus hole/tube
radius, and toroid seam closure. It checks vertex continuity around morph/hold
boundaries, cycle return and the angular phase wrap, plus zero-fade endpoints.

The optional Mesa build uses the production GLES renderer and the actual mesh
builder to render seven held poses and a duck→teapot morph. The preview is
[`objects.png`](../analysis/ui-saver-objects-2026-12-19/objects.png): left-to-right,
top row cube/sphere/pyramid/duck; bottom row teapot/torus/knot/mid-morph.
It is host framebuffer readback, not a TV screenshot or cadence measurement.

The isolated ARM build is `openaurora/build-tv-v3/saver-objects`. Both the real
ARM saver DSO test and model-invariant executable pass under
`qemu-arm-static -L artifacts/workbench/rootfs/root`. The module symbol audit
passes for this one DSO (no core in that directory); libc/libpthread/libm symbol
requirements are GLIBC_2.4. The full repository test suite was not run.

```sh
make -C openaurora TARGET=tv BUILD=build-tv-v3/saver-objects \
  CC=../artifacts/workbench/gcc-arm-10.2-2020.11-x86_64-arm-none-linux-gnueabihf/bin/arm-none-linux-gnueabihf-gcc \
  build-tv-v3/saver-objects/modules/mod_saver.so \
  build-tv-v3/saver-objects/tests/saver build-tv-v3/saver-objects/tests/saver_mesh
qemu-arm-static -L artifacts/workbench/rootfs/root \
  openaurora/build-tv-v3/saver-objects/tests/saver \
  openaurora/build-tv-v3/saver-objects/modules/mod_saver.so
qemu-arm-static -L artifacts/workbench/rootfs/root openaurora/build-tv-v3/saver-objects/tests/saver_mesh
python3 openaurora/tests/check_module_symbols.py openaurora/build-tv-v3/saver-objects
```

Final formatted ARM artifact identities, relative to the isolated build:

| Artifact | SHA256 |
|---|---|
| `modules/mod_saver.so` | `5d135f715216701aa593a7562f851db13bb5aeae431a786f7582e8e911e2734a` |
| `tests/saver` | `bb091465d021abe7b06cc4aa1b1588544ec30b77683b1cc1f94794f882d96815` |
| `tests/saver_mesh` | `20e53c5e3e68ed0a2f4f6f54cfd8f52c90ce47af906d9106692f5224715cd338` |

## TV deployment, 2026-12-19

Deployed the ARM saver from `842fe635` to `192.168.178.87`, MAC
`70:54:b4:fe:70:c6`. Separate staging hash verification and native ABI 3
loader preflight passed. Atomic installation replaced inode 71192 with 71209.
The updated manifest passed all 124 checks, and `reload saver` returned `ok`.
The skin reported ready and core PID 5303 persisted with boot counters 0/0.
Rollback copies of the previous module and manifest are under
`/buffer/oa-saver-backup-842fe635/`.

The [TV capture](../analysis/ui-saver-objects-deploy-2026-12-19/polygon.png)
shows the Tokyo Night pyramid behind the wordmark and clock. Exit2 logged
fade-out and dismissal. Final status showed the saver started and skin ready.
Staging was removed. Manifest SHA256 is
`b795e462780b59fdfa12e522b79977b992980345acf326c40615376cd59307c8`.
Full object-cycle appearance and cadence remain open.
