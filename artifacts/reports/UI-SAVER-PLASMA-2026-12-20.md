# Catppuccin plasma

Status: current
Last verified: 2026-12-20
Evidence class: host / qemu / on-TV loader and runtime

The Catppuccin opener previously mapped a sine sum to six discrete colors on
a 14×8 grid with gaps. It now combines horizontal and vertical traveling waves,
a diagonal wave, and a ripple from a moving center. Interpolation through the
theme colors makes the overlapping waves read as a continuous plasma.

The renderer submits one 192×108 RGBA texture with uniform stage opacity.
Engines without scaled blits draw a coarse, gapless sample of the same field.
Host preview inspection and `check-saver` passed. The DSO regression verifies
neighboring color gradients, changes over time, fade alpha, and the fallback.
The ARM DSO passed the same test under qemu and the target symbol audit.

ARM artifact `openaurora/build-tv-v3/saver-plasma/modules/mod_saver.so`,
SHA256 `379badd020c5f87c95dd7f3e992a17ebcf3d8873c92b8ea691570f1dfca8bc94`.
Deployed to `192.168.178.87` from `dc085690`. Separate staging hash checks
and native loader preflight passed. Atomic install replaced inode 71975
with 71983. The installed manifest passed 141/141 checks and has SHA256
`0bc289b24e9f00f1c93e51a33bf4a24f743a1617ac163202748da38dbdb3ad52`.
The hot reload returned `ok`, and core PID 4519 mapped inode 71983. The saver
was started, the skin reported ready, and boot counters remained 0/0.
Staging was removed. Rollback files are in `/buffer/oa-saver-backup-dc085690/`.
Tokyo Night was selected at verification. Catppuccin visual and cadence
acceptance on the TV remain open.
