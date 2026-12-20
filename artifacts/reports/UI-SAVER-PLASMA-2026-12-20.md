# Catppuccin plasma

Status: current
Last verified: 2026-12-20
Evidence class: host / qemu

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
TV deployment and perceived cadence remain open.
