# Tokyo Night perspective tunnel

Status: current
Last verified: 2026-12-20
Evidence class: host / qemu / on-TV loader and runtime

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
Deployed to `192.168.178.87` on 2026-12-20. The staged hash matched,
native loader preflight passed, and atomic install replaced inode 71858
with 71975. The updated manifest passed 141/141 checks and saver reload
returned `ok`. Core PID 4519 persisted, the skin reported ready, and boot
counters stayed 0/0. Previous saver and manifest are backed up in
`/buffer/oa-saver-backup-4650b59b/`. Staging was removed.

The capture showed the active input, so it was discarded. Exit2 logged
saver dismissal. Visual acceptance and cadence remain open.
