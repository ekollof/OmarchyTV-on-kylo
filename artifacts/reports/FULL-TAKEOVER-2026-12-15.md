# Full-set takeover preparation — 2026-12-15

Status: current
Last verified: 2026-12-15
Supersedes: none
Evidence class: firmware (vendor wire/string contracts) + host tests +
qemu jail harness + on-TV (runtime takeover left running 2026-12-15;
cold boot not armed). The “no TV contact” sentence below is the
offline-prep record and is superseded for TV state by
[On-TV runtime takeover](#on-tv-runtime-takeover).

## Scope and owner constraints

Prepare the complete stock-process replacement offline as requested:
no stock appmgr, watchdogs, Omi, dialserver, privserver, keepalive or other
vendor processes in the takeover; our own brokers/infrastructure including
DIAL servers and IR/remote handling; the native Omarchy UI must still change
sources and channels through the existing kernel/service path. Owner follow-up
requires keeping networking/WiFi and telnet/SSH access reachable.

The paragraphs above describe the offline preparation. The set was later
started from this bundle; see [On-TV runtime takeover](#on-tv-runtime-takeover).

## Implemented replacement set

### DIAL server — `oa-dial`

`openaurora/tools/boot/oa-dial.c` replaces vendor
`com.nvt.dial/com.nvt.dialserver`:

- HTTP `:56790/dd.xml` (DIAL device/service description + `Application-URL:
  http://<ip>:56789/apps/`) and HTTP `:56789/apps/<name>` POST handling
  (`<remote><key code='...'/></remote>`, `<command>tvstate</command>`,
  `<browserseturl>`, `<launch>`).
- SSDP UDP `:1900` M-SEARCH replies with LOCATION `:56790/dd.xml` for
  `urn:dial-multiscreen-org:service:dial:1`, device DIAL URN and `ssdp:all`.
- Virtual RC codes are resolved from the shipped
  `/vendor/vk_keymapping_db.xml` joined with the recovered chassis RC map
  (`artifacts/protocol/ir-keymap-2026-10-30.csv`, `IR-KEYMAP-2026-10-30`):
  e.g. Menu 1048->48, Select 1053->53, Aux 1056->56, ProgramUp/Down
  1032/1033->32/33, arrows 1019..1022->19..22, Exit 1010->10, digits
  1000..1009->0..9, Netflix 1064->39.
- Each virtual key is injected into our own UI through
  `emit-key <rc>` press then release on `/tmp/openaurora.sock`, so UI
  press/release semantics (including OK activation on release) match the
  physical remote path. `KeyChannels` (1045) has no populated RC48 key and
  maps to project key `0xF1` which opens the Omarchy channel list screen.
- `browserseturl` is accepted/logged without fetching a page (native shell
  has no vendor browser); `tvstate` is accepted; launch does not spawn stock
  appmgr apps. These deviations are deliberate and recorded below.

### PRIVSERVER/BWL service — `oa-bwl` in `oa-nambroker`

`openaurora/tools/boot/oa-bwl.{c,h}` and the `--bwl-path` dispatch in
`oa-nambroker.c` implement the PRIVSERVER NAM endpoint used by
`common/network_bwl.c` and stock Aurora `CNPCPrivCtrlClient`:

- Wire layouts match client expectations for `0x15 BrcmInit` (CString, Int32
  status, Int32 handle), `0x16 BwlUp`, `0x21 BwlDown`, `0x20 BwlIsUp`,
  `0x1c BwlScan`, `0x1d BwlGetApNum`, `0x1e BwlGetScanResults` (Int32 count,
  Int32 status, 196-byte records with RSSI at +0, SSID at +121, BSSID at
  +160), `0x22 GetLinkStatus`, `0x2b GetConnectedInfo`, `0x2a GetCredential`,
  `0x23 GetSupAuthStatus`, `0x1f Disconnect`, `0x27 IsPresent`, `0x2f
  WpsStart`, `0x25/0x26 WpsConnectByPb/Pin`, `0x2c WpsInit`, `0x24 WpsAbort`,
  `0x2d ConnectAp`, `0x2e SetAp`.
- Real mode keeps the existing kernel WiFi interface untouched: presence
  via `/sys/class/net/<eth1|wlan0>`, up/down/status via `SIOCGIFFLAGS`, scan
  through WEXT `SIOCSIWSCAN`/`SIOCGIWSCAN` decoded into the vendor records.
  No competing supplicant is spawned and the driver/association is not
  torn down, preserving existing networking/WiFi access. Hardware WPA
  connect/WPS and credentials are not guessed: real mode returns a failure
  status rather than pretending success (stock MTK helper path/hardware
  acceptance remains open). `--bwl-test` is explicit test scaffolding only.

### Own access/network/privacy keepalive — `oa-keepalive.sh`

`openaurora/tools/boot/oa-keepalive.sh` replaces
`/conf/remotelf/keepalive.sh` in the bundle:

- Keeps SSH (dropbear :22) and telnet (:2323) listeners alive, repairs the
  root home bind and authorized_keys, binds the privacy hosts file, enforces
  the Samba ACR/CID iptables reject, applies privacy settings through the
  shipped sqlite3, and brings eth0 up / renews DHCP without starting a second
  udhcpc. It never unloads or reconfigures the WiFi driver/interface.
- Runs as one locked daemon with `--once` for boot preflight.

### Watchdog/supervisor and full-kill takeover

- `oa-supervise` gained `--no-fallback`: a failed takeover never execs stock
  aurora; on child failure or a present safe gate it reports the refusal and
  exits non-zero. `takeover-full.sh start` uses `--no-fallback`.
- `takeover-full.sh` starts our `oa-wdtfeed` feeder when `/proc/nvtstbcipc`
  exists (and passes `--wdt-keep`), otherwise keeps the verified `wdtctl
  disable` path. Restore writes the feeder stop file.
- Full-kill list in `takeover-full.sh`: `aurora.elf`, `omi_worker`,
  `com.nvt.appmgr`, `run.sh`/`run_aurora.sh`, `privserver`,
  `com.nvt.dialserver`, `keepalive.sh`, `bsa_server`, `cidclient*.sh`,
  `load_ta.sh` and `nand_tps_daemon`, with repeated TERM/KILL and a
  `/proc` survivor check. Explicit keep list (owner access/network
  constraint): `init`, kernel threads, `dropbear`, `telnetd`, `udhcpc`, and
  `wpa_supplicant`/`wpa_cli` if present.
- `start` unlinks and rebinds NAM plus PRIVSERVER/BWL sockets in
  `oa-nambroker`, starts `oa-dial` (`--sock /tmp/openaurora.sock`) and
  `oa-keepalive.sh` with pidfiles/logs on `/buffer`, then starts the
  supervisor with `--no-fallback` (own feeder when available) and
  `openaurora.conf`. Status reports own service liveness, BWL socket, stock
  survivors and loaded `oa_*` modules; restore stops own DIAL/keepalive,
  broker, feeder and supervisor and reboots into stock.
- Bundle build (`full-replacement-bundle`/native target), manifest,
  `check-staged-bundle.sh` and `oa-keepalive.sh` permissions include the new
  files. `openaurora-native.conf` now autoloads `network`/`bluetooth`, makes
  `ui.skin = omarchy` explicit and enables `source.enable = 1` for the UI
  source/channel path; other fallback profiles remain unchanged. The native
  boot hook skips the stock dialserver and prefers the bundle keepalive when
  native mode is selected.

### UI source/channel and remote handling

- `mod_ir` + `oa-ir-blast` remain the physical remote path (BLAST `/dev/video28`
  or explicit UART); `oa-dial` feeds the same RC key IDs into the control
  socket. There is one key semantics path for physical IR and DIAL remote.
- `mod_ui_omarchy`:
  - ProgramUp/Down (RC 32/33; DIAL 1032/1033) zaps through the runtime
    `OA_SVC_CHANNELS` snapshot when ingested, else the stored
    `OA_SVC_SERVICE_LIST` sorted by channel_no. Selecting a channel calls
    `OA_SVC_SOURCE.select_type(0)` when an external source is active, then
    `OA_SVC_TUNER.select(handle)` when a tuner service is present.
  - Aux (RC 56; DIAL 1056) opens the Inputs/Sources screen; Select still
    calls `source.select_type(type)` and emits the source action.
  - `KeyChannels` project key `0xF1` opens a Channels screen (9-row window,
    number/name/current marker); Up/Down chooses, OK watches via the same
    source+tuner path, Exit returns home.
  - Home inputs pane shows the selected channel; previous digits 1..5 keep
    their workspace behavior.
- `takeover-full.sh` loads `oa-viu.ko` and `oa-dummap.ko` and runs the
  existing DRM-master closefd/raw-DP-source/VIN path; UI actions use the
  existing `mod_source`/`mod_tuner`/`mod_channels` services rather than a
  stub. On-TV VIU latch/KMS panel acceptance remains open (SOURCE-LATCH).

## Verification (offline)

- `tests/oa_dial_test.py`: ALL OK — dd.xml 200 + Application-URL header,
  real `vk_keymapping_db.xml` mapping for 15 keys plus multi-key ordering,
  unsupported key ack, tvstate/browserseturl/launch 201, bad/empty payload
  400, unknown path 404, GET app info, SSDP M-SEARCH LOCATION, clean SIGTERM.
- `tests/oa_bwl_test.py`: ALL OK — every wire op above, oversized connect
  rejection, clean socket unlink, real no-interface backend returns
  present=0/failure statuses (no fake success).
- QEMU broker stages: host + ARM fake-client BWL wire PASS; vendor
  `libnpc.so` + our `common/network_bwl.c` client against ARM broker returns
  `init rc=0 handle=42`, scan `Office`, present `eth1`, connect/credential,
  disconnect PASS.
- `tests/oa_keepalive_test.sh`: PASS in an isolated fake-root sandbox —
  passwd home bind, authorized_keys 600, hosts bind, Samba iptables insert,
  privacy SQL update, eth0 up/DHCP request, dropbear/telnet spawn; second
  pass with listeners/lease active performs no respawn/DHCP.
- `tests/supervise_boot.sh`: includes `--no-fallback` failure and safe-gate
  cases; never execs stock, no watchdog re-arm on failure.
- `check-ui-skin` PASS (pre-existing external-wake assertion corrected to
  the new transparent-source behavior) and new assertions prove
  source-select/channel service calls (ProgramUp/Down, Aux, KeyChannels
  list + OK). Full host `make check` rc=0.
- `qemu-firmware-harness.py` 15/15 PASS, including the full-set jail stage:
  fake stock fleet plus init/appmgr/omi, real ARM `oa-nambroker`,
  `oa-dial`, own keepalive process; all stock killed (only access/network
  keep list alive), NAM/libnam and BWL/vendor-libnpc probes, DIAL HTTP
  dd.xml + remote POST, dwell re-checks, restore stops own services and
  simulated reboot respawns appmgr/omi. Evidence:
  `artifacts/analysis/qemu-firmware-harness/2026-12-15/` (new/updated logs:
  `broker*.out`, `bwl*.out`, `bwlclient.out`, `takeover-*.log`,
  `omarchy-intro.log`, `sim-display.log`; final UI intro run 25 frames).
- ARM build: acceptance and native bundles rebuilt (37 modules, 92 manifest
  entries); `check-staged-bundle.sh` passes with config `plat.drm_init off,
  source on, audio_amp off`; `oa-dial`/`oa-nambroker`/`oa-supervise` GLIBC
  symbol checks show at most GLIBC_2.17/2.7/2.4, all supported by the TV's
  glibc 2.23.

## On-TV runtime takeover

Owner authorized a runtime start on 2026-12-15 (“full access”, “start the
openaurora stack”). Cold boot and `/conf` were not armed. The bundle under
`/buffer/oa-takeover-20261215/native-replacement` was hash-checked
(`sha256sum -c manifest.sha256`, HASH_OK) and `takeover-full.sh start`
was left running. A later sample the same night, with the Omarchy UI
already on the glass, still showed:

- supervisor PID 11356, `openaurora` PID 11360, `oa-nambroker` 11347,
  `oa-dial` 11351, `oa-keepalive.sh` 11353, `oa-wdtfeed` 9458,
  `oa-ir-blast` 11363, `oa-audio-broker` 11365
- dropbear 1873 and a second dropbear, telnetd 1874, udhcpc 3181 on eth0
  (`70:54:b4:fe:70:c6`, link UP)
- no stock `aurora.elf` / `appmgr` / `privserver` / `dialserver` /
  `bsa_server` / `cidclient` (a `ps` pattern of `aurora` also matches
  `openaurora`; those hits are our binary)
- `wlan0` present, flags without UP, MAC `00:00:00:00:00:00`, no
  `wpa_supplicant`. Ethernet and SSH/telnet were the live path. This
  sample does not prove an association was dropped; it also does not
  show WiFi up
- `oa_viu` Live. `oa_dummap` stayed `Loading` (insmod printed the
  optional-failure warning). It was not rmmod'd and no new module was
  loaded. `oa-wdtfeed` logged `lock: Resource temporarily unavailable`
  and continued; the feeder process was still running

`source-select` is one quoted `oa-client` argument. Unquoted argv is a
separate command and returns EINVAL.

HDMI port select (firmware, then this boot). `ntkndphdmiswitch.ko`
`_ndp_hdmi_switch_vidioc_s_input` @ `0x7ac` handles
`VIDIOC_S_INPUT` `0xc0045627`. Index 1..3 loads `CSWTCH.112`
(`.rodata+0x8c`, words 13, 14, 15); every other index stores source id
12. The id is written at `ndp_SRC_ConnectInfo+0x20` and the `+0x70`
flag is set. `ntkndphdmi.ko` `tztv_hdmi_int_switch_connect_port` @
`0x1070` stores the same 12..15 for ports 0..3. Aurora table A
(`0x013b9e78`) has `g_input_id[17] == g_input_id[18] == 3`, and index 3
is port 3 / id 15 (`0x0f`), which is why both HDMI1 and HDMI2 used to
leave `+0x20` at `0x0f`. Userspace HDMI1..4 are
`PLAT_VIU_GET_HDMI_IDENT` arguments 0..3
(SOURCE-LOSS-FALLBACK-2026-11-12). `oa_hdmi_switch_index` therefore
sends index 0/1/2 for types 17/18/19. VPLT `0x4c4` still sends table A
(3, 3, 66). Live `oa-viuctl conn`, twice for HDMI1 and HDMI2:

| type | audio companion | `+0x20` that night |
|---|---|---|
| 17 HDMI1 | 37 (`0x25`, ain `0x801`) | `0000000c` (12) |
| 18 HDMI2 | 38 (`0x26`, ain `0x802`) | `0000000d` (13) |
| 19 HDMI3 | 39 (`0x27`, ain `0x803`) | `0000000e` (14) |

That index order treated HPD argument 0 as S_INPUT index 0. The panel
contradicted it: the HDMI1 control, which sent index 0, showed the
HDMI2 device, with a green tint. Index 3 (id 15) is the picture both
selectors used to show when it was described as the HDMI1 picture.
Types 17/18 now select indexes 3/0 (kernel ids 15/12). The panel then showed vertical green and white bars, not a flat
tint. `ice_PQ_RestoreToDefault` @ `0x7766bc` copies nine
`PLAT_VIN_GetHDMIExtraInfo(path, 4)` words and, when word 1 is 4,
stores 2, then `PLAT_PQ_SHELL_SetHdmiHDRInfo` (SendSetCmd command
`0x23`, which ioctls `/dev/ndppq` `0xba87` with subcommand `0x8a`
and the words pointed at byte `0x30`). That call is now on HDMI
connect. On this set the nine words came back all zero, so the set
was skipped after one accepted all-zero send. The bars are not
explained by that empty block.

2026-12-16 addendum (runtime takeover, Deck docked in the HDMI1
socket, host in HDMI2): the bars are the mode-detect timing race.
Right after `S_INPUT`, the DP-source fetch still returns the
*previous* port's totals in desc words 3/4 (host 2160p60
4400x2250 while selecting the 1080p Deck), and the kernel latches
those words as htotal/vtotal verbatim, building the new port's
modeinfo with the wrong timing; the poisoned modeinfo then
persists across selects until reboot. Forcing 1920x1080 into
words 3..8 (an earlier attempt) is wrong for the same reason:
words 3/4 are timing totals, not active size. Fixes now in tree:
`drm_connect` zeroes desc words 2..8 after fetch (a manual
zero-desc latch on the glass scanned the Deck full-screen with
correct geometry), and `oa_hdmi_switch_index` sends 3/0 for
types 17/18. Evidence: id15 input capture = clean Deck desktop,
id12 input capture = clean host desktop, id13 = bars (empty
socket); panel on id15 showed the Deck with the step-2 green
tint. `check-source-path` and `check-source-fake-ipc` pass.
Fresh-boot verification of the corrected `mod_source` (select
17 then 18, panel/captures) is the next TV session's first step;
the set was rebooted to stock at pause.

The set was put back on type 17 / `+0x20` `0000000c`. DP source latched
code 7 plane 55 for types 17 and 18, code 5 plane 55 for type 19, tail
`1234abcd`. No `oa-vidcap` binary was on the staging tree, so no
same-moment input/frame pixels were saved. The panel picture of the
selected device was not observed: `source-select` does not set the
skin’s `source_external` flag, and the opaque Omarchy launcher stayed
on fb1. PQ was not changed.

Audio. Native conf only: `audio.source_enable=1`,
`audio.source.unmute=1`, `audio_amp.enable=0`. Volume key 16 logged
`volume -> 52` (`audio-state` volume 52, was -1). Mute key 13 logged
`mute -> 1`, then `mute -> 0`, then `mute -> 1` (speaker HAL opcode
`0x35` after a 0 return). A later `emit-key 13` returned ok to clear
that mute. `amp-state` stayed enabled 0 / mute 0 / known 0 because the
amp module is off. The source route stayed type 17. Audible level was
not heard from here.

UI clock. `ui.fps=0` (1 Hz). `oa_ui_clock_presents` skips the idle
present when the skin is in external-source mode with no overlay.
`check-ui-skin` covers that. This boot’s `/buffer/oa-full.log` has zero
`ui clock:` lines and zero `present: egl` lines (`present: egl` is
logged only when `display.profile` is on). The socket source switch
never entered external-source mode, so the live log does not show the
skip.

Intro. `wp0intro.h264` played 126 frames, `rcB7 fail=-1 errno=2` on
every frame (`rcB7fail=126`, `submit=126`), then stall/EOS `status=0`.
The skin no longer draws the launcher over a playing clip. The video
plane was not re-inspected, and the wrong-colour/ghost complaint is
not closed. CEC stayed `cec.enable=0` (enabled 0, open 0). The HDMI1
“Steam Deck” name was not re-read.

## 2026-12-16 source mapping, VPLT and HPD front-end (on-TV)

Recovered the stock source-select layer and verified it live. Stock
`ICE_VideoSelectSource` @ 0x7d5a34 maps the ICE external video device
to the internal PLAT_VIU source type through table 0x12d7244 (default
column): HDMI1 17->17, HDMI2 18->14, HDMI3 19->15, HDMI4 22->16,
YPbPr 20->10, VGA 16->19, BACK AV 15->4, DTV 8->0. The internal type
then indexes aurora table A 0x013b9e78 (14->0, 15->1, 16->2, 17->3)
for VPLT 0x4c4 and `Hal_Vin_SelectInput` on /dev/video28, which stores
kernel source ids 12..15 in ndp_SRC_ConnectInfo+0x20.

- `Hal_Video_Vpltio_SendCmd(0x4c4,...)` is kernel
  `PLAT_VIU_SetSRC_Type_Index(A,B)`; NDAL packs w1=r2/w2=r3 and the
  handler get_user_4s each pointer, so stock passes &A and &B. Fixed
  the HAL call/interface (was single buffer + r3=0).
- Stock `DEV_SRC_ConfigFrontEndDevice` @ 0x8fc6e0 runs for HDMI
  sources: clear ratio/scramble, extra ctrl 8=port, HPD inactive
  (HDMI_HOTPLUG_1..4 ids 204..207 = pins 274..277 active-low via
  dev_gpio/STBC), `SetHDMIRXCLK(port,1)`, 500 ms, HPD active.
  `mod_source` now runs this through the HAL seam + dev_gpio.
- Verified on-TV: select 17 -> conn +0x20=0x0f, mux register
  (`aHDMI_PortReg+0x54` -> +0xa4, read via oa-peekpoke) bits0..2=3,
  `Toggle HDMI4 HPD Successfully`, RX status ready=1, input capture =
  Deck YouTube; select 18 -> conn 0x0c, mux bits0..2=0, `Toggle HDMI1
  HPD Successfully`, RX ready=1, input capture = host lock screen.
  Switching now re-locks automatically (previously needed host DPMS
  toggle / Deck replug). Owner confirmed HDMI1 source shows on panel;
  green tint remains the next item.
- Host tests: check-source-path and check-source-fake-ipc pass;
  ARM mod_source.so md5 29d99fa3a6d39c41d7291cb9da46caa0.

## 2026-12-16 HDMI colour/CSC fix (on-TV)

Green tint root cause was the omitted stock PQ input-CSC setup, not
YUV422/420 packing (the distortion was deterministic per pixel with no
chroma-subsampling parity dependence). Stock `ice_PQ_RestoreToDefault`
@0x7766bc calls `PLAT_PQ_SHELL_SetHdmiPC(path,1)` and
`PLAT_PQ_SHELL_SetIPCSC(path)` (NDAL SendSetCmd cmd 3); kernel
`PLAT_PQIF_SetVIDSetupIPCSC` @0x258498 invokes `VPL_SHL_SetCSCmode` and
`PLAT_PQ_Mpfw_FuncCmdHandle`. The kernel call is also exposed as VPLT
cmd 0x153 (`_VPLT_IOC_TYPE_SCLR_CmdHandler` @0x600c1c ->
`VPL_SCLR_SetCSCmodeHDR(path,mode)`; path0 maps to DRV path2,
`DRV_SCLR_SetColorConversion`). Takeover never ran stock PQ restore so
the scaler stayed on the wrong default CSC.

- Live VPLT 0x153 sweep: mode 1 = RGB full range (correct colours),
  mode 2 = RGB limited (crushed blacks), modes 0/3/4 = green.
- `mod_source` now sends VPLT 0x153 path=0 mode=1 for HDMI connects
  (viu 14..17), logged `source: HDMI CSC path 0 mode 1`; host
  `check-source-path`/`check-source-fake-ipc` pass; ARM mod_source
  md5 579b385de83deabfaf599259fbf014ef.
- On-TV: reset CSC to green mode 0, select 17 -> log CSC path0 mode1,
  CaptureFrame RGB mean [53.3,44.1,39.8] (green mean
  [36.1,133.5,24.2]); select 18 (again after resetting to green) ->
  [7.1,58.1,135.3]; 17/18 switches keep good colour; owner confirmed
  HDMI1 colours correct.
- Extra-info kind=4 is zero even when standalone after RX lock (the
  old kind-4 `01 00...` note was actually kind=1), so the HDR cmd 0x23
  skip is not the tint cause. Remaining follow-up: per-source CSC for
  YUV/limited HDMI and non-HDMI sources, and PQ picture-mode defaults.

## Limits / remaining gates

- **Cold boot**: still a separate gate. This run is runtime only.
  `takeover-full.sh restore` was not executed; the stack above was left
  up.
- **WiFi hardware**: real BWL backend covers presence/up/down/link/WEXT scan;
  WPA connect/WPS/credential mutation return `ENOTSUP` in real mode. Keeping
  the existing driver/interface/association preserves current WiFi access,
  but changing networks/WPS through the replacement UI is not yet ported;
  stock `wpa_supplicant`/`wpa_cli` helpers remain untouched. `bsa_server` is
  killed, so Bluetooth is unavailable until a native BSA server is ported.
- **TA boundary**: `load_ta.sh`/`nand_tps_daemon` are killed by the full-kill
  list per no-stock-processes direction; their runtime effect on NAND/TEE
  housekeeping has not been tested on TV. Restore reboots stock.
- **DIAL deviations**: no vendor browser (`browserseturl` logs only), no
  WebSocket `:7681` tvstate push (HTTP tvstate returns 201 only), no stock
  app launch/NAM spawn.
- **Hardware UI/kernel**: source.enable=1 and channel zap call the existing
  source/tuner services and takeover loads `oa-viu`/`oa-dummap`; real panel
  latch/VIU timing, KMS present and channel RF/tuner lock acceptance remain
  open from SOURCE-LATCH/TUNER/OMARCHY work. Recorder/host tests do not
  establish scanout or audible/video effects.
