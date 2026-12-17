# Signed boot: chain map and options (investigation only)

Status: current
Last verified: 2026-12-17
Evidence class: firmware (uboot.bin, ker0_img.bin, aurora.elf
symbols/strings) + on-TV read-only queries (dmesg, sysfs, DT)
+ prior OTA report. No TV state changed.

Question (owner): given kernel access (unsigned modules,
oa-mem physmem), can we do something about the signed boot?
Short answer: for the replacement-OS goal, nothing is
needed — persistence already flows through the unsigned
apdat0 volume and the kernel accepts unsigned modules.
Defeating the chain itself (custom kernel/bootloader
persistence) is blocked by TEE-verified RSA signatures and
an encrypted hash table; no signing key exists on the
device. Details and residual soft spots below.

## The chain as evidenced

1. **BootROM → xboot → U-Boot 2016.07** ("nt7" uImage,
   784816 B, header+data CRC only in the uImage wrapper).
   xboot is versioned (vendor/xboot_ver.txt 0001–0032);
   U-Boot contains secure-boot command support
   ("Secure boot command not specified"), SHA256 image
   checks, TPS/vhash handling and the USB auto-update
   script path (`kylo_usb_update.scr`, `fatload` +
   `ubi write` — our bootstrap channel).
2. **TPS/vhash (U-Boot and kernel):** per-image SHA-256
   ("vhash") stored in a TPS table whose VTBL is encrypted
   with a master key ("Fail to decrypt vtbl by master
   key", `test_aes_enc/dec master key` debug hooks).
   Primary copy in NAND ("nand_tps_read/write"); backup
   to SPI (`nvt_vhash_backup_to_spi`, kernel
   `nvt_vhash_restore_data`). Kernel re-verifies at boot:
   dmesg shows `VHASH: Quick check pass!` then
   `nvt_vhash_check` for xboot, uboot, secos, ker0, ker1,
   fs0, stbc (`get_signature_*` → SCM/TEE calls).
3. **UBI volume signatures:** `nvt_sign` volume (253,952 B)
   opens with 3 × 256-byte RSA-2048 signatures, one per
   volume (fs0/ap0/ap1). Kernel verifies via TEE
   (`get_signature_ubi` → "UBI Security … Verify OK!",
   failure path is shutdown per OTA-2026-10-30 §9).
4. **secos** (secure OS image at 0x6c0000) is encrypted;
   header plaintext, deflate payload encrypted.
5. **Kernel modules are NOT signature-enforced:**
   `/sys/module/module/parameters/sig_enforce = N`
   (verified on-TV). Our unsigned `.ko` modules
   (oa-mem, oa-viu, …) load freely; taint = 4097
   (OOT module). No lockdown sysfs on this 4.9 kernel.
6. **No private signing key on the device:**
   aurora.elf PEM blocks are PolarSSL test artefacts whose
   moduli do not match the OTA slots (OTA report §8–9);
   `ota_keys.bin` is OpenPGP *public* keys only; the one
   "BEGIN RSA PRIVATE KEY" hit in ker0_img.bin is an
   mbedTLS format-string table (adjacent END/PUBLIC
   literals), not key material. Vendor private key is
   off-device (signing service / HSM).
7. **apdat0 (/conf) is unsigned by design** — the existing
   hook, gate and bundle deployment live there. This is
   the vendor-intended service/recovery surface together
   with the USB U-Boot script path, both already in use.

## Options assessment

- **Replace fs0/ap0/ap1 or kernel/U-Boot/xboot images:**
  blocked at three independent layers (U-Boot TPS vhash,
  kernel vhash re-check, TEE RSA volume signatures).
  Updating hashes requires the VTBL master key (OTP-bound;
  "test_aes_enc master key" is a debug command, presence
  in U-Boot CLI does not imply usable from Linux). The
  SPI vhash backup is a possible soft spot worth a
  *read-only* map first (where, in what format, who
  restores when), but U-Boot reads NAND TPS before the
  kernel restore path runs, so tampering likely still
  fails at U-Boot. Brick risk if wrong; USB recovery
  remains available only while U-Boot itself is intact.
- **Verifier exploit:** U-Boot 2016.07 is old; no specific
  exploitable path was verified in this pass, and the
  kernel+TEE re-verification (layer 2/3) would still need
  bypassing even with a U-Boot-stage foothold. Speculative.
- **Runtime dominance (already achieved):** unsigned
  modules + oa-mem physmem RW give complete in-boot
  control (patch kernel text, interpose TEE calls,
  replace drivers) with zero boot-chain interaction.
  Persistence is already solved via apdat0.
- **USB recovery script:** arbitrary U-Boot commands from
  FAT (ubi/nand writes) at every boot with physical
  access — powerful for repair, but anything written to
  signed volumes still faces layers 2–3 at next boot.

## Addendum: kexec (checked same day)

`kexec` would sidestep U-Boot/TPS entirely (load a kernel
from the running kernel), so its availability matters.
It is **not compiled in**: `/proc/kallsyms` shows
`sys_kexec_load`, `sys_kexec_file_load` and
`compat_sys_kexec_load` all W (weak) at the exact address
of `sys_ni_syscall` (0x800494b4) — the `cond_syscall`
ENOSYS stubs. No `machine_kexec`/`kimage_*` symbols, no
`/proc/sys/kernel/kexec_load_disabled` sysctl (registered
only with CONFIG_KEXEC), no crashkernel region in
/proc/iomem, no kexec binary/applet on the set, and no
IKCONFIG in ker0_img.bin to extract a config from.
Patching the stub via oa-mem cannot conjure the missing
kexec machinery. Building a replacement kernel is not
viable (vendor 4.9 tree for the NT72668 SoC — panel,
HDMI RX, scaler, audio drivers — is not available).
kexec is therefore a dead end for signed-boot purposes;
the apdat0 + unsigned-module + physmem runtime path
remains the whole story.

## Recommendation

Leave the signed chain intact (also standing owner
constraint: never patch signed fs0/ap0/ap1, kernel,
xboot, U-Boot, SPI boot areas). The unsigned-apdat0 +
sig_enforce=N combination already provides everything
the replacement needs. If custom-kernel persistence ever
becomes a goal (it is not required by the current
architecture), the first step would be a read-only map
of TPS/VTBL storage locations (NAND TPS area + SPI
backup offset/format) — not attempted here.

## Artefacts

Host: artifacts/workbench/{uboot.bin, uboot-code.bin,
ker0_img.bin, ota_keys.bin}, rootfs extracts
(img-…-vol-nvt_sign.ubifs, vendor/xboot_ver.txt).
Prior art: OTA-2026-10-30 §8–9 (PEM audit, nvt_sign,
TPS vhash, secos), UPSTREAM-ISSUE (apdat0/rooting chain).
