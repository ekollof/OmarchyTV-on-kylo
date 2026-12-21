# Tooling and search recipes

The goal is to answer “where is this contract?” from the firmware, not from a
decompiler guess. Every query below is read-only and local.

**Local-only paths.** `artifacts/workbench/` (Ghidra projects, extracted rootfs,
objdump cache, ARM toolchain) and `artifacts/dumps/` are not in git. The commands
below use the original host's paths; in a fresh clone, create your own project
and extracted tree from your own dump ([../reproduce/README.md](../reproduce/README.md))
and substitute those paths. Nothing here requires the original set's files.

## Ghidra headless

The stock HDMI mode table and its read-only Ghidra extraction commands are
recorded in [HDMI-MODE-AUDIT](../../artifacts/reports/HDMI-MODE-AUDIT-2026-12-21.md).

Canonical launcher:

```sh
GH=/opt/ghidra/support/analyzeHeadless
RE=openaurora/tools/re
```

The project/program map is in [README.md](README.md) and
[binaries.md](binaries.md). Always use `-readOnly -noanalysis` on an existing
project, and never open the same project concurrently.

```sh
# Exact symbol decompile (+ instructions):
$GH artifacts/workbench/ghidra_proj Aurora -process aurora.elf \
  -readOnly -noanalysis -scriptPath "$PWD/$RE" \
  -postScript DumpFirmware.java PLAT_VAUD_SwitchHP

# Exact address, with disassembly:
$GH artifacts/workbench/ghidra_proj Aurora -process aurora.elf \
  -readOnly -noanalysis -scriptPath "$PWD/$RE" \
  -postScript DumpFirmware.java --asm @0x8d3fd8

# Data dump:
$GH artifacts/workbench/ghidra_proj Aurora -process aurora.elf \
  -readOnly -noanalysis -scriptPath "$PWD/$RE" \
  -postScript DumpFirmware.java data:0x136aa18:8

# Callers/data references:
$GH artifacts/workbench/ghidra_proj Aurora -process aurora.elf \
  -readOnly -noanalysis -scriptPath "$PWD/$RE" \
  -postScript FindCallers.java --calls PLAT_VAUD_SetSoftMute
```

- `DumpFirmware.java` accepts an exact symbol, `@0xADDR`, `--asm`, and
  `data:ADDR:LEN`. It also searches function names.
- `FindCallers.java` reports call and data references; use it instead of a
  whole-binary grep when asking “who calls X”.
- `DecompileRaw.java` is for an exact Thumb entry Ghidra did not define. Run
  it only on a **disposable copy** of the project; it creates the function
  there. Never modify the canonical project.
- `-process` names vary by project: `aurora.elf`, `libNDAL3.so`,
  `libNDAL_EX.so`, `ntkdriver_nondovi.ko`, `ntkndpdrm.ko`, `PreInit.ko`,
  `libdirectfb_tdga.so`, `ntkethmac.ko`, `ntkndpalsa.ko`,
  `ntkndphdmiswitch.ko`, `ntkndpextin.ko`, `libmali.so`.

## Extraction from the NAND dump

```sh
artifacts/scripts/extract_from_dump.sh vendor:/com.nvt.idtv/aurora.elf -o /tmp/out
artifacts/scripts/extract_from_dump.sh vendor2:/dynamic_ui -o /tmp/out
artifacts/scripts/extract_from_dump.sh root:/lib/modules/ntkndpdrm.ko -o /tmp/out
```

- Sources: `root` = fs0, `vendor` = ap0, `vendor2` = ap1.
- `/conf` (apdat0) is not supported by the helper. Carve 0xA00000 bytes at
  NAND offset 0xE340000 with `dd`, then extract it as root with ownership
  preserved: `sudo .venv/bin/ubireader_extract_files -k -o conf-ubi apdat0.img`
  (see [../reproduce/root-payload.md](../reproduce/root-payload.md)).
- The extractor uses `artifacts/workbench/rootfs/*` as caches. If a hash does
  not match the report, re-extract before analysing.
- The kernel DTB is not in those three volumes. It is embedded in the NAND at
  offset `0xac0040` (FDT magic, totalsize `0x11bb3`, MD5
  `7cda0296a5a1be944df93120aab26085`). Read `func_pin_tbl` without a live
  query:
  `python3 openaurora/tools/re/dtb-func-pin.py --name HP_MUTE` (options
  `--dump`, `--offset`). This recovered EARPHONE/HP_MUTE/AMP_MUTE pins and
  levels for AMP-BALANCE.

## BinSVG resources

The shipped theme pack is
`artifacts/workbench/rootfs/vendor2/dynamic_ui/telefunken18_svg.{txt,bin}`.
Resolve names and dump named rectangles before inventing geometry:

```sh
cc -Iopenaurora/include -D_GNU_SOURCE -std=c11 -O2 \
  -o /tmp/svg-rects openaurora/tools/re/svg-rects.c \
  openaurora/common/svg_pack.c openaurora/common/binsvg.c
/tmp/svg-rects .../telefunken18_svg.txt .../telefunken18_svg.bin 80 32 36
```

Record 80 is the stock channel-list dialog; its `main_rectangle`, tabs and
listbox are used by CHANNEL-LIST-GEOMETRY. `svg-names.c` maps IDs to names and
`svg-animations.c --rectangles/--elements` walks the pack. A capture alone is
not resource evidence; keep both.

## Fast instruction and symbol search

`artifacts/workbench/aurora.dis` is the objdump cache for `aurora.elf`
(~189 MB, `objdump -d --no-show-raw-insn`). Use it for instruction-level greps
without re-disassembling:

```sh
grep -n "bl .*<PLAT_AUDIO" artifacts/workbench/aurora.dis
grep -n -A20 -B5 "^ 8d3fd8:" artifacts/workbench/aurora.dis
```

For a kernel module (ET_REL; symbols are section-relative):

```sh
ARM=artifacts/workbench/gcc-arm-10.2-2020.11-x86_64-arm-none-linux-gnueabihf/bin/arm-none-linux-gnueabihf
M=artifacts/workbench/rootfs/vendor2/modules/ntkdriver_nondovi.ko

$ARM-nm -n "$M" | grep -iE "Mpfw|PQ|OSD|TCON"     # symbol offsets
$ARM-objdump -dr --no-show-raw-insn --start-address=0x253d84 \
  --stop-address=0x254080 "$M"                     # function + relocations
$ARM-readelf -S "$M" | grep -E "text|rodata"       # section layout
strings -t x -a "$M" | grep -i "PQ_MPFW"           # file offset of a string
```

`objdump -dr` prints relocation names (`.LC*`, `.LANCHOR*`, `R_ARM_CALL`),
which is how a string/data reference is tied back to a function. For an
ET_REL module, do not apply `.text` offsets to `.init.text` or `.rodata`.

For `aurora.elf`, which is stripped in the ordinary sense but keeps dynamic
names:

```sh
$ARM-nm -D --defined-only artifacts/workbench/rootfs/vendor/com.nvt.idtv/aurora.elf | grep -i audio
$ARM-readelf -d artifacts/workbench/rootfs/vendor/com.nvt.idtv/aurora.elf
```

Kernel owners in `openaurora/tools/boot/kernel/`: `oa-viu` (`/dev/oa-viu`,
driven by `build-tv-v3/oa-viuctl info|conn|setconn|desc|change`) and
`oa-dummap` (`/dev/oa-dummap` phys mmap + dumb GEM phys lookup; valid-handle
PHYS verified on-TV 2026-12-15; vendor `drm_gem_object_lookup` takes
`drm_file*` from vendor file `private_data` at +0xb4). The
complete build recipe (config traps, header regeneration, KALLSYMS
strip, patch gate, verification vs stock `.ko`, on-TV load/unload
test) is canonical in `openaurora/tools/boot/kernel/README.md` — read
it before building; do not improvise. Short version: vendor
`struct module` is 0x200 with init@+0xe8/exit@+0x1e8;
`patch_this_module.py` rewrites the generic +0xdc/+0x1c4 relocations
and refuses non-0x200 sections. `CONFIG_KPROBES=y` selects
`CONFIG_KALLSYMS=y` and `CONFIG_KPROBE_EVENT` (default y) selects
TRACING — both must be kept out of the generated headers
(`olddefconfig modules_prepare`, then strip KALLSYMS from
`autoconf.h`/`auto.conf`), or modules load with the wrong layout and
oops later in kallsyms iteration. Build with
`sh openaurora/tools/boot/kernel/build-modules.sh <KT> <CROSS>`;
offline `oa-mockdev` mocks both devices (`oa-mockdev-probe` checks
the ABI).

## ARM execution and tests

```sh
# Host build/tests (no vendor HAL):
cd openaurora && make check

# Cold-start contract and no-UI ladder (fake HAL; no TV):
make check-cec-audio check-plat-drm-gate check-plat-startup-wait \
     check-hw-stage-profiles check-hw-ready

# Real ARM modules over modeled TV devices (qemu; local rootfs/vendor libs):
make check-qemu-fb-real check-qemu-panel-real check-qemu-hotplug-real

# ARM + qemu with the extracted rootfs:
qemu-arm-static -L ../artifacts/workbench/rootfs/root build-tv-v3/tests/<binary>

# Offline Omarchy UI + real Eyes Wide intro (after the qemu harness creates
# /tmp/opencode/tvroot-jail; sim_display + staged oa-introplay/oa-mockdev):
python3 openaurora/tools/qemu-omarchy-drive.py \
  --root /tmp/opencode/tvroot-jail --keys 22 \
  --expect-intro --expect-intro-done

# Offline full-set takeover/unit checks:
cd openaurora && make check-oa-dial check-oa-bwl check-oa-keepalive \
  check-supervise-boot check-ui-skin

# Full mockable firmware harness (15 checks): rebuilds helpers, broker
# NAM+BWL wire/vendor libnpc client, gst/OMX, real UI intro in jail sysroot,
# full-set takeover offline, aurora deep init:
python3 openaurora/tools/qemu-firmware-harness.py

# TV/ARM build (glibc 2.23; do not use musl for vendor libs):
make TARGET=tv BUILD=build-tv-v3 \
  CC=../artifacts/workbench/gcc-arm-10.2-2020.11-x86_64-arm-none-linux-gnueabihf/bin/arm-none-linux-gnueabihf-gcc

# Offline stock channel/filter recorder, including selector arrow pixel gates:
make check-ui-channels-stock-capture
```

Keep focused sanitizer runs and the full suite distinct. A qemu run proves ARM
execution against a guest rootfs, not device effects. A CPU-only on-TV run is
not display/HAL acceptance. `check-ui-channels-stock-capture` is also entirely
offline: it renders the real ui_vendor recorder with vendor fonts/assets and
checks the filter selector crops against the stock capture; it does not contact
the TV.

## Procedural saver geometry

For procedural saver model invariants and a host GLES contact sheet, run
`make -C openaurora CC=cc BUILD=/tmp/oa-saver-models check-saver saver-mesh-mesa`.
The optional Mesa target requires host EGL/GLES2 and writes
`/tmp/oa-saver-models/tests/saver-objects.ppm` (top-down RGB); `ffmpeg -i
<input.ppm> -frames:v 1 <output.png>` converts it to a shareable PNG. It uses
the real mesh builder and production renderer without accessing the TV.
Model and licensing scope: [UI-SAVER-OBJECTS](../../artifacts/reports/UI-SAVER-OBJECTS-2026-12-19.md).

## Atomic live-module staging

A running `dlopen` mapping keeps the old file inode alive. Rewriting that inode
in place can fault even when the replacement bytes are identical; the
2026-11-30 TV A/B reproduced SIGSEGV with `cat > modules/mod_ui_vendor.so` and
passed with same-directory temp+rename. Use the maintained helper rather than
ad-hoc copying:

```sh
# Host: upload only to a different, unmapped candidate pathname.
tools/tvssh.sh 'cat > /buffer/BUNDLE/mod_ui_vendor.candidate.so' \
  < openaurora/build-tv-v3/modules/mod_ui_vendor.so

# Separate successful TV connection: verify the candidate against the host.
tools/tvssh.sh 'cd /buffer/BUNDLE &&
  sha256sum mod_ui_vendor.candidate.so modules/mod_ui_vendor.so'

# After comparing the candidate hash, atomically install and reload.
tools/tvssh.sh 'cd /buffer/BUNDLE &&
  ./atomic-install-module.sh mod_ui_vendor.candidate.so modules/mod_ui_vendor.so &&
  ./oa-client /tmp/openaurora.sock "reload ui_vendor" &&
  ./oa-client /tmp/openaurora.sock "status ui_vendor"'
```

The helper requires regular `.so` paths, copies to a unique temporary beside
the target, verifies SHA256, renames, then verifies the installed hash and
changed inode. `make check-atomic-module` covers the host contract; the helper
also passed a disposable `/tmp` test with the TV shell. Atomic file replacement
does not make `oa_module_reload` transactional or provide rollback. The helper
does not rewrite `manifest.sha256`; rebuild/restage a changed candidate before a
later manifest-checked bundle start. Evidence:
[RELOAD-MAPPED-DSO-2026-11-30](../../artifacts/reports/RELOAD-MAPPED-DSO-2026-11-30.md).

## REA (optional second-opinion layer)

`tools/re/rea.sh` is the maintained wrapper for `rea-agents@6.9.0` (MIT). It
bootstraps the pinned package under `artifacts/workbench/rea` (gitignored) on
first use, analyzes hashed copies under `/tmp/opencode/rea-targets`, and sets
`REA_OBJDUMP_COMMAND` to the ARM cross objdump. It never runs `rea setup`,
opens a canonical `ghidra_*` project, writes the repo, or contacts the TV.

Prerequisites on this host: Node 26.13.0, Ghidra 12.2 at `/opt/ghidra`
(REA reports the 12.x >=12.1 compatible line), and the ARM cross toolchain.

```sh
tools/re/rea.sh help
tools/re/rea.sh doctor
tools/re/rea.sh kernel artifacts/workbench/rootfs/vendor2/modules/ntkdriver_nondovi.ko
tools/re/rea.sh function artifacts/workbench/rootfs/vendor/com.nvt.idtv/aurora.elf 0x0102fce0
tools/re/rea.sh objdump artifacts/workbench/rootfs/vendor2/modules/ntkdriver_nondovi.ko _CEC_TX_Data
tools/re/rea.sh raw <rea args...>
```

`doctor` exits nonzero because Hopper is absent; the Ghidra checks are the
relevant ones. `function` starts Ghidra 12.2 and the first import of a large
binary can take minutes; `REA_GHIDRA_STARTUP_TIMEOUT_MS` defaults to 900000.
`objdump` requires the ARM cross-binutils; the host objdump cannot decode
ELF32/ARM. `raw` bypasses the copy and should only be used with a copy path.
Override `REA_PREFIX`, `REA_TARGETS`, `REA_VERSION` or `REA_OBJDUMP_COMMAND`
when needed; do not change the pin casually.

Pilot result: the kernel-module inspector matched `readelf` offsets/sizes for
`.init.text`, `.exit.text`, `.gnu.linkonce.this_module` and `__ksymtab*`, and
reported the absent `__versions` section/signature trailer. The Ghidra provider
recovered `NovoCECController::handleCECMessage` at `0x0102fce0`; its pseudocode
led to the 0x82/0x9D branches, but the 0x9D control flow needed the exact
instruction check (0x9D does not clear the active source). The ARM objdump
provider matched the Ghidra instruction sequence for `_CEC_TX_Data`.

Use REA for quick dossiers and second opinions, not as the source of truth: it
imports its own Ghidra copy and does not reuse the canonical `ghidra_*` projects
or saved names. Keep all analysis on copies, do not use its runtime/debugger
providers on the TV or vendor binaries, and verify any lead in our
Ghidra/objdump workflow before recording it.

## ABI and address traps

- **Instructions win.** Saved Ghidra signatures are metadata; verify argument
  registers, return conventions, hidden struct-return pointers, signedness and
  Thumb/ARM state at the call site.
- `BLX` to an even PLT slot enters ARM state; a Thumb trampoline there is
  wrong. Check `CPSR`/instruction encoding.
- External relocation placeholders are not resolved call targets.
- `.init.text` offsets differ from `.text`; never reuse a `.text` address.
- Vendor functions frequently return `void`; a zero/success return does not
  prove the hardware effect.
- The kernel's jiffies/HZ and the load average are not CPU percentages; see
  [PQ-MPFW-TASK](../../artifacts/reports/PQ-MPFW-TASK-2026-11-09.md).

## Recording evidence

A report should state: exact source path and MD5, exact function/address,
whether the evidence is decompile/instruction/on-TV/host/qemu, the failure
branches and ignored returns, and what remains unproven. Raw decompiles live
under `artifacts/analysis/<topic>/`; dated interpretations live under
`artifacts/reports/` and are indexed in
[artifacts/reports/README.md](../../artifacts/reports/README.md). Update
[FINDINGS](../../FINDINGS.md) when a later result corrects an earlier claim.
