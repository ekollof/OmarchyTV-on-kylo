# Kernel analysis modules (oa-peekpoke, oa-scan, oa-trace)

General-purpose, parameterized loadable modules for on-TV memory
inspection and poking, replacing the one-off probe modules used during
FR2IP/display bring-up. They load with the vendor loader (see the
`__this_module` patch below) and are driven purely by module
parameters — no recompilation per experiment.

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

## Build

Requires a linux-4.9.118 tree configured to match the vendor kernel
exactly where the loader cares:

- vermagic `4.9.118+ SMP preempt mod_unload ARMv7 `
  (PREEMPT=y, LOCALVERSION="+", PLTS=y, FTRACE=y, JUMP_LABEL=y,
  PATCH_PHYS_VIRT=n — remove `select ARM_PATCH_PHYS_VIRT` from
  ARCH_MULTIPLATFORM in the tree copy, MODVERSIONS=n)
- `struct module` size 0x200 (trim trailing-field configs:
  TRACEPOINTS/EVENT_TRACING/KALLSYMS off as needed). Note `CONFIG_KPROBES=y`
  (needed by oa-trace) selects `KALLSYMS=y`; also explicitly disable
  `CONFIG_KPROBE_EVENT` (default y with KPROBES; selects TRACING -> enables
  TRACEPOINTS + EVENT_TRACING and inflates `struct module` to 0x240). After
  fixing `.config` you MUST regenerate `include/generated/autoconf.h` and
  `include/config/auto.conf`:
  `make ARCH=arm CROSS_COMPILE=... HOSTCC="gcc -fcommon" olddefconfig modules_prepare`
  (external-module builds reuse stale headers otherwise). The
  `patch_this_module.py` gate rejects any `.ko` whose this_module section is
  not 0x200.

Toolchain: Bootlin `armv7-eabihf--glibc--stable` (GCC 5.4) is
known-good; the workbench GCC 10.2 also works after the patch below.

```
sh tools/boot/kernel/build-modules.sh /path/to/linux-4.9.118 \
    /path/to/arm-buildroot-linux-gnueabihf-
# -> tools/boot/kernel/out/oa-peekpoke.ko, oa-scan.ko
```

`build-modules.sh` runs `patch_this_module.py` on each `.ko`: the
vendor loader reads `mod->init` at `__this_module+0xe8` and
`mod->exit` at `+0x1e8`, while a generic build emits relocations for
`+0xdc/+0x1c4`. Unpatched modules NULL-deref in `load_module` and
wedge `module_mutex` until reboot (one loaded module crashes the
loader permanently for that boot). The patch rewrites exactly those
two ABS32 relocations; section size (0x200) and name already match.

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
