# Kernel analysis modules (oa-peekpoke, oa-scan, oa-trace, oa-drmmaster,
# oa-dummap, oa-viu, oa-mem)

General-purpose, parameterized loadable modules for on-TV memory
inspection and poking, replacing the one-off probe modules used during
FR2IP/display bring-up. They load with the vendor loader (see the
`__this_module` patch below) and are driven purely by module
parameters — no recompilation per experiment.

- `oa-drmmaster` — DRM master detach experiments (mode 1 only; see
  SOURCE-LATCH-2026-12-15 — it cannot clear a live master, kept as a
  harmless no-op belt-and-braces in takeover).
- `oa-dummap` — `/dev/oa-dummap`: mmap a physical range (offset = phys
  pfn, write-combine) and resolve a dumb GEM handle to phys via
  `OA_DUMMAP_IOC_PHYS` (uapi in `include/openaurora/oa_dummap_uapi.h`).
  Load/unload and valid-handle `PHYS`/phys-mmap verified on-TV
  2026-12-15 (see Known issues for the vendor DRM ABI).
- `oa-viu` — `/dev/oa-viu`: kernel-side VIU/DP owner; resolves nondovi
  entry points and exposes connect-info snapshot/write plus direct
  `NDP_ExtSrc_ChangeInput` / `NDP_VIDEO_SET_DP_SOURCE` calls (uapi in
  `include/openaurora/oa_viu_uapi.h`, userspace driver `oa-viuctl`).
  Also carries the OA_VIU_IOC_CALL direct-call table (fn 0..19:
  SetTestPattern/SetVID/OpenFr2ip/DRM_Open/GetTestPatternID/
  IsAvailable/VIU init+done/GetSrcType/BuildModeByRes/VidSetting
  read+write/GetSrcInterface/FindMode/ConfigMode(+HDMI)/SyncInfo2/
  ModeParam/PanelDE/MaxDeiFbSize) used by mod_source's cold-boot
  HDMI bring-up.
  Load/unload + read-only probes verified on-TV 2026-12-15.
- `oa-mem` — `/dev/oa-mem`: loadable `/dev/kmem` equivalent (streaming
  read/write/lseek; the vendor kernel has no `/dev/kmem` and is signed).
  Per-open amode via `OA_MEM_IOC_PARAMS` (uapi in
  `include/openaurora/oa_mem_uapi.h`): 0 = phys via ioremap, 1 = phys
  via direct map (VA = offset + delta), 2 = raw kernel VA. Root-only
  (0600). Load/unload + all-mode probes verified on-TV 2026-12-16
  (see Known issues for the vendor VFS ppos quirk it works around).
- `oa-dispinit/`, `oa-kret/` — legacy one-off in-tree experiments.
  **Not** built by `build-modules.sh`; their in-tree `.ko` files are
  stale/unpatched. Do not load them.

- `oa-peekpoke` — read/write/fill/copy/printk-dump of u32 words.
  Addressing modes: phys via `ioremap` (MMIO/fb carveout), phys via
  direct map (VA = phys + `delta`, system RAM), or raw kernel VA.
- `oa-scan` — density scan over a phys/VA range; prints coalesced
  ranges of 4KB blocks with >`thresh` matching words. Masks:
  nonzero, alpha==FF, alpha==FF & word!=0xFFFFFFFF (opaque pixels vs
  `0xFFFFFFFF` slab poison), alpha==00, word==`value`.
- `oa-trace` — display-path tracer: poll-diff of SYS/KER ctx +
  MPEG2BE registers, and kprobes on `MPEG2IP_SetFBAddr` /
  `KER_FR2IP_DRM_SET_DP_SOURCE` logging submitted frame buffers.
  Kprobe modes need `CONFIG_KPROBES=y` in the build tree
  (`make modules_prepare` after flipping) — the vendor kernel
  exports `register_kprobe`/`kallsyms_lookup_name`.
- `fbphys` — userspace helper printing a framebuffer's
  phys/len/stride/id (for feeding `oa-peekpoke` a dynamic fb address).

## Build (exact recipe — do not improvise)

The vendor loader/kernel hard-code the stock `struct module` layout:
`.gnu.linkonce.this_module` section size **0x200**, `mod->init` at
**+0xe8**, `mod->exit` at **+0x1e8** (verified against stock modules
e.g. `ntkndphdmi.ko`). A generic 4.9.118 build emits init/exit
relocations at +0xdc/+0x1c4. `patch_this_module.py` rewrites exactly
those two ABS32 relocations to the vendor offsets (and zeroes/rewrites
the module name at +12); it also **aborts if the section is not
0x200**. The patch is necessary but not sufficient — the build tree
must already produce the 0x200 layout (see traps below).

Toolchain: Bootlin `armv7-eabihf--glibc--stable` (GCC 5.4) is
known-good; the workbench GCC 10.2 also works. Always build with
`HOSTCC="gcc -fcommon"`.

```sh
KT=/path/to/linux-4.9.118          # prepared tree (see config below)
CROSS=/path/to/arm-buildroot-linux-gnueabihf-

# 1. Config: vendor vermagic + historical header layout.
#    vermagic must be: 4.9.118+ SMP preempt mod_unload ARMv7
#    (PREEMPT=y, LOCALVERSION="+", FTRACE=y, JUMP_LABEL=y,
#    ARM_PATCH_PHYS_VIRT=n — remove `select ARM_PATCH_PHYS_VIRT` from
#    ARCH_MULTIPLATFORM in the tree copy, MODVERSIONS=n).
#    Then disable the layout-inflating options:
scripts/config --disable DEBUG_SPINLOCK --disable KPROBE_EVENT \
               --disable TRACEPOINTS --disable EVENT_TRACING \
               --disable TRACING
make -C "$KT" ARCH=arm CROSS_COMPILE="$CROSS" HOSTCC="gcc -fcommon" \
    olddefconfig modules_prepare

# 2. TRAP: `make olddefconfig` re-enables CONFIG_KALLSYMS=y because
#    CONFIG_KPROBES=y (needed by oa-trace) selects it. With KALLSYMS
#    in the generated headers the modules load but a full
#    /proc/kallsyms scan oopses in module kallsyms iteration.
#    The tested recipe therefore strips KALLSYMS from the *generated*
#    headers after modules_prepare (modules resolve
#    kallsyms_lookup_name at runtime; they must not compile it in):
python3 - <<'EOF'
import re
for path, pat in [
    ("include/generated/autoconf.h", r"^#define CONFIG_KALLSYMS.*\n?"),
    ("include/config/auto.conf",    r"^CONFIG_KALLSYMS.*\n?"),
]:
    s = open(path).read()
    open(path, "w").write(re.sub(pat, "", s, flags=re.M))
EOF
# Verify: no CONFIG_KALLSYMS/TRACEPOINTS/EVENT_TRACING/TRACING/
# DEBUG_SPINLOCK in autoconf.h; CONFIG_KPROBES still present.
grep -E "CONFIG_KALLSYMS|CONFIG_TRACEPOINTS|CONFIG_EVENT_TRACING|CONFIG_DEBUG_SPINLOCK" \
    "$KT/include/generated/autoconf.h"   # expect no hits
grep -E "^#define CONFIG_KPROBES" "$KT/include/generated/autoconf.h"

# 3. Build all modules + patch (copies oa_*_uapi.h into each build):
sh tools/boot/kernel/build-modules.sh "$KT" "$CROSS"
# -> tools/boot/kernel/out/{oa-peekpoke,oa-scan,oa-trace,oa-drmmaster,
#                             oa-dummap,oa-viu,oa-mem}.ko
# Expected patch log per module: init 0xdc->0xe8, cleanup 0x1c4->0x1e8.
```

External-module (`M=`) builds do **not** regenerate
`include/generated/autoconf.h`/`include/config/auto.conf` — after any
`.config` change you must run step 1's `olddefconfig modules_prepare`
yourself, or you silently build against stale headers. (This exact
mistake produced 0x240 modules on 2026-12-15: KPROBE_EVENT default-y
pulls TRACING → TRACEPOINTS + EVENT_TRACING → `struct module` 0x240.)

### Verification gate (must pass before any TV load)

Compare against a stock module (e.g.
`artifacts/workbench/rootfs/root/lib/modules/ntkndphdmi.ko`):

```sh
ARM=.../arm-none-linux-gnueabihf-
for f in tools/boot/kernel/out/oa-viu.ko tools/boot/kernel/out/oa-dummap.ko; do
  $ARM-readelf -SW "$f" | grep gnu.linkonce.this_module
  # expect: .gnu.linkonce.this_module ... 000200
  $ARM-readelf -rW "$f" | grep -A2 'rel.gnu.linkonce.this_module'
  # expect: 000000e8 init_module / 000001e8 cleanup_module
  $ARM-readelf -SW "$f" | grep __versions   # expect: (no output)
  modinfo "$f" | grep vermagic
  # expect: vermagic: 4.9.118+ SMP preempt mod_unload ARMv7
done
```

If the section is still `0x240` (or the patch gate aborts), stop:
the generated headers are wrong — redo steps 1–2 and check the
`autoconf.h` greps. Do not hex-edit the section size down to 0x200;
that truncates fields without un-shifting them.

### Troubleshooting

| Symptom | Cause |
|---|---|
| `patch_this_module` aborts "size 0x240 != 0x200" | KPROBE_EVENT/TRACING/TRACEPOINTS/EVENT_TRACING on in headers (step 1–2) |
| insmod NULL-deref, loader wedged until reboot | patch not applied (init read at vendor +0xe8 holds 0) |
| Loads, but full `/proc/kallsyms` scan oopses in `mod_find_symname`/`strlcpy` | KALLSYMS=y compiled into headers (step 2 strip missed); core-symbol `grep -m1` can still appear to work — always full-scan test offline reasoning aside, just rebuild per recipe |
| `insmod` segfaults the loader process | initcall faulted (e.g. bad module params reading unmapped VA in oa-peekpoke amode=2) — module may stay `Loading`; check `dmesg`, ids/pids, and unload state before continuing |

## On-TV load/unload test (owner-authorized windows only)

Never reboot or take over the set for a module test. Stage to
`/buffer/oa-ktest/` (never `/tmp` — 36 MB tmpfs; never exec from the
USB stick), verify md5 in a separate connection, then per module:
`insmod` (rc=0, `Live` in lsmod), read-only probes only, `rmmod`
(rc=0, device node gone, exit printk in dmesg), `dmesg | grep -c Oops`
unchanged (0), `pidof aurora.elf` unchanged, uptime monotonic.
Remove staging afterwards. Kernel module names in `/proc/modules` use
underscores (`oa_peekpoke`, `oa_scan`, `oa_trace`, `oa_drmmaster`,
`oa_dummap`, `oa_viu`), even though the `.ko` filenames use hyphens.

Verified clean 2026-12-15 for all six built modules together
(layout gate: 0x200 section, init@e8/cleanup@1e8, exact vermagic, no
`__versions`; md5s below):

| module | safe load/check | rmmod |
|---|---|---|
| oa-peekpoke | mode=1 amode=1 delta=0x7d800000 addr=0x30000000 count=4; r0=65519 | rc=0 |
| oa-scan | amode=1 base=0x30000000 delta=0x7d800000 bytes=0x1000 mask=0 thresh=1; dense 30000000-30001000 | rc=0 |
| oa-trace | mode=0 interval_ms=50 max_samples=1; poll done after 1 sample | rc=0, exit samples=1 |
| oa-drmmaster | mode=0 report; ndp-drm.0 drvdata read, master(+0x2c)=NULL | rc=0 |
| oa-dummap | load + `/dev/oa-dummap`; probe: 32x32 CREATE_DUMB handle=1 -> PHYS phys=2c0a0000, mmap 0 mismatches, non-DRM fd EINVAL, bad handle ENOENT, DESTROY_DUMB | rc=0, dev gone |
| oa-viu | load + `/dev/oa-viu`; oa-viuctl info/conn/desc 0 read-only | rc=0, dev gone |
| oa-mem | load + `/dev/oa-mem`; direct RAM re-read equal, write-back-same ok, ioremap MMIO (EHCI caps) read, raw-VA `_text` read (2026-12-16, final build below) | rc=0, dev gone |

All six: insmod rc=0 (`Live` in `/proc/modules`), zero oopses, Aurora
PIDs 2222/1773 and priv 1666 unchanged, uptime unbroken, staging
removed. MD5s: `oa-peekpoke` `b9a5db1ef72aeb9e2987706198662c7f`,
`oa-scan` `6794420401af4acd99981a93d8296e29`, `oa-trace`
`682eb01da5a69d4bf9ca5300c36d99ae`, `oa-drmmaster`
`8bc0345a7f3c68efce20ae743e6a5667`, `oa-dummap`
`7f356f0e7354144fb020cbcb49fa0872`, `oa-viu`
`4d426e708c9cc41e264e281940fcebaa`. `oa-mem` verified separately
2026-12-16 (md5 `9dabdf188a39e131e8c3fcc2f816733c`, same layout gate;
the final build added no oops — five bring-up faults preceded it, see
Known issues).

Known issues (do not rediscover the hard way):

- **Vendor VFS `ppos` ignores `llseek` f_pos for chardev reads**
  (found via `oa-mem` bring-up 2026-12-16): `llseek` reports success
  and `SEEK_CUR` confirms the new `filp->f_pos`, yet the `read` fop
  receives a `ppos` that starts at 0 and only advances by bytes read.
  Modules needing file-position semantics must track position in
  their own per-open state (oa-mem: `ctx->pos`, mirrored to `*ppos`).
- **`oa-mem` amode 0 (ioremap) rejects RAM** with `-ENOMEM` on this
  kernel — use amode 1 (direct map, delta = VA−phys, e.g. `0x7d800000`
  for phys `0x30000000`) for RAM and amode 0 for MMIO/fb carveouts,
  same split as `oa-peekpoke`.

- **Vendor DRM ABI for `oa-dummap` (verified 2026-12-15):**
  `drm_gem_object_lookup` takes `struct drm_file *filp`, **not**
  `struct drm_device *` (ker0 `0x8040f170`: locks `filp->table_lock`
  at +0x44, looks up `filp->object_idr` at +0x1c). The vendor
  `struct file` differs from this build tree (vendor
  `CONFIG_DEBUG_SPINLOCK=y`): `private_data` is at +0xb4 (`drm_open`
  `0x8040dea0` stores it, `drm_read` `0x8040e19c` reads it),
  `drm_file->filp` at +0x54 (`0x8040dea4`), `file->f_op` at +0x14,
  and `file_operations.open` at +0x30 (`ndp_drm_driver_fops+0x30 ->
  drm_open`). `oa-dummap` validates `fops->open == drm_open` and
  `private_data->filp == f` before lookup; a non-DRM fd returns
  `-EINVAL`. Passing a guessed `drm_device*` watchdog-reset the set
  on 2026-12-15 — do not infer the lookup argument from the generic
  4.9 source signature alone.
- A full `/proc/kallsyms` scan while `oa-viu` is loaded segfaulted the
  grep process (kernel oops in module kallsyms iteration) in both the
  KALLSYMS=y and historical-header builds; scans after `rmmod` are
  clean. Avoid full kallsyms scans while custom modules are loaded.
- `oa-viu` init order matters: `mutex_init(&viu_lock)` must run
  BEFORE `resolve_all()`. With the compat build headers its writes
  land past the lock on the following bss variables, silently
  corrupting the first resolved CALL pointers (observed live
  2026-12-16: PLAT_VIU_SetTestPattern/OpenFr2ip resolved correctly,
  then read back as &viu_lock-relative values and faulted on call).
  The CALL ioctl (fn 0..19 in `oa_viu_uapi.h`) deliberately does not
  hold `viu_lock` across vendor calls: a faulting entry (e.g.
  PLAT_VIU_SetTestPattern at cold state) kills only the caller
  instead of wedging every later ioctl behind a dead lock owner.

## Use

```
# dump MPEG2BE registers (dev0 block, phys 0xfc100000)
insmod oa-peekpoke.ko mode=0 amode=0 addr=0xfc100000 count=64
dmesg | grep oa-peek

# zero fb0 (dynamic phys from fbphys)
P=$(./fbphys /dev/fb0 | awk '{print $1}'); L=$(./fbphys /dev/fb0 | awk '{print $2}')
insmod oa-peekpoke.ko mode=3 amode=0 addr=0x$P count=$((L/4)) value=0
rmmod oa-peekpoke

# scan the display carveout for nonzero blocks
insmod oa-scan.ko amode=0 base=0x34400000 bytes=0x2f10000 mask=0 thresh=1
dmesg | grep oa-scan

# read one word of system RAM via the direct map
insmod oa-peekpoke.ko mode=1 amode=1 delta=0x7d800000 addr=0x30000000 count=4
cat /sys/module/oa-peekpoke/parameters/r0
```

Direct-map delta on this TV: kernel text VA `0x80008000` <-> phys
`0x02808000` (see `/proc/iomem` Kernel code), delta `0x7D800000`,
MEMORY banks `0x02800000-0x30ffffff` and `0x80000000+`. `ioremap` of
System RAM fails (ARM refuses); use amode 1 there. Display carveout
phys `0x34400000-0x37000000` (fb0/fb1/fb2) is reserved memory and
ioremap-able (amode 0).

## Safety

`oa-peekpoke` writes arbitrary memory (modes 2-4) and `oa-scan`
amode 2 reads raw VA ranges. A wrong address can panic the kernel or
blank/wedge the display — reboot recovers runtime state (MMIO/RAM),
and the USB restore stick covers persistent damage. These modules
are root-only tools; ship them in the acceptance bundle for takeover
fb-wipes, not as a general interface.
