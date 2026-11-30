# Hardware ladder rerun hw0..hw4 on the current tree — 2026-11-30

Status: current (on-TV controlled ownership, one run per stage)
Last verified: 2026-11-30
Evidence class: on-TV controlled run; owner reauthorized this ladder explicitly
("Yes, run hw ladder"). No persistent change, no boot-hook change, stock
restored after every stage.

## Bundle

Rebuilt from the current tree (the ladder modules predate the latest UI work;
the core carries the control-input fix, so this reruns the ladder against
current code, not stale binaries):

```text
tar SHA256 3776c270fe789495b359ea31bb8fd0c0857f0c178c163fae6708dda11547
openaurora       42fdfa94e1cbc54410e8796b0e129b611ac29fc5e522264ac7ab0bf891f15725
mod_plat.so      bc56d9c0690fc9500603f24566163bd5b8bf2242cda1f3a30f19280f19c8bf6c
mod_panel.so     a580c13c8e138c33c4c03f7c87830f918a20ad6ab214ab2a0a35060bd542ebc2
mod_audio.so     5cfaf2bc685224783a9945af86bb4e0018aae5903fcc7e63658fad3a06cb3b61
mod_spi.so       79aa8a6b4a79c3f76faf3a42302623883464fc490a78fa591b063e4b81a6ff81
mod_tuner.so     a62b1619156040f802f64d572c50fcae0b5549e9247f86f50fa73b5e46724a1b
oa-wdtfeed       206c1ab5c3c2f223fab96d2825ff83b8eb7b4c2572b2c3017893481d80edb486
oa-client        f3d20a61a8a73e5f9349eeda94169433d720e55297b9977cfd82bc1226ad13e3
hw0.conf           6e596473d678d7edb3e1a53eae73caee053b3a149ccca0424251d43f36b663e3
hw1.conf           08c68fb72ca8320c4e11b1f267b3325d82078f8c3ac5b0d9bc04ebe4c2a2c263
hw2.conf           b9a012909e9db7c511eb657674c0b6403e6bc5fd3d7a2fe868bea2cf3029ffda
hw3.conf           e53af7f8355cbccbc6bf22e82dec8fea0ea60b0f96210dfb0c8def652b0f22bb
hw4.conf           1821db39e5fce36a113ef8f059b037e2c71ebf85a1068432151ade61a6583693
(the five stage configs are unchanged from HW-LADDER-2026-11-11)
```

Staged under `/buffer/oa-hw-ladder2` (fresh dir). Tar SHA256 matched in a
separate connection; on-TV `sha256sum -c manifest.sha256` passed and
`oa-wdtfeed`/`oa-client` run. Every hash above was mechanically compared
against the manifest after the run; all 13 match byte-for-byte, including the
on-TV check. The stage configs are unchanged from HW-LADDER-2026-11-11.

## Procedure (each stage)

The HW-LADDER-2026-11-11 runbook with one hardened gate: the external feeder
(`--node /proc/nvtstbcipc --interval 3 --timeout 10`) is started first and its
beats are verified in a **separate connection** before stock is touched;
appmgr/aurora PIDs are verified non-empty with abort guards before
SIGSTOP/SIGTERM. Then the core runs the stage config, the ready receipt and
states are read, `oa-client quit` stops the core, the absolute-path stop file
is written, feeder exit is verified, and `reboot -f` restores stock.

## Results

| stage | autoload | result |
|---|---|---|
| hw0 | plat | `plat ready 1 errors 0x0`; DRM fb_id 103, crtc 26, planes 40/54/55/56/59/60/61/62; `NDAL_VideoExt_OpenDevice(0,10)`; ready receipt; quit clean |
| hw1 | +panel | `plat ready 1 errors 0x0`; `panel percent 100`; ready receipt; quit clean |
| hw2 | +audio | `audio enabled 1 volume -1`; `i2s mclk -> 0x100 (0)`; ready receipt; quit clean |
| hw3 | +spi | `spi: device backend, 0 bytes` (`/dev/ntkspi`; `/conf/spi.bin` absent); ready receipt; quit clean |
| hw4 | +tuner | `tuner hw: rc=0 failed_step=5 nim=1 hal=1 tuner=1 seq=1 seq_rc=0 lnb=1 ir_code=21 ir_write=0 errno=1`; `ki2c: [i2c-0] Dev NACK`; tuner-state lock 0/strength 0 (no RF source); ready receipt; quit clean |

All five stages match the 2026-11-11 signatures exactly (same DRM topology,
same fb_id, same tolerated IR21 read NACK with errno 1).

## Restoration

After every stage: quit, feeder stop verified (`0` helpers), `reboot -f`,
stock verified. Final state: fb1 **1920x2160**, vendor Aurora **1755**,
**0** openaurora/oa-wdtfeed processes, **0** staging dirs (removed after hw4),
`oa_safe` present, `oa_boot`/`oa_fail` absent.

## Procedural findings (process, not firmware)

1. An early hw1 attempt combined feeder-start and stock-stop in one command
   without verifying beats; the feeder had exited on a stale stop file while
   stock Aurora was already stopped, and the MCU watchdog reset the set to a
   clean stock boot. No harm (stock boot, no flags/staging touched), but the
   runbook's gate order — beats verified in a separate connection BEFORE
   stock is touched, with abort guards on empty PIDs — is load-bearing and
   was applied strictly for all five stages afterwards.
2. The stop file lives one level above the bundle dir; a relative-path `rm`
   missed it. All staging/stop/log paths are absolute now, with a pre-start
   absence gate (abort if the stop file exists).

## Limits (unchanged from HW-LADDER-2026-11-11)

Not a cold boot (vendor kernel/PreInit already up; boot hook untouched). No
display/UI/scanout, no audible audio, no SPI transactions, no NIM IR/EEPROM
pass, no RF lock (no antenna/signal generator — owner/environment
prerequisite). One run per stage, no stress/power-cycle matrix.

Evidence: `artifacts/analysis/hw-ladder-rerun-2026-11-30/` (per-stage logs
were read live; the analysis dir carries the bundle manifest hashes and the
stage results above).
