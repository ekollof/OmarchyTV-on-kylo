# Tokyo Night perspective tunnel

Status: current
Last verified: 2026-12-20
Evidence class: host / qemu

The ring and spoke effect is replaced with a rectangular neon tunnel.
Each pixel intersects the first wall along a viewing ray. Inverse radius
gives depth, which drives the repeating ribs and distance fog. Wall-local
coordinates keep the rails connected from the drifting opening to the
screen edges. The effect uses one 256×144 RGBA blit per frame with a coarse
rectangle fallback for engines without scaled blits.

Host preview inspection and `check-saver` passed. The DSO test verifies
visible walls, a dark opening and changing frames. The ARM DSO passes
the same test under qemu and the target symbol audit.

ARM artifact `openaurora/build-tv-v3/saver-tunnel/modules/mod_saver.so`,
SHA256 `117176cdd1549ac48bab7e15112e871dfbd57089c53c6fa1f4883eff0c42ef21`.
TV deployment and perceived cadence remain open.
