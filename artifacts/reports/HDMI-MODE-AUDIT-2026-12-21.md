# HDMI input mode audit

Status: current
Last verified: 2026-12-21
Evidence class: firmware / host / qemu

Scope is HDMI receiver timing and scaler setup on the MB230. The receiver
timing table, the connector EDID, and successful rendering are separate
evidence. Earlier HDMI2 testing reported correct 1080p and 4K geometry in
[PICTURE-UI](PICTURE-UI-2026-12-17.md). Those observations do not cover the
entire table or this build.

## Firmware inventory

The NAND ap1 image `artifacts/workbench/rootfs/img-2144173174_vol-ap1.ubifs`
contains `modules/ntkdriver_nondovi.ko`, MD5
`fded7005651e37b8a1b5e8e89f73f4ff` (confirmed with `unsquashfs -cat`).
The workbench rootfs tree has a different binary at that path. The table
below comes from the matching read-only `nondovi` project, not that tree.

`DEV_SRC_FindMode_HDMI` at `0x602dcc` loads table address `0x74bc64`
at `0x602e48/50`, reads active width/height halfwords at offsets 12/14
at `0x602e8c/90`, and loads horizontal/vertical frequency bins at
offsets 4/6 with their tolerances at 8/10. The loop advances 56 bytes
at `0x602fd4` and uses the 112-entry bound at `0x602fc0`. It skips
flag bit 0 at `0x602e78`, checks bit 2 before success at `0x602ffc`,
and can use a closest-geometry candidate when no timing matches.
A returned index is therefore not a physical acceptance result.

Reproduce with the existing `DumpFirmware.java` against `ghidra_nondovi/nondovi`
in read-only mode: `--asm DEV_SRC_FindMode_HDMI` for the matcher and
`data:0074bc64:0x1880` for its table. Each row below is the active geometry
stored by the matcher and zero-based table index / vertical frequency bin
in Hz. The bins are rounded matching values, not precise EDID rates.
Interlaced entries can store field heights. Other special geometries, refresh
rates and transport variants require their own checks.

| Active geometry | Index / vertical frequency bin |
|---|---|
| 640×350 | 10/70, 14/85 |
| 640×400 | 12/70, 16/85 |
| 640×480 | 18/60, 19/66, 20/72.8, 21/75, 22/85, 58/75 |
| 720×240 | 0/59.9, 98/119.9, 108/239.8 |
| 720×288 | 1/50, 46/100, 99/100, 109/200 |
| 720×350 | 11/70, 15/85 |
| 720×400 | 13/70, 17/85 |
| 720×480 | 2/59.9, 100/119.9, 110/239.8 |
| 720×576 | 3/50, 81/60, 101/100, 111/200 |
| 800×600 | 23/56.1, 24/60, 25/72.2, 26/75, 27/85 |
| 832×624 | 28/75 |
| 848×480 | 48/49.6, 49/59.3 |
| 960×1080 | 41/60, 42/50 |
| 1024×384 | 29/87 (skipped) |
| 1024×768 | 30/60, 31/70, 32/75, 33/85, 56/74.9, 60/50 |
| 1152×720 | 45/49.8, 47/59.9, 61/75, 62/85 |
| 1152×864 | 34/75, 52/60, 53/70, 54/85 |
| 1152×870 | 77/75 |
| 1280×720 | 4/60, 5/50, 51/59.9, 66/50, 82/70, 83/74.7 |
| 1280×768 | 44/60 |
| 1280×800 | 84/60, 85/74.9 |
| 1280×960 | 35/60, 36/85, 55/75, 64/49.8 |
| 1280×1024 | 37/60, 38/75, 39/85, 57/72, 59/67, 63/49.8, 86/70 |
| 1360×768 | 43/59 |
| 1400×1050 | 70/60, 71/74.9, 72/85 |
| 1440×900 | 67/59.9, 68/75, 69/84.8 |
| 1600×1200 | 40/60, 65/49.9 |
| 1680×1050 | 73/60, 74/74.9, 75/85 (skipped) |
| 1920×540 | 6/60, 7/50, 102/120, 103/100 |
| 1920×1080 | 8/60, 9/50, 50/59.9, 78/24, 79/25, 80/30, 104/120, 105/100 |
| 1920×1200 | 76/60 |
| 1920×2205 | 87/24 |
| 2560×1080 | 106/120, 107/100 |
| 3840×2160 | 88/60, 89/50, 90/30, 91/25, 92/24 |
| 4096×2160 | 93/60, 94/50, 95/30, 96/25, 97/24 |

## HDMI2 advertised modes

`edid-decode /sys/class/drm/card1-DP-1/edid` decoded `65UHD_LCD_TV` with
base and CTA blocks. Served EDID SHA256
`0cc7363ee9cdf9e2eaad28dbd1d7590b81e38e17d9631fbbf79dc101c3980d38`.
It advertises **1280×800 at 59.810 Hz** (DMT 0x1c, 83.5 MHz) and
**1280×720 at 50 and 60 Hz** (VICs 19 and 4). The fractional 720p option
was previously exposed by the host. The base block lists PC modes from
640×480 through 1680×1050, plus 1080p60 and 3840×2160p60 detailed timings.
The CTA block lists SD progressive and interlaced, 720p, 1080i/p and
3840/4096×2160 at 24/25/30/50/60 Hz. The EDID is a snapshot from this
connection and profile, not a universal mode list for all ports.

## OpenAurora coverage and remaining gaps

The native source path already calls the vendor `_SRC_MODE_FindMode` and
HDMI mode configuration through oa-viu. There is no separate CEA-only
userspace allowlist. The descriptor overlay normally copies live active
geometry and preserves fetched non-4K timing words. Its 480-line minimum
excluded known 350/400-line PC geometry. The extracted active raster decoder
now accepts those modes, keeping 240/288 field-height cases outside that
repair until their field/frame contract is tested. This change does not
explain or reproduce the reported 1280×800 failure, since 800 already passed
the old geometry guard.

Host source-path, source-HDMI-event, event-I/O, source-VIN and source-map
tests passed. The VIN test covers packed 350/400-line, 720p, 1280×800 and
4096×2160 samples, a rejected field height and an error return. ARM module
build and ARM/qemu VIN test passed. ARM artifact
`openaurora/build-tv-v3/hdmi-mode-audit/modules/mod_source.so`, SHA256
`61d38bafc9b3a50db7336eaabac517e6cd8b0271dd188fab277bd80da5a2f574`.
The TV was unreachable after the
maintained wake attempt, so the build was not deployed and no live modes
were switched. Live coverage is still open for 720p, 1280×800, the lower
PC modes and the remaining firmware timings. For HDMI2, verify the actual
host output mode and receiver raster/refresh before judging visible geometry.
