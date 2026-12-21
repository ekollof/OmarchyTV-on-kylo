HDMI-MODE-AUDIT-2026-12-21: the stock HDMI matcher contains 112 timing
records, including 720p and 1280×800. Both are advertised on HDMI2.
OpenAurora uses the vendor matcher. The cold descriptor geometry guard
now accepts stock 350/400-line PC rasters. Host and ARM/qemu checks passed.
Live mode coverage remains open. See artifacts/reports/HDMI-MODE-AUDIT-2026-12-21.md.

Catppuccin plasma now draws continuous wave gradients. Host and ARM/qemu
checks passed, followed by TV loader preflight, 141 manifest checks and hot
reload. TV visual acceptance remains open. See
artifacts/reports/UI-SAVER-PLASMA-2026-12-20.md.

Tokyo Night tunnel now projects connected walls, rails and moving ribs
using inverse-radius depth. Host preview and host/ARM-qemu tests pass.
TV loader preflight, 141 manifest checks and hot reload passed. TV visual
acceptance remains open.
See artifacts/reports/UI-SAVER-TUNNEL-2026-12-20.md.

UI-SAVER-OBJECTS-2026-12-19 (host / qemu): the fourth procedural stage now cycles
cube/sphere/pyramid/rubber duck/Utah teapot/torus/trefoil knot, with continuous
vertex/material morphs, twist, patch explosions, tumble and squash/stretch.
Shared 32-patch topology submits 774 vertices including the floor; model samples
are cached and the sprite fallback uses the same transformed geometry. The
classic teapot patch data carries its upstream permission notices. Real DSO,
analytic geometry, Mesa preview, sanitizer and ARM/qemu checks pass. Backface
culling stays off for exposed/inverting morph surfaces. Deployed and hot-reloaded with a TV pyramid capture and Exit2 dismissal. Report:
artifacts/reports/UI-SAVER-OBJECTS-2026-12-19.md.

UI-SAVER-REVIEW-2026-12-19 (host / qemu / on-TV): procedural saver backdrops now share
the entry/exit fade, and display v4 records meshes in draw order so they cannot
paint over later wordmark/clock quads. CPU compositing selects sprites; missing
triangle callbacks release their lookup holds. Activation uses elapsed time;
repeated wake keys preserve the exit fade. Saver is included in normal/UI-stage
builds. Real DSO, UI reload, display, Mesa and sanitizer checks pass; ARM saver
DSO passes under qemu. Existing display fixtures corrected for v4 and the
already implemented opaque-black suspend path. Menu/key regressions also
exposed the wallpaper picker's 12-slot truncation of its thirteenth dimming row;
storage now derives from WP_COUNT + 3 and the full scenario passes.
Deployed saver/display/ui_omarchy from 6010bf8a, with separate staged hash
verification, loader preflight, atomic installs and 124/124 manifest entries
passing (initially only these three entries were stale). MCP captures show the
theme-0 globe behind the wordmark/clock, successful live saver reload and home
restoration. Core PID 5303 unchanged, gate counters zero; staging removed,
rollback backup retained. All-theme/cadence/quality/cold-boot acceptance remains
open; see artifacts/reports/UI-SAVER-REVIEW-2026-12-19.md.

MIRACAST-AUDIO-RESOLVED-2026-12-18 (on-TV, owner-verified):
esplayer in-process hosting works end-to-end. Helper drives
libesplyrclient (Open+Utils_Initial(WIDI)+Audio_Initial with
GST_TIZEN3_MM_TZ=yes -> mmaudiodec/mmaudiosink/comprC2D5),
feeds raw AAC access units via Utils_AddInputData kind=0
(plain ES buffers, avdemux-style; kind=1 zero-header was
silent). Audibility requires our audio_source MM route
(device 11, ain 0x1200) selected for WiDi/AVShare types —
video_audio_device() previously returned -1 for types
29/30. A/V sync: TS PES PTS anchor shared by helper audio
feeder pacing, helper video FIFO pacing, and introplay
worker PTS-paced presentation (drop-if-late replaced by
re-baseline >1s after a drop storm at startup; sampled
stability check + skipping the always-failing cache
invalidate ioctls cut probe CPU ~half; ring depth 6).
Owner verdicts: clean audio (SPDIF), sync holds, dropouts
improved. Remaining smear is sender-bound: GND ignores our
720p-only advertisement (still sends 1080p30 at low
bitrate, CEA 0x80 in its selection) — check GND-side
quality settings. Pre-existing check-audio-source failure
(pos 22) confirmed present on pristine tree, unrelated.

MIRACAST-AUDIO-DECODE-2026-12-18 (on-TV + Ghidra, supersedes the
"OMX decode -> ALSA verified" claim): omx_nvt_audio_dec output is
NOT plain PCM in this vendor build — buffers contain MM headers
("METADATA" strings, sparse small-int fields, ~85% zero bytes, no
sine detectable at any offset/endian in a 440 Hz tone test);
deterministic 8,391,192 bytes for the 6.26 s tone in every feed
config (filesrc/appsrc, adts/raw, ±audioconvert, avdemux). The
audible-but-choppy cast audio is this garbage played loudly.
libavcodec.so.52 is built --disable-decoders (demuxers only), so
no dlopen decode either. Stock graph (libesplyrclient.so MD5
67e2a45f75ca8a4bc9a6059744897cc3, ghidra_esplyr project;
libgstnvtsink.so MD5 24252f748d472e24c56a6f4335d7ac36, ghidra_nvtsink):
aurora ESPLAYERSRV_Open(0) @PLAT_INI_Init hosts the player server;
audio pipeline = appsrc(aacparse-fed ES) -> queue ->
mmaudiodec -> mmaudiosink -> ALSA compress /dev/snd/comprC2D5
(gst_mm_dev_set_parameters hardcodes card 2 dev 5; state machine
2=opened -> gst_mm_dev_start -> 3 -> render_start ioctl
0x40244314). Standalone gst-launch/gst-play of the same graph
decodes and renders without errors (volume 100) but stays silent:
MMHAL routing/session registration that esplayer's Proc_Cmd
session setup performs is missing outside aurora. Next step is
either in-process esplayer API (Open/Audio_Initial/SetStrmInfo/
AddInputData/Start; session ctx struct recovered in
artifacts/analysis/widi-audio-2026-12-18/) or MMHAL route
registration for comprC2D5. Evidence:
artifacts/analysis/widi-audio-2026-12-18/.

DHCP-WEDGE + MIRACAST-AUDIO-2026-12-18 (on-TV + host capture):
the recurring cold-boot "carrier up, no lease" wedge is oa-dhcp
UDP ENETUNREACH: with no address on eth0 there is no broadcast
route, and the 0.0.0.0 placeholder fallback installs none on
this kernel (ioctl result also ignored) — net-reactivate and
keepalive retries all died identically while reactivate
claimed ok. oa-dhcp now uses raw AF_PACKET like stock udhcpc
(no IP state needed); capture probe found and fixed two frame
bugs (peer IP written to IP src field, checksum bytes stored
reversed); INIT-REBOOT ACK verified live vs FritzBox;
net-reactivate polls ≤5 s for the lease and fails honestly.
CORRECTION to earlier Miracast audio claims: silence was
never gst preroll/timestamp starvation. Three stacked bugs,
all harness-verified on-TV: audio_spawn returned -1 for
"already running" so emit dropped every chunk after the
first; gst_buffer_map fails on fresh buffers in this vendor
gst (gst_buffer_fill works); appsink pull_sample timeout
hangs (fdsink+pipe works). Audio is now audible but still
choppy with steady counters/zero ALSA errors. Firmware path
for the proper fix: aurora startWiDi @0x0102b43d ->
EASIControlInterface::initWiDi; stock playback graph is
libesplyrclient/libgstnvtsink `omx_nvt_audio_dec ->
mmaudiosink` (evidence artifacts/analysis/widi-audio-2026-12-18/);
adopting mmaudiosink should also fix cast audio always
exiting TV speakers instead of the selected SPDIF output
(ALSA "default" bypasses NDALex routing). Troubleshooting
gained Miracast/P2P status + Reset Miracast (miracast-reset
verb: exact-cmdline kills + marker cleanup) for wedged
sessions holding the single OMX audio decoder.

SOURCE-EVENTS-2026-12-16 (firmware + on-TV): stock HDMI guard/HPD
contracts recovered (aurora MD5 64c252340d3af6c5d66072611b7bad7a, evidence
artifacts/analysis/source-events-2026-12-16/). `ICE_VideoSelectSource`
@0x7d5a34 runs `DEV_SRC_ConfigFrontEndDevice` @0x8fc6e0 for internal HDMI
14..17 only when bIsSTRON @0x1796994 (standby/resume writers only), the
0x175d5c0 global (read/cleared there only, no setter), or extra-info mode
0x0e byte2==1 (`gstHDMI_Mode_Detect[port*0x10+0xc]`); guards cleared after.
`_ice_CheckHdmiPlugStatus` @0x7f56c8 (1500 ms then 30 ms) calls
`DEV_SRC_HDMIHotPlugCtrl` @0x8fc898 on a 0->1 ident transition matching the
active HDMI (port table 0x139ec44: 15->1,16->2,17->3; 14/out-of-range ->
port0 + MHL 192). CORRECTION: `PLAT_VIU_GET_HDMI_IDENT` table 0x139f448 is
{202,200,201}, so args 0..3 = pins {203,202,200,201} — the 200,201,202
order in SOURCE-LOSS-FALLBACK/DEV-GPIO-PROVIDER is wrong. Switch bars are
the VIU showing unlocked garbage: stock hides via ICE_VideoHide
@0x7d8cb0 -> _PLAT_VIU_EnableBlueScreen -> PLAT_VOUT_EnableBlueScreen
@0x8f965c -> plat_drm_set_mute @0x92cec8 -> Hal_Video_Drm_Set_Mute ioctl
0xc00c6455 {plane,1,on}; mod_source now hides plane 55 on HDMI select,
polls VIN ready (50 ms), unhides after 2 ready ticks, and reapplies CSC
VPLT 0x153 mode 1 at show (connect-only CSC regressed green
[44.9,160.4,41.8]; with show-time CSC host [65.9,84.5,83.1], Deck
[42.2,43.8,44.2], owner normal, no bars). Bounded recovery added after
a startup regression (select during intro/startup left receiver unlocked
-> permanent black): HPD re-handshake retry at ~4 s hidden-no-lock,
fail-open show at ~12 s latched until signal returns/new select;
verified on empty HDMI3 (no blink loop) and back to HDMI1. Wallpaper
intro fixed via fb0 conversion bypass in oa-introplay (probe-side
NV12 copy, NEON convert, garbage-frame drop; owner-confirmed smooth,
no green, at boot). ARM mod_source sha256 dc38ec17...; host source checks pass;
TV manifest verifies. Cold boot
still not armed. Report SOURCE-EVENTS-2026-12-16.

FULL-TAKEOVER-2026-12-15 (on-TV runtime, updated 2026-12-16): takeover
running from `/buffer/oa-takeover-20261215/native-replacement`. Own
supervisor/core/broker/DIAL/keepalive/wdtfeed/IR/audio broker; dropbear/
telnetd/udhcpc kept; no stock aurora.elf/appmgr/privserver. Earlier
sample: HDMI types 17/18/19 stored kernel source ids 12/13/14 at conn
+0x20; audio companions 37/38/39; volume/mute keys logged (amp off).
Intro played 126 frames rcB7 then EOS 0. CEC enable 0. oa_dummap stuck
Loading; not rmmod'd. Cold boot not armed. 2026-12-16 source fixes:
stock ICE_VideoSelectSource @0x7d5a34 maps ICE external video device to
internal PLAT_VIU source type via table 0x12d7244 default column
(HDMI1 17->17, HDMI2 18->14, HDMI3 19->15, HDMI4 22->16, YPbPr 20->10,
VGA 16->19, BACK AV 15->4, DTV 8->0); internal type indexes aurora
table A 0x13b9e78 (14->0,15->1,16->2,17->3) for VPLT 0x4c4 and
Hal_Vin_SelectInput, and /dev/video28 s_input stores kernel source ids
12..15 in ndp_SRC_ConnectInfo+0x20. VPLT 0x4c4 = kernel
PLAT_VIU_SetSRC_Type_Index(A,B) and NDAL packs two user pointers
(&A,&B), not one {A,B} buffer. ICE also runs
DEV_SRC_ConfigFrontEndDevice @0x8fc6e0 on HDMI select:
NDAL_VideoExt_Set_HDMI_ClrRatioScramble(port),
NDAL_VideoExt_SetHDMIExtraCtrl(8,&port), HPD inactive (ids 204..207 =
HDMI_HOTPLUG_1..4 pins 274..277 active-low via STBC), NDAL
SetHDMIRXCLK(port,1), 500 ms, HPD active. Verified on the glass:
select 17 -> conn 0x0f, mux word aHDMI_PortReg+0x54->*+0xa4 bits0..2=3,
log Toggle HDMI4 HPD, RX status ready, input capture = Deck YouTube;
select 18 -> conn 0x0c, mux bits=0, Toggle HDMI1 HPD, RX ready, input
capture = host lock screen; owner confirms HDMI1 source shows on panel.
2026-12-16 HDMI colour/CSC fix: stock `ice_PQ_RestoreToDefault`
@0x7766bc calls `PLAT_PQ_SHELL_SetHdmiPC(path,1)` and
`PLAT_PQ_SHELL_SetIPCSC(path)` (NDAL SendSetCmd cmd3) -> kernel
`PLAT_PQIF_SetVIDSetupIPCSC` @0x258498 (`VPL_SHL_SetCSCmode` +
`PLAT_PQ_Mpfw_FuncCmdHandle`); `VPL_SCLR_SetCSCmodeHDR` @0x61b798 is
also exposed directly as VPLT cmd 0x153
(`_VPLT_IOC_TYPE_SCLR_CmdHandler` @0x600c1c ->
`PLAT_PQIF_SetVIDSetupIPCSC(path,&words)` +
`DRV_SCLR_SetColorConversion`). Takeover never ran stock PQ restore,
leaving the scaler/PQ CSC on the wrong default (RGB input decoded as
YUV -> green/magenta, deterministic per-pixel, not 4:2:2/4:2:0
packing). `mod_source` now calls VPLT 0x153 path=0 mode=1 (RGB full
range) on HDMI connect (viu 14..17). On-TV 2026-12-16 after deliberately
resetting CSC mode 0: select 17 -> log `HDMI CSC path 0 mode 1`, frame
RGB mean [53.3,44.1,39.8] (green mode mean [36.1,133.5,24.2]); select
18 -> [7.1,58.1,135.3]; source switches preserve good colour; owner
confirms HDMI1 colours correct. Mode 2 is limited-range (crushed
blacks); 0/3/4 remain wrong. Extra-info kind=4 is zero even standalone
after RX lock (earlier `01 00...` was kind=1), so HDR set skip is
separate/SDR. ARM mod_source md5 579b385de83deabfaf599259fbf014ef;
`check-source-path` and `check-source-fake-ipc` pass; docs check rc=0.

FULL-TAKEOVER-2026-12-15 (offline preparation, TV-state claim superseded
by the paragraph above): prepared the complete
stock-process replacement. The original note said this was without
activating on TV. New `oa-dial` implements
DIAL HTTP dd.xml/apps (SSDP, virtual RC keys from vk_keymapping_db.xml joined
with the chassis RC map -> control socket emit-key press+release; tvstate/
browserseturl/launch accepted; no browser/WS push). `oa-nambroker` now serves
PRIVSERVER/BWL on `--bwl-path` with all common/network_bwl wire ops and a real
interface-preserving WEXT backend (presence/up/down/scan; real WPA connect/WPS
returns failure, not fake success). `oa-keepalive.sh` replaces keepalive.sh
while keeping SSH/telnet/DHCP/wifi and privacy blocks. `oa-supervise
--no-fallback` refuses stock fallback; takeover-full.sh kills all stock
vendor processes except owner-required access/network keep list (init,
dropbear, telnetd, udhcpc, wpa_supplicant), starts own NAM+BWL broker, DIAL,
keepalive and optional own watchdog feeder, with survivor status and restore.
Native config enables source switching and autoloads network/bluetooth;
ui_omarchy now zaps channels via OA_SVC_SOURCE.select_type(0) + OA_SVC_TUNER
and opens Inputs/Channels screens (ProgramUp/Down, Aux, KeyChannels 0xF1),
using the existing source/tuner/channels services and kernel oa-viu/oa-dummap
load. Host make check rc=0 (new oa_dial/oa_bwl/oa_keepalive/supervise/ui_skin
checks; pre-existing check-ui-skin wake assertion fixed); qemu harness 15/15
PASS including vendor libnpc network_bwl client vs broker and full-set jail
takeover. Limits: no on-TV activation; cold-boot full-fleet hook partial;
real WiFi connect/WPS and BT/TA boundaries open; source/VIU/KMS hardware
acceptance remains open. Report: FULL-TAKEOVER-2026-12-15.

QEMU-FIRMWARE-HARNESS-2026-12-14 (update 6): get_primary_region
UNAVAILABLE was fusion_ref_stat returning count as ioctl
return value (mock acked 0 -> count 0). Mock ref ioctls now
maintain +0x40 count and STAT returns it. DirectFBCreate
completes (Initialization End), SaWMan layers up, aurora main
thread futex-waits (event loop). Slot+0x28 = TestRegion
confirmed via dfb_layers_register capture.

QEMU-FIRMWARE-HARNESS-2026-12-14 (update 5): layer format=0
was RGBA-vs-BGRA varinfo bitfields (TDGA converter needs
red.off16/blue.off0 for DSPF_ARGB 0x418c04; TV fbs are BGRA).
Mock FBIOGET now BGRA; gdb confirms config format=0x418c04,
SetRegion passes. Failure moved to get_primary_region
("Temporarily unavailable"): context_set_configuration's
driver test still nonzero (per-layer device_data fields);
TestRegion breakpoint never fired in-session (slot/path
unconfirmed). PANEL_WIDTH/HEIGHT env fixes size print.

QEMU-FIRMWARE-HARNESS-2026-12-14 (update 4): NDAL GEM ioctls
implemented (alloc 0x40 phys/handle, map-off 0xb3, by-name 0x0b,
name 0x0a, free 0x09 — from HAL_AllocBuffer/Handle2VirAdr in
libNDAL3); palette phys/IPC now real, SetRegion succeeds.
Limit: TDGA TestRegion buffer-size fields
(device_data+idx*0x20+0x40/44, filled by nvtga_fb_init from
FBIOGET) layout unrecovered -> flag4 -> layer config fails,
sawman OOM; aurora alive but not proven in event loop.

QEMU-FIRMWARE-HARNESS-2026-12-14 (update 3): Fusion+Mali+TDGA
layers fall. Pool-mmap SIGBUS was misaligned LDRD/STRD in
libfusion (TV kernel emulates, qemu SIGBUS) — mock SIGBUS fixup
handler + SIGBUS unblocking in thread masks (DirectFB blocks it)
+ app-handler chaining. Fusion ENTER#2 returns VA window base
(0x60000000, ctor-reserved); pool ioctls 0x400c0700/01 allocate
16MB-stride VAs. Mali: /dev/mali0 + __fxstat S_IFCHR + mmap64
alias + GPUPROPERTIES TLV (word0=0x7000,u16@6=1,u16@8=1) passes
DDK check. TDGA layer buffers correct size; screen-size print
garbage (cosmetic); layer_region_set_configuration fails +
sawman "out of shared memory"; aurora stays alive (no crash) —
event-loop-ward hang, limit recorded.

QEMU-FIRMWARE-HARNESS-2026-12-14 (update 2): nvtvideosink PASS
(421 DP_SOURCE plane 0x37, EOS) — vendor libdrm res ptrs-first +
68B ModeInfo, GETENCODER crtc_id must be real, GETPLANERESOURCES
ptr@0/count@8; sink shm 0x1cd6 plane table from on-TV read-only
dump ({id,26,63} x48B, entry5=0x37); PQMGR NAM ack via broker
extra-path. aurora.elf deep-init PASS rc=0 (no crash): boot
barrier files + semaphore_appmgr + AF_NETLINK mixer socket hack
(EPROTONOSUPPORT under qemu) + ftok("/dev/ntksys") shm + plane_type
props (0xb9/0xaa) + generic /dev nodes -> through PLAT_INI_Init,
PQ/audio/NAM servers, DirectFB fbdev system; stops at Fusion
kernel-mmap ABI (unaligned MAP_FIXED pool mmap; rounding emulation
SIGBUSes in fusion_enter - left graceful EINVAL, event loop next).

QEMU-FIRMWARE-HARNESS-2026-12-14 (update): introplay stage PASS —
gstomx drop gate was dec+0x250 cleared only by SyncFrame-filled
buffers; mock desc[0x1a] keyflag (IDR cadence) fixes it (420x140B
pushes, 421 probe frames, 420 DP_SOURCE, unmute ok). Remaining
XFAILs: nvtvideosink NDAL3 segfault, aurora boot services.

QEMU-FIRMWARE-HARNESS-2026-12-14: complete offline qemu harness
(qemu-firmware-harness.py): mockdev MFC queue model recovered from
vidioc_dqbuf (type2dq-es/type1dq-fb, EOF=success+flags bit31+index
-1), CAPTURE_DONE=type6 events, VIDEO_INFO=type1, desc fill fields
from ndp_mfc_fill_v4l2_drm. PASS: probes, broker (incl. vendor libnam
client), gst-omx decode EOS 420 frames, sim_display stack. XFAIL:
gstomx drops all frames before srcpad push under mock (finish ok
x421, filesink 0 bytes; introplay probe sees none), nvtvideosink
NDAL3 segfault after acked card0 ioctls, aurora hangs after banner.
Introplay fixes: GstState PLAYING=4 (jump-table proven; was PAUSED),
probe discrimination by type bit 0x10 not GType, desc-copy fallback,
main-context iteration, soname dlopen. TV untouched (off-limits).

NAM-REPLACEMENT-2026-12-14 (appmgr/NAM): vendor NAMMgrServer lives in
libnam (appmgr binary is a thin dlopen loader for libappmgr AM_Class);
wire = 16B header {pid,0x35670889,code,size} + untagged align4 NPCParam
fields, one transact per connection. OMX activation does not use NAM
(no symbols/strings in libomxnvtvideodec/libgstomx). Implemented
oa-nambroker (join/exit registry + per-app COMP.NAM<pid> listeners,
AM events acked, never spawns); host+qemu fake-client ALL OK and ARM
vendor libnam client join/sendCommand/exit rc=0 against it. Cross
fcntl pulls GLIBC_2.28 (TV is 2.23) — accept-once-per-poll instead.
On-TV supplant (freeze→bind→kill-respawn restore) still gated.

GELUID-DIALOG-2026-12-11 (Unicable persistence): per-slot update
semantics wired (oa_unicable_apply: sentinel handoff, band clamp,
freq table refresh, gated numeric writes) + editable screen rows
with settings persistence. Pinned by check-antenna-dialogs. ARM
ui_vendor `2f7ca18b…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (antenna tune-apply): Direct/Unicable/
Diseqc doTune sequences recovered (validity gates, configure
types, Fransat tune gate, timer outcomes); implemented
common/antenna_tune.c + screen plan logging. Pinned by
check-antenna-tune. ARM ui_vendor `241bdab5…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (manual tuning widgets):
ManualInstallationDialog widget catalogue + frequency parse/send-
TuneCommand recovered; implemented common/manual_tune.c +
freq/fine/sym rows on the manual-search screen. Pinned by
check-manual-tune. ARM ui_vendor `d40c19cb…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (PasswordDialog): verification recovered
(4-digit auto-submit, 600 s digit timer, dual-path compare,
WRONG_PIN warning); implemented common/password.c +
SCREEN_PASSWORD gating FTI/PIN-change. Pinned by check-password.
ARM ui_vendor `1c02bded…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (live signal stats): SignalInfoWindow
recovered (bars/labels, getSignalParameters, clamp/change-only
updates, 1000 ms poll); implemented common/signal_stats.c +
Direct-mode stat rows. Pinned by check-signal-stats. ARM
ui_vendor `edb0697c…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (tuner-index semantics): +0x22c0 is the
ctor InstallationType (navigator passes 5), indexed into masks
verbatim; SatelliteAutoSearchInitDialog is a type-word dispatcher.
Implemented oa_ant_init_dispatch. Pinned by check-antenna-dialogs.
ARM ui_vendor `53165b6f…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (manual tune-apply): sendTuneCommand +
per-delivery freq validation recovered (3-band terrestrial gate,
analog min/max, cable/sat fallthrough); implemented as
oa_manual_freq_outcome + screen wiring. Pinned by
check-manual-tune. ARM ui_vendor `a6b11deb…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (Unicable numeric editing): entry-box
parse/clamp/pad semantics recovered (hex mode, right-to-left
alphabet parse, min/max clamp); implemented oa_ant_numeric_*
+ freq-slot digit entry. Pinned by check-antenna-dialogs. ARM
ui_vendor `f43fbb15…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (fine-tune range): slidebar −64..64
recovered (config word +0x28); implemented oa_manual_finetune_clamp
+ screen clamp. Pinned by check-manual-tune. ARM ui_vendor
`6da90ee9…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (InstallationType values): enum roles
pinned from call/switch sites (5 navigator, 2/14/16/18 forwards,
1 FastScan, 10/11 Fransat, 12 FransatOP, 0xf/0x10 key-push,
0x13/0x15 Polsat); implemented common/installation_type.c.
Pinned by check-installation-type. ARM unchanged.

GELUID-DIALOG-2026-12-11 (settings.transponder v1+v2): SatTx+OAD
published by mod_settings (held-list reads/with-id queries;
gated write_all/flush/write_oad_all, EROFS readonly). Pinned by
check-settings-transponder. ARM mod_settings `d4b64a81…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (OAD transponder ops): add-as-is/set-
all-matches/bounds-checked remove/clear (no dirty touches) and
SatOADTxTable read/write recovered; implemented oa_transponder_
oad_* ops + shared table-parameterized db. Pinned by check-
transponder-db/check-transponder-info. ARM mod_settings
`378a10b5…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (setSelectedSatelliteLNBId): sibling
composition recovered (index fetch, first-LNB modify, add
delegation); also corrects unicable cfg w4 offset to LNB+0x58.
Implemented oa_lnb_set_selected_from_config. Pinned by
check-lnb-db. ARM mod_settings `0ae0e351…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (addLNB composition): helper @0xfe5188
asm-verified (gate/index fetch/band/common store + exact
diseqc/unicable field copies); implemented oa_lnb_add_from_config.
Pinned by check-lnb-db. ARM mod_settings `726a8e8a…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (satellite LNB config setters):
NovoSatelliteLnbConfiguration defaults (only word9=1) and
diseqc/unicable append setters recovered; implemented
common/satellite_lnb_config. Pinned by check-satellite-lnb-config.
ARM test `08a62e86…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (orbital LNB pairs): setLNBWithOrbital-
Position gate/index-chain/dedup semantics recovered (OOB-high
gate quirk preserved); implemented oa_lnb_orbital_* list.
Pinned by check-lnb-info. ARM mod_settings `d395fc62…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (tune-to-reference resolution):
doTuneToReferenceTransponder LNB resolution recovered (index
fetch, first-LNB, tuner leg external); implemented
oa_satellite_resolve_tune_lnb + scan-statistics words.
Pinned by check-satellite-db. ARM mod_settings `0ac26746…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (configure completed branch): diseqc
selected-slot scan paths (stored/prefs/mixed calls) asm-recovered;
implemented oa_satellite_configure_completed. Pinned by
check-satellite-db. ARM mod_settings `f52b00e8…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (configureAntennaSettings legs): fresh
clear+add leg and selected-rewrite tail recovered; implemented
oa_satellite_configure_fresh/selected_rewrite (completed-setup
diseqc scan documented-open). Pinned by check-satellite-db. ARM
mod_settings `887e72a6…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (default table provider): load dispatch
recovered (clear Tx/Sat/OAD; GCC ? 69 loaders : 28); satellite
headers for all 71 adders extracted (28 DB-validated, GCC-only via
RW name table); ExpressAT/Thor anomalies + name-pool open question
documented. Implemented common/default_tables (hook = caller-side
transponder contents). Pinned by check-default-tables. ARM test
`3f218d7c…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (ApplicationServiceList satellite legs):
isAny/remove recovered from asm (verbatim query return, reverse
removeIndex scan); getLNBConfigID reads +0x18 (pol word quirk).
Implemented common/app_service_list + oa_ts_get_lnb_config_id.
Pinned by check-app-service-list. ARM test `44abe520…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (lookupLNBForSatellite CA leg): tail recovered —
conditionalAccess gates returnLNBConfigId posting {caller@+4,
candidate@+8} on hit and miss; stock effectively void (r0 = 0/canary).
Implemented oa_lnb_lookup_for_satellite_ca. Pinned by check-lnb-info.
ARM mod_settings `68ec85ac…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (USALS city table): createCityLocationTable
29 entries recovered instruction-exact (Custom first, mvn negatives,
pool-word longitudes, Madrid +37 quirk); accessors verified;
customLocation is a return-0 stub. Implemented common/usals_city.
Pinned by check-usals-city. ARM test `8d34981a…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (USALS site storage): lon/lat int tables
(db_tables[28/29], exact-one-row read) recovered; implemented
common/usals_db read/write. Pinned by check-usals-db. ARM test
`a50cb021…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (USALS angle): UsalsCalculator::calculate
recovered bit-exact (constants, guards, sign/wrap rules);
implemented oa_usals_calculate. Pinned by check-lnb-info. ARM
mod_settings `444e9cdc…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (makeLNBConfiguration): tuner-side
25-word field map recovered (freq scaling, pool literals,
tone/voltage/diseqc/motor rules); implemented oa_lnb_configuration_make.
Pinned by check-lnb-db. ARM mod_settings `3f5eb4d2…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (helper init composition): init/initLater
read order + four gated fastscan blocks recovered; implemented
oa_satellite_fastscan_block/helper_init over held lists.
Pinned by check-satellite-db. ARM mod_settings `76485c45…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (swap reference + valid range): swap
match/modify and isInValidRange band/sym error paths recovered;
implemented oa_satellite_swap_reference/is_in_valid_range.
Pinned by check-satellite-db. ARM mod_settings `fecac8e7…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (composite satellite writes):
writeSatelliteConfigurationsToNVRAM order/gating recovered
(LNB->Sat->Tx; tx dirty clears, lnb/sat dead-clear);
implemented oa_satellite_write_configurations. Pinned by
check-satellite-db. ARM mod_settings `4e960b11…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (TSEntry update ops): updateService/Type,
findAndUpdateWithPosition (type classes), polsat pair, HD LCN,
getService arg crossing — asm-recovered and implemented in
fastscan_defaults. Pinned by check-fastscan-defaults. ARM test
`d973e86d…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (TSEntry incomplete model): entry layout
(complete +0x15, ctor defaults), getIncomplete filter and
markServiceComplete (first-match + counter) asm-recovered; implemented
in fastscan_defaults. Pinned by check-fastscan-defaults. ARM test
`e3ec1943…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (finder client updates): completion predicates,
markAll, incomplete-services branch decisions, linkage rows asm-recovered
and implemented in fastscan_defaults. Pinned by check-fastscan-defaults.
ARM test `a9de9612…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (small finder surface): TSEntry ctors, lock-event
slot matrices, searched-LNB/FST-version stores, stub predicates
asm-recovered and implemented in fastscan_defaults. Pinned by
check-fastscan-defaults. ARM test `43f8f0fc…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (finder TSEntry lookup): getTSEntry/
setCurrentTransportStreamAddress first-match scans (onid@+0x4c,
tsid@+0x48) asm-recovered and implemented in fastscan_defaults. Pinned
by check-fastscan-defaults. ARM test `d33c5693…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (orbital lookup + HEVC predicate):
getLNBIDWithCorrespondingOrbitalPosition (west negation, pair scan) and
isVideoHevcUhd (0x1f/0x20 content/ext/type table) recovered and implemented
in fastscan_defaults. Pinned by check-fastscan-defaults. ARM test
`0b0f25c3…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (processFransatNIT): unconditional LNB-list gate,
network-name override, modulation code 2 (vs 0x22) recovered and
implemented in fastscan_defaults. Pinned by check-fastscan-defaults.
ARM test `13c75b7c…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (Fransat PMT leg): PMT/ECN match (sid/tsid/onid
0x55f), gate-off abort, TS-word resolution recovered and implemented in
fastscan_defaults. Pinned by check-fastscan-defaults. ARM test
`1ef9844c…` (no on-TV evidence).

BUILD (mod_settings link gap, found by on-TV staging --check 2026-12-12):
mod_settings.so missed common/satellite_lnb_config.c and $(LIBM) — undefined
oa_satellite_lnb_config_apply_defaults + cosf/acosf/sin/sqrtf on TV glibc
2.23. Unit tests link the file directly and host glibc merged libm, masking
both; the long-noted host `--check` FAILED was this defect (now PASSED).
Fix in the mod_settings rule; ARM hash bf529757…. Staged bundle at
/buffer/oa-omarchy-20261212 on the TV, takeover NOT started. See
TAKEOVER-STAGED-OMARCHY-2026-12-12.

UI-OMARCHY (settings rows + text scale): Hidden apps + Reset order rows per
snapshot sys_all (app.js:1309-1312) on state v2, then Text size row +
state v3 text_scale_idx: text_at blit_scaled at 900/1000/1150/1300
permille (fallback unscaled), widths measured scaled. Scaled bitmap
glyphs are blocky vs reference CSS scaling — size parity, not glyph
quality. Verified by check-ui-omarchy-longpress (all four scales +
reload persistence) + full suite rc=0; ARM 623a13cd…/core f75c3d32….
On-TV takeovers same day predate these slices. No new TV operation.

UI-OMARCHY (long-press tile menu): implemented from the in-tree snapshot
(pressOk LONG_OK_MS=600 launch-on-release / hold-to-menu, Move/Hide/Cancel,
startMove/moveBy/finishMove snapshot-restore, hidden-apps show/show-all).
State v2 adds order[24]+hidden[24] name lists (3152-byte blob, v1 migrated
on restore); long_ms config default 600, 0 = legacy immediate. Held TV
press is inert (no native Walker). emit-key gained [release|repeat].
Verified by new check-ui-omarchy-longpress + full serial suite rc=0 and
ARM ABI3 builds. No on-TV evidence; menu/banner paints not pixel-asserted.

UI-OMARCHY (vendor junk default-hidden + own apps): state v7 adds
junk_seeded; on the first apps load that saw DB apps, every loaded vendor
launcher.db name joins hidden[] once (owner: get rid of the Netflix/
YouTube/Prime junk tiles, delete nothing — stock fallback/parity keep
the DB; unhide via Settings > Hidden apps). Own-app tiles come from our
own map (ui.omarchy.own_apps_map = oa_own_apps.map, path-like programs
only, loaded before the DB so APP_ROWS slots go to ours); app_launch
consults app_launch.own_map first and spawns path-like programs
directly (whitespace-split args), vendor NAM map/helper unchanged as
fallback. v1..v6 blobs migrate (junk_seeded=0 -> seeds on first load).
Verified: check-ui-skin (own tile + unhide), check-app-launch (direct
spawn + shadowing), check-ui-omarchy-longpress (seeded counts relative),
check-ui-omarchy-quiesce (3176-byte blob), qemu-omarchy frame (dock =
TV/Sources/Apps/Settings/About), full suite rc=0. The suite also needed
pre-existing display-v3 test lag fixed (version==2 asserts, missing
set_renderer initializer, display:v2 string, NO_PLAT unused-parameter):
the module has published display v3 since the EGL commit. ARM
acceptance bundle rebuilt locally (37 modules, oa_own_apps.map in
manifest).
On-TV 2026-12-14 (acc26 wrong-conf, acc27 corrected): acc26 rebuilt
with openaurora-native.conf by mistake — no mono-font keys (vendor
proportional font) and ui.omarchy.wallpaper=wallpaper forced the
intro asset name to "wallpaper" (not in dims table, no such .h264:
intro never started). Both confs fixed (native: mono keys added,
forced wallpaper key removed; acceptance: own-app keys + app_launch
autoload added). acc27 (acceptance conf): 19 vendor apps seeded hidden
on TV, mono font confirmed in fb1 capture (artifacts/analysis/
omarchy-acc27-20261214/home.png), Apps screen shows only
Show hidden (19) (apps.png), broker/vendor-client rc=0. Intro helper
played clean (380 frames, EOS status=0, unmute rc=0) but the panel
stayed BLACK during playback (owner-watched). Offline RE corrected
the earlier dedupe hypothesis: the blocker is FR2IP's second
(sub) input — DisplayInit (once per boot) zeroes main+sub copies
and sets sub-enable flags from inputtype; the sub copy only
refreshes on Dolby-mode submits, so omi_worker's startup frame,
registered pre-takeover, blends under every clip (dmabuf dumps
bit-exact clean; no fbdev page holds omi content). Reset attempts all failed on-panel (word0=0-first still ghosted;
full combo PRE14+word0=0+subnext+warmup = green/static garble;
word0=9 = green; prime any variant = purple/black): the reopen
is gated by VPL_FR2IP_IsAvailable (SRC table at 0x11eb54) →
SYS_Open early-return keeps DisplayInit-once flag set, sub copy
never zeroed. Full-kill takeover (appmgr+run.sh+privserver+
dialserver+keepalive+run_aurora.sh dead) DOES clear the ghost in
standalone runs, but DP then isn't latched main (HDMI popping;
skin first session = static over HDMI). Interim: intro OFF by
default in both confs (clean still boot), helper defaults
reverted to no-prime/native submits (visible+ghost under freeze
takeover). Remaining levers: IsAvailable/DecideDevID/Remap RE at
correct VAs, root /dev/mem SYS-ctx poke (STRICT_DEVMEM blocked;
page-walk needed), debugfs cmd table. Harness 11/11 PASS. See
WP-INTRO-VIDEO FR2IP sub-input section. Restore defect found the
hard way: SIGKILLed appmgr does NOT respawn (run.sh waits in
do_wait on its memory-monitor loop; no respawn loop in
rc.local/inittab) and stock aurora feeding the MCU watchdog
defeats a wdtctl arm, leaving a hung panel until reboot -f.
takeover-full.sh restore now ends in reboot -f; acc27 restore verified
(fresh stock boot, appmgr S, vendor client rc=0). CORRECTION
2026-12-15 (WP-INTRO-VIDEO resolution): the panel-black root cause
was word0, not the sub latch — helper default submitted MFC-native
word0=0xffffffff, which KER_FR2IP_DRM_SET_DP_SOURCE rejects EINVAL
every submit (states: 0=DTV, 1/10=bufinfo display path (pts-deduped),
9=SwDec, other=-22). State 9 builds frameinfo from the descriptor
(FillFrameDataSwDec) and Displays every submit (desc[0x1b]=0 gate);
NDP_ExtSrc_CheckDPSource has no dedupe beyond desc[0xc]==-1. The
earlier "word0=9 = green" panel result was freeze-era + pacing-broken
helper, superseded: state 9 default now, panel-verified (owner saw
red/green/blue/white test clip; skin-flow boot intro 381/381
submits, drop=0). SYS sub copy is zero + blend flags clear after
DisplayInit (kernel-probe evidence); freeze-era ghost was the stale
sub blend + EINVAL mask, cleared by full-kill + DisplayInit zeroing.
Second bug: in-probe pacing dropped burst frames (decoder free-runs
~200fps bursts; 46 submits/381 calls) — fixed with enqueue +
paced submit worker + ring backpressure (381/381). Kernel module
loading solved: vendor loader reads __this_module init@+0xe8/
exit@+0x1e8 (generic builds emit +0xdc/+0x1c4 -> NULL-deref wedge);
tools/boot/kernel/oa-peekpoke|oa-scan|oa-trace +
patch_this_module.py. Build trap (2026-12-15): KPROBES selects
KALLSYMS and KPROBE_EVENT (default y) selects TRACING; either in the
generated headers inflates/shifts struct module away from the stock
0x200 layout (loads, then oopses in later kallsyms scans). Canonical
recipe + verification gate: tools/boot/kernel/README.md. Takeover start now kernel-wipes fb0/fb1/fb2
(stale stock planes) before the stack starts. "Omi animation"
early panel sightings during intro were the old placeholder clip
itself (a screen recording of the Omarchy home UI; blink then static
tail) — no hidden plane found in carveout/gap/RAM scans.

2026-12-15 offline Omarchy UI intro (TV untouched): the generated
wordmark placeholder was replaced by the real upstream
last-horizon Eyes Wide clip. The vendor GStreamer pipeline has no
usable MP4 demuxer (`libgstlibav` avdemux_mov needs LD_PRELOAD
librt and fails standalone with `plistSupportCodec is NULL` /
not-linked; no software decoder), so the MP4 is kept at
`launcher/omarchy/wallpapers/last-horizon/01-eyes-wide.mp4` and
converted offline by `tools/re/make_wallpapers.py` to
`ui/wp0intro.h264` (1920x1080@30 High@L4.0 yuv420p all-intra no
B-frames, 165 frames/5.5 s). `qemu-omarchy-drive.py` now stages
`oa-introplay` + `oa-mockdev` in the jail sysroot; the real UI
boot-skip -> intro -> home test shows 165 DP_SOURCE submits with
transparent canvas, EOS `status=0`, opaque still repaint;
`qemu-firmware-harness.py` 12/12 PASS including the new jail-env
Omarchy UI intro stage. Source switching 2026-12-15
(SOURCE-LATCH-2026-12-15): the boot-held DRM master is kept alive
by inherited card0 fds in early daemons (load_ta/nand_tps_daemon/
udhcpc); oa-drmmaster does NOT clear it (drvdata+0x2c reads 0 while
a master exists — drm_device is embedded at an unrecovered base).
Working fix: oa-closefd ptrace sweep at takeover start drops the
inherited fds; SET_MASTER then succeeds and drm_init=1 boots to
skin (fbdev fallback composites fine under KMS). Hot reload fixed
the same day: runtime reload/stop/unload now drive the quiesce
gate synchronously (bounded wait + post pump in core/module.c) —
previously the transaction aborted on first -EAGAIN and wedged at
cleanup_pending. KMS present: 4.9 fb_cmd2 has fb_id FIRST (ours
didn't); dumb SETPLANE on plane 55 works only at dst=src=1920x1080;
NDAL GEMs ENOSPC at plane check; dumb mmap EINVALs in all forms
(driver never registers a vma offset; vendor never mmaps dumb) —
oa-dummap kernel module (remap_pfn_range on CMA phys) is the route.
VIU latch: stock trace (oa-trace on ndp_drm_crtc_set_dp_source_ioctl)
shows close 0x0e -> connect 0x02/0x07, plane 0x37, tail 0x1234abcd,
physY 0x01791d68; handler routes 2/7 to _VIU_CheckReconnect ->
NDP_ExtSrc_ChangeInput, display submits (0/1/9/10) to KER_FR2IP.
Our outgoing connect now matches stock on code (info[3]) and plane
(pinfo[0], raw full G_EXT struct); the G_EXT handler only fills
geometry + word0 + tail magic (physY/devctx in stock are uninitialized
caller stack, not kernel state) and the latch target lives in
ndp_SRC_ConnectInfo (+0x1c flag/+0x20 source/+0x24 path), populated by
the HDMI/extin V4L2 s_input handlers before NDP_ExtSrc_ChangeInput.
Our process does not populate that state, so code 7 returns without
changing the VIU mux. Kernel owners now exist (SOURCE-LATCH section):
`oa-viu` /dev/oa-viu exposes connect-info snapshot/write plus direct
NDP_ExtSrc_ChangeInput/NDP_VIDEO_SET_DP_SOURCE calls (`oa-viuctl`
drives it; HDMI port source ids 12..15 observed in ntkndphdmi);
`oa-dummap` /dev/oa-dummap maps dumb GEM phys and resolves phys via
drm_gem_object_lookup + ndp_drm_gem_phyical_addr_device, wired into
mod_display with fbdev fallback. Source HAL now covers the raw 420B
send (fake records payload, firmware-correct type→code assertions);
source fetch is single-shot like stock. Quiesce wait is bounded to
100 ms without pumping posts so ABI 3 gate tests stay green. Offline:
make check green except pre-existing check-ui-skin; qemu harness 12/12
(2026-12-15 later, incl. real Omarchy intro) with new oa-viu/oa-dummap
mockdev contracts. On-TV stock read-only check:
oa-viu loaded and oa-viuctl conn/desc confirmed connect-info (+1c flag,
+20 source=0xf, +24 path=0, +4c prev=0xf) and desc0 (w0=7, w1=0x37,
tail=0x1234abcd). oa-dummap insmod oopsed in kallsyms_lookup_name
because the build tree's KPROBE_EVENT/TRACING/TRACEPOINTS config had
inflated struct module to 0x240 (stock 0x200); fixed build recipe
(historical headers: KALLSYMS stripped from generated autoconf.h/
auto.conf, KPROBE_EVENT/TRACING/DEBUG_SPINLOCK off) + rebuilt modules
(0x200, relocs 0xe8/0x1e8, matches stock .ko) now load/unload clean
on the set (oa-viu read-only conn/desc probes correct; oa-dummap
load/open/unload clean; zero oopses; staging removed; stock PIDs
unchanged). All six built modules (`oa-peekpoke`, `oa-scan`,
`oa-trace`, `oa-drmmaster`, `oa-dummap`, `oa-viu`) were rechecked
together on-TV 2026-12-15: each insmod rc=0 (Live in /proc/modules,
underscore names), safe init/probe, rmmod rc=0, zero oopses, PIDs
2222/1773 and uptime unchanged, staging removed. oa-dummap
valid-handle PHYS verified on-TV 2026-12-15:
vendor drm_gem_object_lookup takes drm_file* (not drm_device*; ker0
0x8040f170 uses filp->table_lock +0x44/object_idr +0x1c); vendor
struct file stores private_data at +0xb4 (drm_open 0x8040dea0,
drm_read 0x8040e19c), drm_file->filp +0x54, file->f_op +0x14,
fops->open +0x30 = drm_open. Module validates fops->open and
private_data->filp, then resolves 32x32 CREATE_DUMB handle=1 to
phys=2c0a0000; oa-dummap phys mmap readback 0 mismatches; non-DRM fd
EINVAL; bad handle ENOENT; rmmod clean, no oops, PIDs/uptime
unchanged. Full /proc/kallsyms scan while oa-viu is loaded still
oopses; clean after rmmod. Build recipe/known issues:
tools/boot/kernel/README.md. Earlier "full struct ENOENT /
20B accepted" and "drm_init=1 hides skin" claims are superseded.

UI-ENGINE (key_ex plumbing, PRESS forwarding superseded by the long-press
entry above): kind-aware skin key forwarding added
(PRESS/REPEAT/RELEASE+ts via optional key_ex; legacy PRESS-only preserved).
Owner flagged prior ui_omarchy details as partly hallucinated — re-derive
from pinned upstream piermark/omarchytv 556a9d95 (2.24.0), not the 2.13
snapshot. Verified by skin-selection + quiesce rc=0. No on-TV evidence.

GELUID-DIALOG-2026-12-11 (bouquet name query): queryNameInBouquetEntries
fallback ladder + selected-name eclipse/static resolution recovered and
implemented in fastscan_defaults. Pinned by check-fastscan-defaults.
ARM test `9b4174fc…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (bouquet selection predicates): Fransat mode/range
matrix with 0x71 side effect, Tivibu 4K-dependent id rule, update gating
asm-recovered and implemented in fastscan_defaults. Pinned by
check-fastscan-defaults. ARM test `07e1b329…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (processFransatBAT flatten): ECN vector clear +
counter reset + verbatim descriptor-entry appends recovered and implemented
in fastscan_defaults. Pinned by check-fastscan-defaults. ARM test
`d97565d7…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (threadMain bouquet branch): Fransat/Tivibu
processed-flag asymmetry + keeper/byte198 gates asm-recovered and
implemented in fastscan_defaults. Pinned by check-fastscan-defaults.
ARM test `df24c963…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (home-frequency predicates): Polsat list scan +
Tivibu hardcoded table (<1000 kHz tolerance) and queryBouquetName copy
semantics asm-recovered and implemented in fastscan_defaults. Pinned by
check-fastscan-defaults. ARM test `edc8f2c3…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (ECN accessors/searches): 8-byte BE entry layout
+ 12-bit ECN, count formula, collect-all Fransat/Tivibu searches
asm-recovered and implemented in fastscan_defaults. Pinned by
check-fastscan-defaults. ARM test `6d179518…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (BAT builders/clears): Fransat count-only clear
vs Tivibu full reset, ECN complete-masking, per-subtable logical→nordig
append order asm-recovered and implemented in fastscan_defaults. Pinned
by check-fastscan-defaults. ARM test `3e0ce646…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (finder constructor defaults): scalar defaults
(country −1, starts 1000, bytes 1a8/1a9=1, versions −1) + wiring recovered;
implemented oa_fastscan_finder_state_init. Pinned by check-fastscan-defaults.
ARM test `87d9c32e…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (Fransat linkage/mark gating): mark-complete
scans (Fransat/Tivibu counters), linkage append entry + row constants,
initialise short-circuit chain asm-recovered and implemented in
fastscan_defaults. Pinned by check-fastscan-defaults. ARM test
`6b300c10…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (parse variants): Polsat do-while/0xffff-skip,
Fransat/Tivibu row builders + scrambled-flag helper + tail reset
asm-recovered and implemented in fastscan_defaults. Pinned by
check-fastscan-defaults. ARM test `8ae3b8b2…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (parse-from-SDT/FST): entry-building transforms
(word14 type paths, free-to-air flag bit, broadcast kinds) asm-recovered
and implemented in fastscan_defaults; initialise thread leg documented.
Pinned by check-fastscan-defaults. ARM test `e0be81aa…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (finder completion/FST/SDT): completion sub-legs,
FST version [1,31] + per-entry broadcast semantics, SDT Fransat/Tivibu/
generic branches asm-recovered and implemented in fastscan_defaults.
Pinned by check-fastscan-defaults. ARM test `d7a5b586…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (threadMain timeout/SDT): 20000-unit timeout
selector (NORMAL/LINKAGE/COMPLETION/RESET label flow) + SDT version
decision asm-recovered and implemented in fastscan_defaults. Pinned by
check-fastscan-defaults. ARM test `57f3996f…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (threadMain inner dispatch): msg-type map,
TS-status gate/actions, BAT/FST/SDT gates, NIT acceptance (tid/onid/
home-freq), NIT exit condition asm-recovered and implemented in
fastscan_defaults. Pinned by check-fastscan-defaults. ARM test
`f50a5a85…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (finder thread lifecycle): addService append
modeled; terminate/wait/threadMain structure documented (queue +0x1d4,
thread +0x1d0, msg word 0x13efbf0); setNITFilter/lockInProgress empty
stubs. Pinned by check-fastscan-defaults. ARM test `d244461f…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (finder state surface): checkSiComplete gate/
sticky SDT predicate, setCountry/setInScanning stores, SDTVersion stub
asm-recovered; implemented oa_fastscan_finder_state + helpers. Pinned by
check-fastscan-defaults. ARM test `68ea6a2e…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (LCN fallback selection): attempt ladder
(logical/nordig fetches in order) + nordig 3-char country gate recovered;
implemented oa_fastscan_nit_select_lcn / country_matches. Pinned by
check-fastscan-defaults. ARM test `8e4ccc47…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (processNIT remaining legs): polsat channel
step, LCN/HD apply loops, TSEntry push condition (fresh/service only)
recovered and implemented in fastscan_defaults. Pinned by
check-fastscan-defaults. ARM test `548600fa…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (processNIT/TivibuBAT decisions): LNB gate,
frequency window [3001,6999], modulation code, getPolsatServiceRequired
match-index, Tivibu clear-copy — asm-recovered and implemented in
fastscan_defaults. Pinned by check-fastscan-defaults. ARM test
`8e83e9a5…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (useDefaultFransatServiceDetails decisions):
ECN getters/TS-word/Service mapping asm-recovered; implemented
oa_fransat_use_default_details (ts hook caller-side). Pinned by
check-fastscan-defaults. ARM test `92ad5c4b…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (useDefaultServiceDetails decisions):
per-entry name/flags/polsat-skip recovered asm-verified; mapType +
isFastScanNetwork (mask 0x18800c, ids {2,3,15,19,20,26}) modeled.
Implemented common/fastscan_defaults. Pinned by
check-fastscan-defaults. ARM test `ffa2090f…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (fastscan default preferences):
setDefaultFastScanSatellitePreferences recovered (antenna/country/
language branches -> selected slots); implemented
oa_satellite_fastscan_default_preferences. Pinned by
check-satellite-info. ARM mod_settings `036cb9f3…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (adder name pools): resolved — every pool
word is 0x12f5cda with no reloc fixes and plain-strlen append; pools
broken in this build, DB/RW names are the intent. No code change.

GELUID-DIALOG-2026-12-11 (default transponder rows): 2085 rows
extracted from all 71 adders; non-GCC set reproduces saved
SatTxTable exactly (1364) except one TurkSat row (firmware Kept).
Generated common/default_transponders + oa_default_install_adder.
Pinned by check-default-transponders incl. saved-DB probe. ARM test
`218fa882…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (default satellite preferences): country-
gated Turksat/Thor slot defaults + fast-turn-on bool recovered;
implemented oa_satellite_index_for_name/apply_default_preferences/
fast_turn_on. Pinned by check-satellite-info. ARM mod_settings
`c982a815…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (lookupLNBForSatellite core): orbital
loop + candidate break + check/action hooks asm-recovered (CA
leg caller-side); implemented oa_lnb_lookup_for_satellite.
Pinned by check-lnb-info. ARM mod_settings `8f4c5082…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (removeSatelliteWithId cascade): helper
cascade asm-recovered (errors 5/9/10/0x11/0x12 by selected/
services/transponder state); implemented oa_satellite_helper_remove
(service leg caller-supplied). Pinned by check-satellite-db. ARM
mod_settings `175a3ed1…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (selected-satellite slots): prefs slot
array (16xint32 blob) + remove-adjust loop recovered;
implemented oa_satellite_selected_* parse/serialize/adjust.
Pinned by check-satellite-info. ARM mod_settings `e2b0388c…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (transponder helper wrappers): satellite
gate (error5), reference-removal refusal (error8) + forced field
clearing recovered; implemented oa_transponder_helper_* +
satellite find/get-with-id. Pinned by check-satellite-db/info.
ARM mod_settings `af02dc28…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (satellite helper modify): helper
validation (id-1 -> error5, dangling reference -> error4)
recovered; implemented oa_satellite_helper_modify +
satellite find/get-with-id. Pinned by check-satellite-db/info.
ARM mod_settings `26c2a341…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (transponder satellite collect):
getTranspondersWithSatelliteId recovered; implemented
oa_transponder_count/collect_with_satellite_id (helper-level
remove/lookup cascades bottom out in external legs, documented).
Pinned by check-transponder-info. ARM mod_settings `0281893e…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (TransponderConfiguration ops): add
cap5000/error1, guarded modify, remove (dead OAD scan, UB miss
modeled safely), clear-no-dirty, already-exists recovered;
implemented oa_transponder_list_* ops. Pinned by check-
transponder-info/check-transponder-db. ARM mod_settings
`cc76850a…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (SatTxTable provider): record->info
conversion + read/write transaction semantics recovered;
implemented common/transponder_db read/write. Pinned by
check-transponder-db (saved 1364-row probe). ARM test
`ddb7f4a0…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (LNB defaults-for-satellite):
getBand ranges + reference-transponder defaults fetch recovered
(miss -> band 3); implemented oa_lnb_band_for_frequency +
oa_lnb_apply_defaults_for_satellite over transponder_info.
Pinned by check-lnb-info/check-transponder-info. ARM
ui_vendor `0b896517…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (int-keyed RF producer): cached-channel
chain recovered to ServiceList/helper boundary (terrestrial key
= channelNumber, default network 0x11); implemented
oa_ts_channel_number. Pinned by check-ts-address. ARM ui_vendor
`f3594682…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (network-type selection): getNetworkType
validated set + selectHelper mask order recovered (concrete
AnyNetworkHelper fills absent from extracted corpus);
implemented oa_ts_network_type/oa_ts_select_helper_kind.
Pinned by check-ts-address. ARM ui_vendor `f598daee…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (RF inverse producer): TS->RF chain
recovered to MultiNetworkHelper dispatch (concrete helpers not
exported); implemented oa_ts_rf_from_address as converter-
inverse producer with LNB-id recovery. Pinned by check-ts-
address roundtrips. ARM ui_vendor `9030246d…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (TS dispatch consumer):
getChannelConfiguration branch order recovered (terrestrial >
cable==4 > satellite > analogue8 > default); implemented
oa_ts_get_channel_configuration as production entry. Pinned by
check-ts-address. ARM ui_vendor `24566bc0…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (SatelliteConfiguration ops): add
(cap100/error2, forced -1 words)/modify/remove/clear/next-id
and with-id/name queries recovered (stock modify/remove miss
is OOB-UB, modeled safely); implemented satellite_info/db ops.
Pinned by check-satellite-info/check-satellite-db. ARM
mod_settings `baeba150…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (SatTable write + v2): storage/wrapper
write semantics recovered; oa_satellite_db_write_all +
gated settings.satellite v2 write_all/flush (EROFS readonly).
Pinned by check-satellite-db/check-settings-satellite. ARM
mod_settings `7c1c28fd…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (settings.satellite v1): SatTable
adapter published by mod_settings (held-list read/at-index/id_at,
vendor error 7). Pinned by check-settings-satellite. ARM
mod_settings `c4cf4cc7…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (SatTable provider): NovoSatelliteInfo
0x6c layout/columns/defaults, SatTable read and
getSatelliteAtIndex error-7 semantics recovered; implemented
common/satellite_info + read-only common/satellite_db. Pinned
by check-satellite-info/check-satellite-db. ARM tests
`d5fa7954…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (LNB satellite queries):
getLNBsWithSatelliteId/getTunerTypeForLNBWithId/index-chain
recovered (incl. the m_id=-1 fallback quirk); implemented
oa_lnb_count/collect_with_satellite_id, oa_lnb_get_tuner_type,
oa_lnb_get_with_satellite_index. Pinned by check-lnb-info. ARM
ui_vendor `54f97ece…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (settings.lnb v2): gated write_all/flush
appended to the v1 prefix (EROFS while settings.readonly=1,
clean flush returns 1 without DB access, dirty cleared on
success). Pinned by check-settings-lnb. ARM mod_settings
`388c2eeb…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (LNB write path): BEGIN/DELETE/sync/
INSERT/COMMIT write semantics recovered (storage always
returns 0; wrapper dirty-clear dead); implemented
oa_lnb_db_write_all with rollback + errno reporting. Pinned by
check-lnb-db. ARM mod_settings `66830d65…` (no on-TV evidence;
settings.lnb v1 stays read-only).

GELUID-DIALOG-2026-12-11 (LNB table ops): ApplicationLNB-
Configuration add/modify/remove/clear/next-id/at-index recovered
(mex-assigning add capped at 20/error 3, dirty-on-change modify,
unused remove bool); implemented oa_lnb_list_* ops + dirty
field. Pinned by check-lnb-db. ARM mod_settings `d7dc0c1a…`
(no on-TV evidence; not yet exposed over settings.lnb v1).

GELUID-DIALOG-2026-12-11 (satellite TS LNB fetch): converter
@0xf0d2d0 asm-verified (LNB id = RF+0x20, w7 = LNB+0x3c, miss
keeps -1); implemented oa_ts_from_rf_details_lnb over a held
snapshot. Pinned by check-ts-address. ARM ui_vendor
`ecbe92f7…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (settings.lnb wiring): mod_settings now
publishes settings.lnb v1 over common/lnb_db (held-list
read_all/count/get/get_with_id/release, negative errno on DB
failure, vendor 0/6 lookup, no schema sync; same hold/quiesce
lifetime as settings.hotel). Pinned by check-settings-lnb. ARM
mod_settings `70cb33bb…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (LNB SQLite provider): db_tables[25] =
LNBTable binding, read/template/getNextRow semantics and error
0/6 lookup recovered; implemented read-only common/lnb_db.c +
oa_lnb_find_index/get_with_id (no vendor schema sync). Pinned by
check-lnb-db/check-lnb-info. ARM ui_vendor `f501a6f7…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (LNB helper fetch): getLNBWithId chain +
23-column SQLite map recovered (TS word7 = m_satellite_id);
implemented column table in common/lnb_info.c. Pinned by
check-lnb-info. ARM ui_vendor `160cfe5e…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (LNB fetch): NovoLNBInfo defaults recovered
(band-type freq words, +0x3c sentinel = TS word7 source);
implemented common/lnb_info.c, converter word7 defaults −1.
Pinned by check-lnb-info. ARM ui_vendor `1221a637…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (TS name mapping): packed designation
formatting + D/K/S/Z band/channel extraction recovered; wired as
oa_ts_from_rf_details_ex (UK/fullband terrestrial paths). Pinned
by check-ts-address. ARM ui_vendor `45c6ea1f…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (TS-address provider): fill chain recovered
(EASI RF details -> 4 converters, cable mod table); implemented
common/ts_address.c + signal-screen config entries. Pinned by
check-ts-address. ARM ui_vendor `7561d1c4…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (transponder delete): delete flow
recovered (last-entry refusal, confirm gate, Polsat/helper
removal, reference second-confirm); implemented in
common/transponder_edit + list Right-key arm/remove. Pinned by
check-transponder-edit. ARM ui_vendor `3ba658b5…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (transponder edit): TransponderEditDialog
recovered (freq/pol/sym fields, pol label sets, save dispatch);
implemented common/transponder_edit.c + SCREEN_TP_EDIT with
settings-backed list persistence. Pinned by check-transponder-edit.
ARM ui_vendor `cd6a3678…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (satellite auto-search): progress dialog
recovered (no SettingItems; welcome/percentage/scanning builders,
scan dispatch, result codes); implemented
common/satellite_autosearch.c. Pinned by check-satellite-autosearch.
ARM ui_vendor `ba7e6615…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (antenna-dialog internals): Direct/
Diseqc/Unicable deepened by parallel recovery (timers, save
masks, per-port vectors, Unicable 7-slot masks/gates/persistence);
integrated into common/antenna_dialogs. ARM ui_vendor
`b918fa40…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (antenna dialogs): Direct/Unicable/
DiseqcSwitch structure recovered (Direct mask branch, Diseqc
port rows, Unicable slot labels — values deferred); implemented
common/antenna_dialogs.c + SCREEN_ANT_DIALOG. Pinned by
check-antenna-dialogs. ARM ui_vendor `5ce548ee…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (channel-list USB): export/import flow
recovered (drive/channel gates, Philips numbered filenames,
sync, reset-on-import); implemented common/usb_channel_list.c +
SCREEN_USB_OP (destructive steps log-only). Pinned by
check-usb-channel-list. ARM ui_vendor `ea9794a0…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (clear service list): navmsg 0x4e flow
recovered (recording bail, two prompts, clear sequence);
implemented common/clear_services.c + SCREEN_CLEAR_SERVICES
(destructive steps log-only). Pinned by check-clear-services.
ARM ui_vendor `e75bf33e…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (Polsat transponders): navmsg 0x87 chain
recovered (edit-mode TransponderListEditDialog, home-transponder
feed, column titles); implemented common/transponder_list.c +
SCREEN_TRANSPONDER_LIST (config-driven). Pinned by
check-transponder-list. ARM ui_vendor `9b529a84…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (SATCODX): navmsg 0x3f chain recovered
(ready-gated navigator, index-based upload/display dispatch);
implemented common/satcodx.c + SCREEN_SATCODX. Pinned by
check-satcodx. ARM ui_vendor `3711c7e9…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (dual satellite cable): navmsg 0x3e chain
recovered (multi-tuner gate, SINGLE/DUAL box, info texts, 0x22
network-type toggle, result dispatch); implemented
common/sat_cable.c + SCREEN_SATCABLE. Pinned by check-sat-cable.
ARM ui_vendor `1e71d97e…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (antenna installation): navmsg 0x3c chain
recovered (type-word dispatch Direct/Unicable/DiSEqC/AutoSearch;
ANTENNA_TYPE + VERSION gated choice rows); implemented
common/antenna_type.c + SCREEN_ANTENNA. Pinned by
check-antenna-type. ARM ui_vendor `95a942dc…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (satellite list): navmsg 0x3b target
recovered (SatelliteListDialog columns/formatters, tuner-config
feed); implemented common/satellite_list.c + SCREEN_SATELLITE_LIST
(config-driven). Pinned by check-satellite-list. ARM ui_vendor
`55ec0a79…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (satellite settings): SatelliteSettings-
Dialog recovered (0xa6->0x3d chain, 4 gated rows, dispatch
0x3b/0x3c/inline/0x3e/0x3f); implemented common/satellite_settings.c
+ SCREEN_SATELLITE. Pinned by check-satellite-settings. ARM
ui_vendor `0c461461…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (PIN change): doCGVPasswordChange flow
recovered (no-PIN no-op, PasswordDialog gate results, NEW/CONFIRM
entries, atoi-per-char 4-digit compare); implemented
common/pin_change.c + SCREEN_PIN_CHANGE. Pinned by
check-pin-change. ARM ui_vendor `936d6bce…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (Fransat menu): FransatMenuDialog recovered
(5 ungated rows + navigator dispatch to parental/system/channel-
list/CAS/upgrade); implemented common/fransat.c + SCREEN_FRANSAT.
Pinned by check-fransat. ARM ui_vendor `2d5d5a23…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (TKGS settings): TkgsSettingsMenuDialog
recovered (5 rows, mode values, downloaded gate, navmsg/reset
dispatch, scan suppression); implemented common/tkgs_settings.c +
SCREEN_TKGS. Pinned by check-tkgs-settings. ARM ui_vendor
`e7bface7…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (first-time installation): FTI navigator
recovered (PIN gate results, 3 prompt variants, 0x28 destructive
reinitialise); implemented common/first_install.c +
SCREEN_FIRST_INSTALL (OK log-only, never reinitialises). Pinned by
check-first-install. ARM ui_vendor `d3ec73d8…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (network search): NetworkInstallationMenu-
Dialog recovered (3 rows, satellite double-flag gate, dispatch
5/6/manual); implemented common/network_search.c +
SCREEN_NETWORK_SEARCH. Pinned by check-network-search. ARM
ui_vendor `6bc04780…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (auto search): AutoInstallationMenuDialog
recovered (4 type items, gates, country ordering, DIXONS literals,
SearchType dispatch 0/1/3-6/7); implemented common/auto_search.c +
SCREEN_AUTO_SEARCH. Pinned by check-auto-search. ARM ui_vendor
`6aa36b49…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (installation settings):
InstallationSettingsMenuDialog recovered (2 binary rows, gates, vt
setters); implemented common/installation_settings.c +
SCREEN_INSTALLATION_SETTINGS with toggle+persist. Pinned by
check-installation-settings. ARM ui_vendor `99cb526c…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (manual-search screen): SCREEN_MANUAL_SEARCH
renders Box A rows (all-present defaults, dut labels); MANUAL_SEARCH
and gated FINE_TUNE entries wired. Frequency/slidebar/tuning
deferred. Pinned by ui_settings_rows. ARM ui_vendor `9e256a11…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (fine-tune/manual catalogue):
doNavigateFineTuneMenu gate (analog 0xff + two vt checks else
prompt) and ManualInstallationDialog's five gated selection boxes +
initial-selection mapping (incl. type-4 quirk, DIXONS overrides)
recovered; implemented common/manual_search.c. Screen is next
slice. Pinned by check-manual-search. ARM unchanged.

GELUID-DIALOG-2026-12-11 (signal information):
SignalInformationSelectionDialog recovered (navigator preconditions,
glyph/title, TS label formats per delivery type, frequencyToString
range/template, Select->SignalInfoWindow timer). Implemented
common/signal_info.c + SCREEN_SIGNAL_INFO (placeholder TS values,
no provider yet). Pinned by check-signal-info. Also WPS PIN
leading-zero rejection fix. ARM ui_vendor `fa2ed14c…`, network
`a969f42e…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (paired-DB persistence): vendor DB is
/conf/BTPairedDevicesDB.xml (full schema + COD mode predicate
recovered); implemented common/bluetooth_db.c + provider load
(wins over config seeds) / save-on-pair. Pinned by
check-bluetooth-db/provider. ARM bluetooth `525770f1…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (BT close ops): AvClose entry-byte + 0x2be
retry×11, HhClose+SecRemoveDevice, SecRemove+HhRemoveDev recovered
and implemented; provider disconnect wired. Pinned by
check-bluetooth-hal/provider. ARM bluetooth `fd2ce3d3…`,
ui_vendor `419c69f1…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (installation Select routing):
DialogNavigator::handleInstallationMenuResult @0xd124f4 fully
recovered (navigate arms + log codes, navmsg satellite/network arms
gated by navigator bytes, recording-busy prompt, USB probe).
Implemented oa_installation_menu_action() + tab-3 Select logging;
sub-dialogs deferred (no RF). Pinned by check-installation-menu.
ARM ui_vendor `d79fccbf…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (BT HAL): EASI BT resolves to libbsa BSA
ops via ICE wrappers (DiscStart param mode/cb/20s, discovery record
COD+name skip rules, SecBond/AvOpen/HhOpen layouts, ops-enable
bring-up). Implemented common/bluetooth_hal.c + OA_SVC_BLUETOOTH v2
(discovery/pair/connect). Pinned by check-bluetooth-hal/provider.
ARM bluetooth `4a18da45…`, ui_vendor `eb2bd942…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (BT select screen): OA_SVC_BLUETOOTH v1
provider (config-driven prefs/lists, connect -ENODEV) +
SCREEN_BLUETOOTH_SELECT (Geluid BT row / System DEVICE_SETTINGS
entries, enable toggle, dynamic device names). Pinned by
check-bluetooth-provider + settings tests. ARM ui_vendor `5414f17a…`,
bluetooth `0e0b37be…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (cmd4 dead path): CBServer cmd4's callback
global has no writer in aurora.elf or linked libs (only the onTransact
read) — stock firmware acks and drops cmd4 WPS events; completion
flows via synchronous Connect replies + ICE task callbacks. FROST
codes recorded. No code change that slice.

GELUID-DIALOG-2026-12-11 (BT select recovery): BluetoothDeviceSelect-
Dialog mapped (mode 0 audio/1 remote, DISABLED/ENABLED selection from
UserPreferences, paired list via EASI BT vt+0x38 getPairedDevices,
discover button + options dialog). EASIBluetoothInterface vtable
59 slots recorded. Implementation (OA_SVC_BLUETOOTH + screen) is the
next slice; analysis-only here.

GELUID-DIALOG-2026-12-11 (WPS session flow): StartWPS type map
corrected (1=PIN display+local PIN generation, 2=PBC task);
WPS_Init 0x2c + WpsAbort 0x24 implemented; provider wps_start follows
vendor order (init -> connect-by-pb/pin on "eth1") and records
session state. Pinned by check-network-bwl/provider. ARM network
`1950ac4d…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (WPS connect replies): PrivctrlBwlWpsConnect-
ByPb/Pin copy reply CString to caller buffer (Pb writes only
name+a+Int32(outLen); second string arg dropped by vendor).
Signatures corrected behind OA_SVC_NETWORK v6, byte-pinned. ARM
network `9e623050…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (WPS session): BRCM_StartWPS type dispatch
(2=PIN thread,1=PBC), PrivctrlBwlWpsStart writes Init handle (0x2f),
WpsAbort 0x24 implemented; OA_SVC_NETWORK v5 session state
(local-call driven, cmd4 event decode deferred). Pinned by
check-network-bwl/provider. ARM network `f0b4aa13…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (event registration): CB server recovered
(NPCServerInterface("COM.NVT.PRIVSERVER.CB",5) in PLAT_PRIVCTRL_Init;
onTransact cmds1-4 → gpfn callbacks + flag ack). Implemented as
vtable slot-2 shim in common/network_bwl behind OA_SVC_NETWORK v4
register_event; fake-libnpc dispatch/ack pinned. ARM network
`a4d03f7e…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (remaining BWL ops): GetLinkStatus 0x22,
GetConnectedInfo 0x2b, GetCredential 0x2a, GetSupAuthStatus 0x23,
DisconnectAp 0x1f, IsPresent 0x27, WpsStart 0x2f (writes Init handle),
WpsConnectByPb 0x25/ByPin 0x26, SetAp 0x2e implemented behind
OA_SVC_NETWORK v3; fake-libnpc byte tests pin layouts. ARM network
`fc33725c…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (BWL client): PLAT_PRIVCTRL_BWL ops
Init/Up/Down/IsUp/Scan/GetNum/GetResults/Connect implemented in
common/network_bwl over libnpc (dlsym, opaque NPCParam, client
COM.NVT.PRIVSERVER/0; cmds 0x15/0x16/0x21/0x20/0x1c/0x1d/0x1e/0x2d);
OA_SVC_NETWORK v2 scan/connect/is_up with lazy Init+Up. Fake-libnpc
byte tests pin layouts. ARM network `f4a00237…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (WiFi HAL chain): dialog→NovoNetworkSettings
→EASIWiFiInterface (37 slots)→WiFiController/IceWiFiIF→ICE_WiFi*
(sysctl/ifconfig, BRCM/RALINK/MTK)→PLAT_PRIVCTRL_BWL_*→
CNPCPrivCtrlClient NPCParam transacts (BrcmInit 0x15, BwlScan 0x1c)
→libnpc.so NPCClientInterface::transact→stock daemon. Next: BWL ops
behind OA_SVC_NETWORK. No code change in that slice (docs/analysis).

GELUID-DIALOG-2026-12-11 (WiFi HAL contract): connectivity object is
NovoNetworkSettings (vtable @0x150d1b0: selected-device pref,
device array/count, dongle/WPS/direct predicates, updateIPSettings)
delegating to a WiFiHelper sub-object; no WiFi symbols in libNDAL3 —
HAL boundary is a daemon socket, not yet recovered. Dated DB:
selected device 0, wifi profile saved, wake-on 1. mod_network now
falls back to those settings currents. ARM network `e10f1a8b…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (EQ presets): hwprofile preset band tables
recovered (AudioSettings/EqualizerSettings/<Mode>, type-5 inline
ints): Music 6,3,-3,4,6; Movie 5,4,4,-4,-4; Speech -5,-5,3,3,5;
Flat 0s; Classic 5,2,-2,3,5. oa_eq_band_display returns real presets
(was modeled 0). Pinned by check-equalizer. ARM ui_vendor `c6daf7fa…`
(no on-TV evidence).

GELUID-DIALOG-2026-12-11 (Netwerk tab + provider): IPMultipleDevice-
SettingsDialog catalogue (@0xe738cc; slot3=WPS_EASY_SETUP resolved
from instructions) in common/network_dialog + resolver; new
mod_network provider (OA_SVC_NETWORK v1, config-driven state/devices
with vendor filtering, no HAL); ui_vendor tab 2 completes the
0->1->2->3->4 chain (structural paint, provider-backed edits).
Pinned by check-network-dialog/provider + settings tests. ARM
ui_vendor `f94a0c32…`, network `bf3f7ee7…` (no on-TV evidence).
Deferred: WiFi HAL flows (scan/WPS/speed/clear), BT select.

GELUID-DIALOG-2026-12-11 (AI-sound modal): onRightLeftPress @0xe1b5e0
gates ids 1/7 edits behind AutoMessagePrompt when the AI latch
(this+0x542) is set and source is TV (id1: Left-from-1/Right-from-4;
id7: always); 0x28 confirms (latch cleared), else edit aborts.
Implemented arm/confirm/cancel in ui_vendor (latch assumed set,
source==TV assumed; prompt pixels unrecovered). Pinned by
ui_settings_text. ARM ui_vendor `3490bb1c…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (equalizer + reset; tab 2 deferred):
EqualizerSettingsDialog catalogue (@0xec3555; MODE 6 values, 5 band
sliders −12..12, USER-only band edits per updateBand gate) in
common/equalizer_dialog; SCREEN_EQUALIZER in ui_vendor (mode persist,
band edits in USER mode, blob persist deferred); RESET runs modeled
resetSoundSettings subset. Tab 2 catalogue recovered (8 slots,
connectivity-state gates) but unimplemented — no WiFi provider in
tree. ARM ui_vendor `258917aa…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (Installation tab): InstallationSettingsList-
Dialog catalogue (@0xd2a5cd; outer predicate + 15 gated slots +
appended FIRST_TIME_INSTALLATION) in common/installation_menu +
resolver; ui_vendor tab 3 (16-row nav, 16 tab-4 labels; overflow
below panel deferred). Pinned by check-installation-menu + settings
tests. ARM ui_vendor `b6d49b0a…` (no on-TV evidence). Deferred: tab 2,
installation sub-flows, modal/EQ/reset/BT flows.

GELUID-DIALOG-2026-12-11 (System tab): showSubMenu @0xd6f140 maps tabs
0..4 (2=IPMultipleDevice wifi-gated, 3=InstallationSettingsList);
SettingsListMenuDialog catalogue (@0xeacde5, 12 button rows) in
common/system_menu + resolver; ui_vendor tab 4 (Right from Geluid tab
bar, 12-row nav, 12 tab-3 labels). Tabs 2/3 clamp unbuilt. Pinned by
check-system-menu + settings tests. ARM ui_vendor `000b695a…` (no on-TV
evidence). Deferred: EQUALIZER/RESET, BT select, ids 1/7 modal.

GELUID-DIALOG-2026-12-11 (advanced sub-dialog): AdvancedSoundSettings-
Dialog catalogue recovered (@0xe0ea24, 10 slots; bass −6..6, hpvol
0..100, balance range via EASI) in common/advanced_sound + resolver;
SCREEN_ADVANCED_SOUND in ui_vendor (Select on ADVANCE_SETTINGS,
structural paint, 16 tab-2 texts, Left/Right edit+persist, lineout
row via audio_source v2 setter). Pinned by check-advanced-sound +
settings tests. ARM ui_vendor `663783a8…` (no on-TV evidence).
Deferred: EQUALIZER/RESET flows, BT select, ids 1/7 modal, other tabs.

GELUID-DIALOG-2026-12-11 (currents + editing): live currents from the
settings service (9 mapped columns, catalogue-validated, dated-DB
defaults fallback) with centered re-render; Left/Right on focused
Geluid rows cycles values (wrap) + persists, AUDIO_DELAY slider
0..250 (0xfa arg assumed); tab-bar focus sel=-2 switches tabs.
Ids 1/7 modal flow and Select sub-dialogs deferred. Pinned by
ui_settings_rows/text. ARM ui_vendor `6bf182cd…` (no on-TV evidence).

GELUID-DIALOG-2026-12-11 (labels/values paint): 22 tab-filtered text
entries (storage 39); origins from shared row resources (labels x49/79
y=row_y-2, values centered x=577 by shipped font7 advance — "Uit" 48
reproduces fitted Beeld x=553 — y=row_y-3, delay digits font16 x659);
dut strings via langprofile probe, currents from dated settingsDB.
Pinned by ui_settings_text. ARM ui_vendor `1fe8abaf…` (no on-TV
evidence). Remaining: live provider currents, value editing, other tabs.

GELUID-DIALOG-2026-12-11: SoundSettingsDialog catalogue recovered
(initialiseFields @0xe1a2f0; 14 slots ids/types/labels/values/gates,
AVL/surround alternates) in common/geluid_dialog + resolver; ui_vendor
tab state (Left/Right switch, ui.settings_tab/settings_geluid),
structural paint (focus/chevrons/AUDIO_DELAY slider), 12-row nav.
Labels/values paint deferred (no capture). Pinned by check-geluid +
ui_settings_rows/text. ARM ui_vendor `063740fd…` (no on-TV evidence).

EARPHONE-EVENT17-2026-12-11 (lineout toggle surface): ICE setter
contract implemented on oa_audio_source_iface v2 (appended
set/get_lineout_headphone; published v2): best-effort persist via
settings service, shortcut/full vendor path (teardown, HPVol char
'd', mode select incl. so3+!EP neither-call, setup, finished=1);
CLI audio-source-lineout[-state]. Pinned by check-audio-source +
check-control. ARM module `9753818b…`, app `6c750965…` (no on-TV
evidence). Geluid dialog UI itself remains open (TODO interactive
remainder).

EARPHONE-EVENT17-2026-12-11 (setter runtime caller): toggle path
recovered JS nebula binding @0x127eb98 -> NEBULA C API -> Nebula facade
(vtable+0x134) -> NovoSoundSettings::enableDigitalAudioLineoutHeadphone
-> EASI -> ICE setter. Boot and runtime paths both end finished=1, so
lineout_finished=1 modeling is correct; toggle surface lands with the
sound-settings UI (none in openaurora yet). ARM `c96014cd…` (no on-TV
evidence; comment-only code change).

EARPHONE-EVENT17-2026-12-11 (plugin post-params(16)): case 0x10 decoded
(@0x78cc60..0x78cd90). Static profile words drive stores; gates here:
NTSMode off (no devprofile file), DTSVirtualX off (swprofile type-5
inline 0), DAP word18=5 outside 1..4. SurroundSoundPara bytes and
+0x4d8-from-block-words reproduced in postparams16_step; case-15 +0x48
now (so==4?0:word6). Pinned by check-audio-source. ARM `1eb65eca…`
(no on-TV evidence). Deferred: setter runtime UI caller (superseded
by setter-runtime entry above: chain recovered).

EARPHONE-EVENT17-2026-12-11 (flagA lifecycle): boot apply calls the
setter with the DB bool; already-desired shortcut sets finished=1
(full path also ends 1), so lineout_finished is modeled 1 after start
and flagA-gated steps are wired (plugout HP_Mute(0) when finished &&
pair4==0; plugin-tail Mute(0) when finished), pinned by
check-audio-source. Deferred: plugin post-params(16), setter UI caller.
ARM `fe12ce73…` (no on-TV evidence).

EARPHONE-EVENT17-2026-12-11 (mute-arg byte): pair0 mute argument is ICE
table entry0 word0 low byte = main volume low byte (0 at defaults) —
wired in plugout-else/plugin-else order. Setter recovered (flagA
lifecycle) but has no caller here (UI lineout setting unported), so
flagA stays 0 (superseded by flagA-lifecycle update: boot apply sets 1).
ARM `2ebb8b7c…` (no on-TV evidence).

EARPHONE-EVENT17-2026-12-11 (flag globals): flagA is
gb8LineOutFronHeadPhoneFinished (only its unported setter writes it;
stays 0, matching default-off DB); pair[4] starts 1 and ICE_AudioStart
clears it — modeled as pair4 with plugout-else HP_Mute(0) when clear,
pinned by check-audio-source. ARM `fc2594df…` (no on-TV evidence).

EARPHONE-EVENT17-2026-12-11 (amp loops): amp count is runtime
registration (live descriptor: 1× AD82587_D on this set); unconditional
mute steps wired via the audio.amp service (plugout set_mute 1/0,
plugin-so4 set_mute 1, plugin so0/3 hp_mute 1), pinned by
check-audio-source. Flag-gated HP steps deferred (flag semantics
unrecovered). ARM `b6b5a0c9…` (no on-TV evidence).

EARPHONE-EVENT17-2026-12-11 (post-params plugout): case-15 tweaks
decoded from instructions and wired on the captured pp block when
loaded (plugout order: mutes → SwitchHP → balance → post-params(15));
check-audio-source pins the AQuality resend. Plugin index 16
(profile-dependent) and amp-mute loops deferred. ARM `0ddedf0c…`.

EARPHONE-EVENT17-2026-12-11 (boot order + balance wired): defaults run
only on DB-read failure in doInitialNVRAMOperations, so DB m_volume=0
wins on this set; mod_audio_source models ice_vol/ice_bal from config
(DB defaults 0/20/0/0) and runs SetBalance in vendor order (Ctrl 0x16
{chan,bal+50} + volume-if-changed, apply gated outUnit≠0). Pinned by
check-audio-source. Deferred: post-params, amp loops. ARM `36d2db68…`.

EARPHONE-EVENT17-2026-12-11 (MemberAccess): m_volume maps to
UserPreferences+1000 (descriptor offset slot stores this+1000);
setVolume is a plain store, loader/getter show no zero substitution,
applyDefaults (seeds 15 via hwprofile) has only the Fransat-defaults
caller — boot order vs DB load is the last link. No code change.

EARPHONE-EVENT17-2026-12-11 (bottoms update): SetSpeakerMute applies via
KItem 0x43/EasySet by record type (identical to our speaker_mute());
SetSpeakerHWMute bottoms in Ctrl 0x35 {devId,hw}; SetSpeakerDataType in
EasySelect 0x1b / Ctrl 0x15 tables; SetBalance is a channel-indexed
profile lookup; SetPostParamsValue builds the AQ block by index.
Implementation needs PLAT_AOUT_Init record/devId recovery first.

EARPHONE-EVENT17-2026-12-11 (records update): PLAT_AOUT_Init zeroes
speaker records (devId=index at +8, outUnit 0x7fff, type @+0x28=0);
handler pair globals @0x175d8dc start {0x7fff,1,2,1} and ICE_AudioInit
stores pair[0]=0 on the 6Watt profile paths (SetSpeakerMap args) —
our spk_map0/1 defaults are the same stock profile words. Wiring the
speaker steps still needs registration recovery (per-speaker record
type, 0x18e9e10 mute byte, amp-count semantics).

EARPHONE-EVENT17-2026-12-11 (loader trace): applyDefaults seeds volume
field +1000 from getStartupVolumeLevel() (default 15); getVolume()
returns +1000 directly; loader shell shows no zero substitution —
MemberAccess m_volume mapping is the remaining link. No code change.

EARPHONE-EVENT17-2026-12-11 (apply chain): UserPreferences::applyDefaults
seeds volume field +1000 from getStartupVolumeLevel() (hwprofile default
15); all settingsDB copies agree (m_volume=0, hp_vol=20, sound-out=1).
DB-load substitution for 0 unresolved (loader trace or live read needed);
hwprofile walker desyncs before VolumeLevel. No code change.

EARPHONE-EVENT17-2026-12-11 (volume sentinel): Profile_GetStartupVolumeLevel
defaults to 15 for hwprofile AudioSettings/VolumeLevel; ICE_AudioVolume
has no zero-sentinel branch (clamp only), so m_volume=0 mapping is decided
in the profile/settings-apply layer — not yet traced. hwprofile walker
desyncs on kind-2 entries before VolumeLevel. No code change.

EARPHONE-EVENT17-2026-12-11 (volume apply): FUN_00887154 applies
speaker volume by devId via EasySet 0x42/0x45/0x4f/0x4a (main/HP/SCART/
SPDIF) with stored L volume; VolumeCorrection ±15-adjusts the two
table channel volumes. Balance-step wiring still needs live/default
confirmation of table state.

EARPHONE-EVENT17-2026-12-11 (profile defaults): archived settingsDB
copies agree (volume 0, balance 0, headphone volume 20, sound-output 1;
dated, m_volume=0 sentinel unresolved). AOUT balance bottoms in
Ctrl 0x16 {chan,bal}; volume apply via FUN_00887154 when outUnit≠0.
Wiring needs live/default confirmation — no speculative code.

EARPHONE-EVENT17-2026-12-11 (sound-state model): balance table
@0x18e9e10 is BSS runtime ICE state (only ICE_AudioVolume writes it;
handler mute-arg byte = entry0 word0); amp count @0x192fa5c is runtime
registration. Balance/post-params/amp-loop wiring needs profile-default
recovery or a live read — not static-derivable.

EARPHONE-EVENT17-2026-12-11 (balance/amp bottoms): SetBalance reads the
runtime ICE volume/balance table @0x18e9e10 (BSS, written only by
ICE_AudioVolume — live UI state, not static data) and calls
SetSpeakerVolumeBalance (clamp vol≤100, bal∈[−50,50], balance+50,
volume-if-changed) plus DRC/DB/DAP when bal≠0; GetAmpCount returns the
runtime registration count @0x192fa5c; amp mute dispatches via vtable
+0x70. Balance/post-params/amp-loop steps need ICE sound-control state
modeling — not derivable from the static ELF. No code change.

EARPHONE-EVENT17-2026-12-11 (speaker steps): registration recovered
(SetPathConfig types 1,5,6,7,8 for speakers 0,1,2,3,5) and the grounded
speaker steps wired in vendor order (plugout pair-unequal mute/HWMute/
datatype before SwitchHP; plugout-else mute(1,0); plugin-else
HWMute(0,0)); check-audio-source pins each. Deferred: 0x18e9e10 mute
byte, balance/post-params, amp loops. ARM `78839dcb…` (no on-TV evidence).

EARPHONE-EVENT17-2026-12-11: the event-17 consumer is recovered and its
SwitchHP selection implemented — ICE_AudioInit registers handler 0x7ddd44
for PLAT_OS event 17; plugout selects SwitchHP 1/2/3 by sound-output
(3→1, 4→2, else 3), plugin mirrors (4→2, else 3). mod_audio_source
subscribes to OA_TOPIC_EARPHONE (state always, HAL only when enabled)
and runs switch_hp(mode); check-audio-source pins modes 1/2/3 + gate.
Deferred: speaker mute/datatype, balance/post-params and amp-mute loops
(no HAL equivalents yet). ARM mod_audio_source `2b9ff9f5…` (no on-TV
evidence). Report: EARPHONE-EVENT17.

GOTO-PHYSICAL-CENTER-2026-12-05: goto digits centre by physical width
(multi-digit included), not the ink box — font18 metrics show
crop-centring 1 px off for "9"/"51"/"510" (114/107/89 vs 113/106/88);
single "1" agrees under both (119, the stock anchor). Origin from the
line layout; pins "9" (114,108,24,41) and "10" (101,108,48,41). ARM
`5639894b…` (no on-TV evidence). Report: GOTO-FONT (update).

FILTER-BOLD-FOCUS-2026-12-05: the focused filter row is font20 bold, not
font16 — stock alpha coverage matches font20 exactly (Zendertype
2423.8 vs 2423.7; Alles 1017.8 vs 1017.5), font16 was 33% light. No
shift improved font16 (placement right, weight wrong). ui_vendor opens
ui.font_bold_id=20 (fallback font16) for focused label+value. Captures:
focus_bar 4.03399→0.0871127 (max 5), panel 0.504313→0.235947, rows
0.477199→0.135136 (max 10), full 4.96985→4.89388. ARM `88fe356d…` (no
on-TV evidence yet). Report: FILTER-BOLD-FOCUS.

FILTER-PHYSICAL-CENTER-2026-12-05: value centring quantity is physical
width (advance sum adjusted by last-glyph right bearing), not advance —
"Geen" (adv 90, physical 88) discriminates: stock ink 566, advance gave
565. Origin now from the line layout (alignment 3, centre 609). Captures:
panel 0.69321→0.504313, rows 0.717971→0.477199, full 5.02332→4.96985,
focus unchanged. ARM `65f587cd…` (no on-TV evidence yet). Report:
FILTER-PHYSICAL-CENTER.

FILTER-LABEL-ORIGIN-2026-12-05: slash-only labels align at offset 16
(font7 '/' metric bottom 54 vs descenders 57; stock ink bottom rowY+50);
disabled-row labels are font16 (stock 232x47 exact) with descender
offset 7 while their values stay font7; unfocused labels draw at origin
panel+37 (+39 disabled) plus first-glyph bearing; values draw at a fixed
string originY (rowY-4 enabled, rowY-2 UFI) so "Geen" (top_off 18) sits
1 px below "Alles" (17). Captures: panel 4.28483→0.69321, rows
5.29590→0.717971, full 6.03997→5.02332, focus unchanged. Residuals:
focused-row AA coverage, "Geen" value 1 px x-offset. ARM `824d5ee4…`
(no on-TV evidence yet). Report: FILTER-LABEL-ORIGIN.

FILTER-ALL-KEY-2026-12-05: correction — the filter first-value key is
literally "ALL", not "". Pool words @0xe8f4e4/@0xe8f80c hold 0x015435ff
whose bytes are "ALL" (ELF + Ghidra data dump agree); Dictionary::translate
returns an empty-first-byte key unchanged, so "" could never render
"Alles". Model already used ALL; only comments/docs corrected at source
(FILTER-I18N/VALUES/LETTERS). Report: FILTER-ALL-KEY.

GOTO-FONT-2026-12-04: the live stock goto '1' is 12x41 px (record-18
metrics; record 15 renders 25x85 and is excluded), contradicting the
"entry mode 11/font 15" shorthand. Instruction-verified: init @0x00d2296c
(entry+0x350/flag +0x34e via the only TextEntryBox::setFont caller,
conditional), setEntryMode tbh (mode 11 -> 0x10b6c5c writes no length to
+0xd8; other modes write max lengths 5/8/10/15/16 there — +0xd8 is a
length here, +0x350 the draw font id). Follow-up same day:
renderForeground shows the default (flag +0x34e == 0) path draws the id
from the context FontFinder vtable+8(width, 1, 0) while the flagged path
draws raw +0x350 (15); the ctor leaves +0x350 uninitialised, and ELF
literals confirm dash/bigFont-absent/serviceNumber, so the live small
digits ARE the default path. Vtable slot corrected (vptr skips the 8-byte
header, so slot+8 IS getFont @0xeeedc0, type arg r3=0). The in-repo
composer gives font_type=0 regular in all four entry skins with text
height 95..408 across windows 100..200, so type-0 invariantly selects 18;
ui_vendor now paints entry digits with record 18 (`ui.goto_font_id=18`),
"9" blit (111,88,24,41) pinned, script rc=0, full suite rc=0, ARM
`ff58ab36…` (no on-TV evidence yet). Digit position implemented: the draw
surface is the skin textPos rect (copied into +0x320) with the same
centre as the box; align 5 centres the cropped ink box there. "9" pin
(113,108,24,41), ink centre (124,128) vs stock (125,127). Open: 1px AA,
multi-digit, centre-rounding exactness, same-digit on-TV comparison.
Report: GOTO-FONT.

FILTER-VALUE-CENTER-2026-12-04: the vendor centres filter value strings
by STRING ORIGIN with round-half-up (origin = centre - ceil(advance/2)),
drawing the full string so ink starts at origin + left bearing; the old
floor-centred crop dropped the bearing and misrounded odd advances
("Numeriek" 524 vs stock 527; "Geen" 564 vs 566; "Alles" exact either
way). ui_vendor blits the crop at origin + bearing; check-ui-channels-stock
pins the Alles (568,451,81,32) and Numeriek (527,521,167,32) blits under
the real-font fixture. Captures: full 6.27546→6.03997, panel
5.11674→4.28483, rows 6.35627→5.29590, focus/channels/scrollbar/arrows
unchanged; "Numeriek" pixel-identical. ARM module `abdd9fee…` (no on-TV
evidence yet). Report: FILTER-VALUE-CENTER.

FILTER-ROWS-2026-12-04: the ten filter items' SettingTypes are recovered
from the initialiseFields tbh loop (execution order r6 = 0..9: nine type-2
then type-4 Reset; rows 7/8 use the `...iiibb` overload with live enabled
bools, 0 here). Stock row 9 Reset is white (type-4 paints its label; the
FILTER-TEXT blanking is reverted). Rows 5–9 text sits above the 75 px grid
(same-string dense-ink tops); per-row capture-fit offsets applied, pitch-70
grid implemented. The static slice/text-box map is closed and pinned by
check-filter-text-box (636 dialog/list with no row slices, 475-479 slices,
460 text1/selectionbox, type-2 "selectionbox" lookup, renderBackground
mRow/gRow + icon caps, middle mRowM + textPos, alignment, fonts 65-70);
the uniform static grid cannot produce the +8 r4/r6 + r6/7/8 deviations, and
a whole-row 482 shift (+10y) is rejected by rows 7/8 (labels -1 vs values
+6/+5: no single dy fits, +10 goes the wrong way for values).
Values are now derived (base 13 + UFI +2 → 13/15 within 1 px) and unfocused
labels bottom-aligned (rowBottom - 17/21 - H + 1); focused offset wired as
uniform 14 (centering rejected); per-row fitted removed. Dense-ink rows 5-8
labels +4/+7/-1/-1 was, -1/0/-3/-3 now, values +1/+6/+6/+5 was,
0/-1/-1/0 now. Byte-identical blocked on AA H-definition/threshold (bottoms
match; live '/' 12/54/11 rules out wrong-glyph; rounding ruled out via
b370ee/b37108 truncation and b43f6a zero-skip-only with tests/font_draw.c
every-pair match).
Rows 4–7 dotted bottom marks: no draw call in selectionbox `renderBackground`
nor in row background (`SVGListBoxRow::renderBackground 0x010bec08`: slice
masks + row images only), and not visible at uniform row bottoms in the
2026-11-19 capture (gap scan clean, row-bottom crops flat in
filter-textbox-2026-12-04/dots/); prior "recorded, unpainted" claim needs
re-verification before any new search.
Panel/focus/rows MAE8 7.22051/4.03399/9.03776 → 5.11674/4.03399/6.35627,
full 6.87096→6.27546.
Report: FILTER-ROWS.

AMP-MONITOR-2026-12-04: instruction check of `__DEV_AMP_ReadIIC` 0x84ff50 /
`_DEV_AMP_ReadIIC` 0x84ffc0 / `AMP_AD82587_IsAlive` 0x875458 establishes the
shipped nonzero-success convention: a first zero read is retried, a second
zero logs the IIC-fail path, match returns 1, mismatch runs Init then Mute(0)
and returns 0. Implemented as opt-in `oa_amp_monitor_ops.vendor_returns`,
`oa_amp_owner_set_monitor_vendor_returns` and
`audio_amp.monitor_vendor_returns` (default 0, corrected 0-success default
unchanged). Host tests cover match/retry/IIC-fail/mismatch. A live amp read,
hardware ownership and audible acceptance remain open; no amp hardware access.
Report: AMP-MONITOR.

FILTER-TEXT-2026-12-04: the stock filter popup's normal labels/values are
font7 and the focused row is font16 (ink widths TV/Radio 151 vs 154,
Zendertype 222 vs 223, Alles 79 vs 82/90). The type-2 row case at 0xd54c76
sets the `SVGSelectionBox` font handle 0x1e (`setFont` 0x10b4588 stores it at
+0xe0/+0xdd); a record-30 swap alone worsens the capture because the vendor
text box geometry is still unrecovered. The stock unfocused Reset action row
has no label ink. The painter now uses font7/16 with capture-fit y offsets and
hides the unfocused action label: panel 8.57163→7.22051, focus 9.63076→
4.03399, rows 10.7599→9.03776, full 7.25341→6.87096; a host gate pins the
three regions. The type-2 text box/mask, white caps/slider skin, glyph
antialias and 1 px offsets remain open. No TV operation. Report: FILTER-TEXT.

CHANNEL-SCROLLBAR-WINDOW-2026-12-04: resolves the 2026-11-30 open track
bottom. The channel listbox row slot is 75 px (`listboxFA.svg` record 28
`rowPos`/`mRowL`; `calculateHeight` 0x010bb7ec stores 75 in +0x1f4,
`renderBackground` 0x010bd304 stores 75 in +0x1f8), not the 66 px visible row
background (`listboxrowFA` record 32). `createScrollBars` 0x010bbd38 therefore
builds x768..771, y195..1019 (4x825), not 3x816. The 4 px column is pinned by
stock pixels (x767/x772 are panel). Host scrollbar MAE8 3.93726→0.470281,
panel 2.20524, full 0.89588; the real ARM `ui_vendor`/`sim_display` qemu check
asserts the track and 135 px grip. ARM module `2c58502c…`. No TV operation;
on-TV comparison deferred. Report: CHANNEL-SCROLLBAR-WINDOW.

STOCK-UI-LIVE-CAPTURES-2026-11-19 (on-TV, read-only fb1 + DIAL keys) corrects
the CHANNEL-GOTO-2026-11-18 placement claim. `onDigitPress` @0x00e7cb18 first
calls `ChannelNameListBox::totalNumberOfItems()` @0x00e7cb40 and `cbz`
@0x00e7cb44 skips the modal when the list is empty (observed live: digits then
fall through to the global tune banner). With a populated list, a read-only
sampler caught the live dialog at t=87..1467 ms, gone at 1527 ms — a single
static paint matching the 1500 ms timer, not a white 540x239 panel: the real
render is a flat 167x167 #481730 box at (41,45)..(207,211) with white digit
ink centred at (125,127), over the unchanged channel screen. The named
`main_rectangle` is layout metadata, not opaque paint. The transform is
firmware-exact: record 116's tag-2 element references `../png/volume_bg.png`
at `matrix(1 0 0 1 15 23)` (image-pack hash 0xb72d0a70, 220x210, opaque
#481730 core at image 26,22..193,188 -> screen 41,45..208,211, 168x167).
`common/goto_service.c` now carries that box/ink, `ui_vendor` paints only the
box and guards on a non-empty list.
The same pass captured the populated channel screen (record 80 confirmed
live: #BE1E2D panel, #B21D2B banner, 75 px rows, #FE9419 focus), the empty
filter-EPG state, the edit pane and portal/source screens. One stock
"Toevoegen aan Thuis" action wrote the settingsDB (LauncherItem 53→54 rows);
both DB copies are archived, the visible home rail is unchanged, and no DB
write was attempted. Report: STOCK-UI-LIVE-CAPTURES-2026-11-19.
PARITY-RERUN-2026-11-30: owner-reauthorized single staged takeover reran the
11-row p0/04 type=255 channel screen and the filter popup with the i18n-keyed
module (tar 230d58de, mod_ui_vendor 64b95c30). Channel metrics identical to
PARITY-ATV (full AE 0.3820%, tabs 0.1321). Filter: full 7.29536, panel 8.71211,
focus 9.63076, rows 10.939, arrows 0.314815/max5 and 0.242284/max4 — panel,
focus, rows and arrows match the host prediction exactly. Stock restored
(fb1 1920x2160, Aurora 1778, 0 helpers/staging); TV access suspended again.
Report: PARITY-RERUN.

CHANNEL-SCROLLBAR-TRACK-2026-11-30: re-examined stock pixels refute the
2026-11-17 "no visible track" note — a solid #811924 column x768..771 spans
y195/196 to a crisp y1018 bottom, matching renderBackground's background
paint. ui_vendor now fills the scroll window with track_rgb #811924 under
the white grip (same total>visible && bar_size>0 gate; geometry unchanged).
Capture: scrollbar MAE8 8.31893->3.93726, panel 2.31351->2.25307, rest
unchanged. Track bottom (1018 vs window 1011) stays open pending a field
audit. Report: CHANNEL-SCROLLBAR-TRACK.

FILTER-LETTERS-2026-11-30: the letter row now carries the firmware-exact
27 values (ALL plus A-Z built by the 0x41-0x5b loop; the "A-Z" placeholder was
not a dictionary key). Wrap order regressed; captures pixel-identical. ARM
module b29fc543 (no on-TV evidence yet). Report: FILTER-LETTERS.

FILTER-GREY-ROWS-2026-11-30: zoomed re-examination of the stock capture
resolves the mixed rows — row 6 Favorieten is white (grey counts were
antialiased fringe), row 8 Satellietlijst is grey like row 7. Row 8 enabled
1->0 (case-8 satellite gate; this set has none configured). Captures improve
(full 7.29317->7.25341, panel 8.71211->8.57163, rows 10.93900->10.75990;
focus/arrows/channel unchanged). Host suite rc=0; ARM module 3c321000 (no
on-TV evidence yet). Report: FILTER-GREY-ROWS.

FILTER-VALUES-2026-11-30: the quality row now carries the firmware-exact
4-value list (ALL, SD, HD, UHD; case-5 DATs 0x015435ff/0x014fb987/0x015283b8/
0x014d5d67, UHD panel-conditional). The compound UHD_HD_SD/UHD_HD keys had no
firmware basis and are removed. Wrap order covered by check-channel-filter;
all captures pixel-identical to the FILTER-I18N baseline. Panel-conditional
UHD, HD/SD label variant, provider lists, 27-value letters and mixed grey
rows stay open. Report: FILTER-VALUES.

PARITY-LETTERS-RERUN-2026-11-30: owner-reauthorized single staged takeover
with the letter-list module (tar 83b4803d, mod_ui_vendor b29fc543 — its
first on-TV evidence). Pan read (0,1080), so frame-1 captures compared.
Channel identical to every baseline (full AE 0.3820%, tabs 0.1321). Filter
full 7.2556, panel 8.57163, focus 9.63076, rows 10.7599, arrows 0.314815/
max5 and 0.242284/max4 — identical to PARITY-GREY-RERUN and the host
prediction. Letter cycling covered by the host wrap regression only. Stock
restored (fb1 1920x2160, Aurora 1763, 0 helpers/staging); TV access suspended
again. Report: PARITY-LETTERS-RERUN.

PARITY-GREY-RERUN-2026-11-30: owner-reauthorized single staged takeover
with the grey-row module (tar 7aace96e, mod_ui_vendor
3c321000 — its first on-TV evidence). Channel identical to every baseline
(full AE 0.3820%, tabs 0.1321). Filter full 7.2556, panel 8.57163, focus
9.63076, rows 10.7599, arrows 0.314815/max5 and 0.242284/max4 — identical to
the host prediction in every compared region; both grey rows confirmed
visually. Stock restored (fb1 1920x2160, Aurora 1784, 0 helpers/staging);
TV access suspended again. Report: PARITY-GREY-RERUN.

PARITY-VALUES-RERUN-2026-11-30: owner-reauthorized single staged takeover
reran channel/filter with the quality-fixed module (tar de8e7ecf, mod_ui_vendor
79fa7b13 — first on-TV evidence for it). Channel identical to PARITY-ATV
(full AE 0.3820%, tabs 0.1321); filter full 7.29536, panel 8.71211, focus
9.63076, rows 10.939, arrows 0.314815/max5 and 0.242284/max4 — identical to
PARITY-RERUN and the host prediction. Runbook fix: select the capture frame
by the fb1 pan offset (this run's _1 held a frozen stock Geen signaal buffer;
scanout showed frame 0). Stock restored (fb1 1920x2160, Aurora 1784, 0
helpers/staging); TV access suspended again. Report: PARITY-VALUES-RERUN.

HW-LADDER-RERUN-2026-11-30: owner-reauthorized rerun of hw0..hw4 on the
current tree (core 42fdfa94 with the control-input fix; ladder modules
unchanged since 11-11). All five stages pass with the 11-11 signatures:
plat ready 1 errors 0x0 with DRM fb103/crtc26 and OpenDevice(0,10); panel
percent 100; audio enabled 1 volume -1 with i2s mclk 0x100; spi device
backend 0 bytes; tuner rc=0 failed_step=5 (tolerated IR21 read NACK,
ki2c NACK, lock 0 with no RF source). Ready receipt each stage; quit clean;
reboot restored stock (fb1 1920x2160, Aurora 1755, 0 helpers, 0 staging).
Two process lessons recorded: beats verified in a separate connection before
stock is touched (an ungated attempt cost a watchdog reset to clean stock),
and absolute staging/stop paths with a pre-start absence gate. Report:
HW-LADDER-RERUN.

FILTER-I18N-2026-11-30: the catalogue now uses real firmware language keys
instead of Dutch literals (FILTER_FAVOURITES_LABEL, PROFILE_OPTIONS,
SATELLITE_LIST_TITLE, ALL, NONE — all langprofile-verified to the documented
dut text; UHD/HD/SD, Reset and A-Z stay literals because the firmware passes
literals and they are not dictionary keys). The first-value key is the
literal "ALL" (pool word 0x015435ff; FILTER-ALL-KEY-2026-12-05, correcting
the earlier empty-key claim). Row 7 (Profielopties, operator-profile-gated) is disabled by
default and paints UFI #AAAAAA grey when unfocused; arrows require enabled.
Host selector crops pixel-identical (left MAE8 0.314815/max5, right
0.242284/max4); whole-filter panel MAE8 improves 8.85815→8.71211, rows
11.12510→10.939. TV off limits; on-TV comparison deferred. Report: FILTER-I18N.

FILTER-SELECTOR-2026-11-30: the filter arrows are SVGSelectionBox images12/13
(select_left/right.png, 18x24), not launcher-button IDs0x92/0x93 and not font
glyphs. initialiseFields0x00e8f1a4 creates SettingType2; drawRow0x00d50f60 and
renderItems case2 create row+0x1014 with resources504..507;
SVGSelectionBox::renderBackground0x010b3798 creates the two images and
updateArrows0x010b4020 gates them on focus/count/wrap. rowItems460's 813 px mask
on the 615 px live row client gives selector x463/w297 and right cap x742; stock
template matching pins origins(463,249)/(742,249). ui_vendor now blits the real
assets, centres values and suppresses arrows for one-value/action rows. Host
arrow crops: left MAE8 0.314815/max5, right 0.242284/max4; whole-filter panel
MAE8 improves9.01603→8.85815. TV is off limits; on-TV comparison deferred.
Report: FILTER-SELECTOR.

RELOAD-MAPPED-DSO-2026-11-30: the reported ui_vendor hot-reload crash was
caused by staging, not quiesce. Overwriting the mapped DSO in place with
byte-identical data killed child 4571 with wait status 0x8b (SIGSEGV) and
triggered vendor fallback. A fresh takeover followed by same-filesystem
temp+rename of the identical SHA256 module changed inode 55487→55668, returned
`reload ui_vendor -> ok`, stayed started with cleanup_pending 0 and showed no
fallback. Post-reload channel/filter metrics were unchanged (channel full AE
0.3820%, tabs MAE8 0.1321; filter panel AE 0.035357, rows MAE8 11.3264). The
bundled atomic-install-module helper and host/TV-shell regressions now enforce
changed-inode replacement. Atomic file staging does not make instance reload
transactional or provide rollback. Report: RELOAD-MAPPED-DSO.

PARITY-ATV-2026-11-29: the full 11-row p0/04 list was ingested as type=255
through the fixed control socket and rendered with ATV markers on the TV.
Same-data comparison: full AE 0.382%, tabs MAE8 0.132, list 2.543, focus 1.510,
row2 2.581; the earlier header/tab gap was a data/capture-frame artifact.
Scrollbar art remains the main channel difference. A speculative selector
arrow patch worsened the filter metrics and was fully reverted. Its original
reload diagnosis is superseded by RELOAD-MAPPED-DSO-2026-11-30; the ATV parity
measurements remain current. Report: PARITY-ATV.

ACTIVECHANNELLIST-TYPE-2026-11-29: the XML `type` attribute is the raw
`Service::type` field (+0x6c), emitted unchanged by the testtool callback.
Analog service rows use **0xff** (AnalogSerTable m_type=255;
EASIServiceList::simplifyServiceType maps 0xff to TV and TVViewMemberRule
accepts 1/0xff). `oa_channel_type_is_analog` now maps 0xff to the runtime ATV
marker and other values to DTV; radio remains a separate gap. Unit and UI
recorder hash regressions pass; a temporary always-DTV build fails the marker
hash assertion. The helper is linked into mod_ui_vendor, avoiding a hidden
cross-module symbol. Report: ACTIVECHANNELLIST-TYPE.

CONTROL-INPUT-LIMIT-2026-11-29: the control socket/stdin input buffer was
512 bytes while `channel-ingest` decoded up to 8192 XML bytes, so full hex
payloads were unreachable. Raised to 16448 (`2*8192+64`) and retained atomic
overlong/NUL-line rejection. A real IPC regression sends 11 rows; an isolated
old-512 build fails with "command too long" while the corrected build returns
`ok channels 11` and exposes row 11. The transport boundary test now uses the
new max-minus-one/overlong sizes. Report: CONTROL-INPUT-LIMIT.

PARITY-TAKEOVER-2026-11-29: an asset-complete parity run on the TV (68 OAI1
icons, vendor fonts/theme, Dutch i18n, stock gates on) produced the first
measured stock-UI comparisons: channel list/focus/row MAE8 3.56/7.53/3.30
against p0/04 (different service names), filter panel AE 3.54%, portal
title/rail AE 4.54%. Remaining parity gaps: header/tab art, the leading "+"
tile, selector arrows, runtime ATV mapping and the 512-byte control-socket
input limit (channel-ingest's 8192-byte XML path is unreachable through the
socket). Stock was fully restored after reboot. Report: PARITY-TAKEOVER.

E2E-TAKEOVER-2026-11-29: the replacement ran end-to-end on the TV for the
first time (supervisor/core live, all modules started, real fb1 portal/tile/
channel-chrome captures); stock was fully restored after `reboot -f`. Two
link defects were found only by on-TV `--check`: `mod_ui_vendor.so` lacked
`common/source_map.c` and `mod_source.so` lacked `common/earphone.c` — host
tests linked those separately, so they passed; both ARM source lists are fixed.
`oa-supervise` immediately falls back when `/conf/oa_safe` exists, so
`takeover-full.sh` now passes `--safe /tmp/oa-no-safe` for deliberate runtime
takeovers. No stock-screen pixel parity was established: stock-screen gates
were off and no font/icon assets were staged under `/buffer/openaurora/ui`.
Report: E2E-TAKEOVER-2026-11-29.

PVR-TS-SOURCE-2026-11-19: a bounded 188-byte MPEG-TS source now feeds the
existing mockable DVR sink recovered from `Hal_Demux_Dvb_Dvr_*`
(EIT-DVB-DVR-2026-11-05): `begin` → `pump` (max 64 packets, whole packets only)
→ `end` (flush then close), with errors recorded and close still performed
after a write failure. mod_pvr wires it behind default-off `pvr.dvr_ts` +
`pvr.ts_path` and exposes `pvr-ts-state`. `check-pvr-ts-source` asserts the
exact fake-op order and bounds; IPC/quiesce pass with the gate off. No DVB
device or recording acceptance.

STAGED-BUNDLE-2026-11-19: the vendor-skin parity `full-replacement` bundle was
built for TV (`TARGET=tv BUILD=build-tv-v3`), its 66-entry SHA256 manifest
verified, 35 ARM modules and the risky gates confirmed off, and an offline
`check-staged-bundle` gate added. It is staged only in the build tree — no TV
contact; a takeover requires owner authorization and a re-verified USB
recovery path. Report: STAGED-TAKEOVER-READY.

SOURCE-NDVIDEO-2026-11-19: read-only instructions in `PLAT_VIU_ChangeInput`
@0x00902ae4 show the real internal source-state update:
`PLAT_VIU_NdVideoSetting` @0x00901c28 returns `&DAT_019d4bf8+path*4` (path 0..
6, >6 -> index 0) and ChangeInput stores the selected type there
(`str r5,[r0,#0]` @0x00902d60). Modeled as `oa_source_vin_paths` in
`common/source_vin.c`, set on connect in mod_source, asserted by
check-source-vin. The decompiler's "void stub" for
`PLAT_SRCIN_GetVinParam` @0x008fd9fc is wrong: instructions read table
0x017706d4[type*8+4]; all 25 pointer words are zero on this firmware, so the
caller's NULL check skips `PLAT_VIN_UpdateTDLayerInputSource` @0x008f2514 — its
13-word copy to gstSourceControl[path]+0xcc is dead code on this set, not a
replacement requirement. The decompiler must be cross-checked against
instructions before declaring a function a no-op. Report: SOURCE-PATH.

CHANNEL-FILTER-LIVE-2026-11-19: the stock filter popup was captured read-only.
Record 636's panel (60,117,666,467 #494949, #DCDCDC border, 70 px/5 rows) is
authored layout metadata; the shared SettingItemsListBox paints (142,160)..
(778,1079) in #3F0B13 with a 75 px step, a 614x65 #FE9419 focus bar at
(152,228) and ten rows. The extra rows (UHD/HD/SD, Favorieten, Profielopties,
Satellietlijst, Reset) and the ALL values are not in record 636; they are in
the model as observed literals. `common/channel_filter.c` keeps the authored
rects and adds the rendered layout; the candidate stock-filter.png matches.
The `<`/`>` selector claim is superseded by FILTER-SELECTOR-2026-11-30: the
real 18x24 SVGSelectionBox assets and focus/count gating are now implemented and
host-regressed; the on-TV comparison is deferred because the TV is off limits.
Greyed ink remains. Record 151 (event options) was re-read from BinSVG and
matches the model; a capture is blocked by the absent EIT/RF source. Report:
STOCK-UI-LIVE-CAPTURES-2026-11-19.
GOTO-ANIM-2026-11-19: SVGDialog::create 0x010c5728 probes standard-name ids
0x39..0x40 (flip, slide_right, slide_left, slide_up, slide_down, fade, grow,
bounce `_fade_in`); record 116 matches id 0x3d (slide down), so
startAnimation 0x010c5008 runs full-screen type 5 for the DAT_010c5094
duration 1000 ms with a 150 ms controller tick. The transform is applied by
the graphics context above fb1 (MaskPositioningTransform /
hal::OpenGLGraphicsContext), so fb1 captures show the finished dialog; the
capture does not disprove the animation. Multi-digit entry: each digit
appends to the entry box (ctor max 4, setMaxNoOfChars) and restarts one
single-shot timer (1500 ms, 3000 with the keys-shortcut dialog); Select or
expiry runs findServiceAndEndDialog 0x00d223f8, Exit 0x21f/0x28b dismisses.
ui_vendor arms/resolves/disarms it and binds the goto overlay to the existing
ui.anim controller (type 5/1000 ms, distinct id, transform reset on close);
check-ui-channels-stock asserts the recorded transform, timer auto-resolve and
the per-digit re-arm.

COLD-START-SEQUENCE-2026-11-10 corrects the HAL cold-start contract:
`PLAT_DRV_INI_Init` passes an explicit 0 to `Hal_Audio_Protect_Init`, ignores
all three audio-prelude returns, and only logs GPIO/IIC/VIN failures;
`plat_common_init` is idempotent and passes a one-byte DVIF value. `mod_plat`
now matches and `tests/plat_audio.c` no longer asserts that a prelude failure
gates later stages. The vendor `DEV_INI_Init` device half is still not a single
owner: PCB-layout global, DEV GPIO/IIC descriptions, source hotplug, panel
timing/GPIO descriptions, NIM factories, `DEV_AMP_ID` and the SPI semaphore
remain missing or gated. HAL half exact; full cold-start parity not claimed.
Report: COLD-START-SEQUENCE-2026-11-10.

AMP-MONITOR-2026-11-11 (updated 2026-11-16) wires the recovered DEV_AMP_ID
check into `mod_audio_amp` behind default-off `audio_amp.monitor`. The
15 s/2.5 s host timer submits an owner-worker job that reads regs 03..05,
compares with the retained configured image and runs Init then Mute(0) on
mismatch; read failures never reinit from stale data. Both `audio_amp.enable`
and `audio_amp.monitor` must be 1; no amp register was read or written on the
TV, and the vendor's inverted double-read/live return remain unverified.

COLD-START-SEQUENCE-2026-11-10 also corrects the panel off-path claim: the
stock Init block mode byte `0x019354b4` is 1, and `DEV_PANEL_PowerSequence`
sets PWM to the PTF level (1000) before LVDS off, not PWM 0 after it.
`mod_panel` now writes `panel.off_pwm` (default 1000) before LVDS off and the
fake-HAL test asserts it. The timing halfwords at `0x019354b8..c0` are
write-only; the GPIO 110/111 description copies are consumed only by the DEV
panel-power helpers, replaced by direct HAL pins for layout 14. PCB layout,
DEV GPIO/IIC description state, NIM factories, SPI semaphore and MTD are not
required for the HAL-only path; `dev_src_init` hotplug, `DEV_AMP_ID`, the GPIO
earphone handler is wired into `mod_source` behind default-off
`source.earphone=1` (worker polls GPIO 117, loop timer emits
`OA_TOPIC_EARPHONE`); event-17 audio routing and live GPIO ownership remain
open. Non-layout-14 panel/TCON branches remain open.

REPLACEMENT-SYSTEM-2026-11-07 assembles the reproducible takeover UI:
`make replacement-bundle` emits `plat_stub` + display/panel/ir/settings/
service_db/image_decode/ui_engine/ui_vendor/ticker/ui_clock/ui_anim, oa-client
and menus. On the TV the portal painted, physical BLAST navigation changed
`band/rail/card`, `open:settings` reached the captured picture-settings screen,
and `reload ui_vendor` preserved it. `display.mirror=0` + `ui.fps=0` gives
46–51 ms scene + 6–12 ms pan with no idle repaints. The settings panel is the
firmware 780×1080 transparent overlay over the video plane (clear_rgba now
matches); rail assets are the vendor 11×30 ms APNG. The real `plat` DRM/KMS
bring-up leaves the vendor-enabled OSD black; the UI uses plat_stub until cold
OSD allocation/enable is recovered. Boot persistence is a separate gate. TV was
restored stock. Report: REPLACEMENT-SYSTEM-2026-11-07.
The `full-replacement-bundle` extends this to 31 modules with the real platform
and `plat.drm_init=0` (skip only `Hal_Video_DrmInit(1)` to preserve the vendor
OSD), `oa-audio-broker`, and fixed AQ/theme/profile/menu configs. Its TV
preflight and CPU-only starts of audio_curve/audio_mixer/audio_amp_profile/
ui_theme/ui_profile/ui_menu pass; the unified real-plat display/hardware path
awaits a takeover test, and `ui_omarchy` is excluded while ui_vendor owns the
single ui.engine skin.

HW-ACCEPT-2026-11-07 is the first owner-confirmed hardware run covering the
fixed modules. **Amp:** a quiet 440 Hz default-PCM tone was audible, but a
focused A/B also heard it while Init left the amp at mute 1; the Init/mute
state does not gate that PCM path. The audible-amp acceptance is **retracted**;
mute gating, register readback, volume/balance and standby remain open.
**IR:** the physical remote produced real BLAST press and release records for
Right (0x3056), Down (0x3853), Up (0x3054) and Left (0x3855) through
`oa-ir-blast`; held keys arrived as `aux=01 flag=00` and are emitted as
`OA_KEY_PRESS` (`OA_KEY_REPEAT` is unimplemented; the vendor key path reads
only `flag`). No OK press was captured. **Negative:** `panel 50` and `panel 0`
returned `ok` and updated `panel-state`, but the owner saw no visible dimming
at either value. The later instruction check found the cause: `mod_panel`
passed 12-bit duty (`0..4095`) straight to `Hal_Pwm_Set_ByChannel`, while
`plat_set_dimming` converts it to the HAL's `0..1000` domain first, so 50% and
100% both saturated (see PANEL-BACKLIGHT-2026-11-07 correction). The module now
converts at the HAL boundary and the fake-HAL test covers it; visible dimming is
still unaccepted. CEC with a created `/tmp/ntkcec` (229:0) finished acquire
with errno 1; no TX/RX. `tuner-scan` was a HAL-backend attempt with the
module's synthetic +25 progress counter and signal lock 1/strength 0; no RF
source, so no tune/lock acceptance. DVR, cold startup and broad UI parity were
not tested. The IR helper also needed `ioctl(FIOCLEX)` instead of `fcntl` to
avoid a `GLIBC_2.28` binding on the TV's glibc 2.23. Stock was restored by
`wdtctl set 10` (appmgr 1565/aurora 1767 after the first run; 1566/1770 after
the amp A/B), staging/ntkcec absent, profile and fb1 unchanged. Report:
HW-ACCEPT-2026-11-07; follow-up review: AGENT-REVIEW-2-2026-11-07 (2026-11-16:
its last documented MEDIUM, the `panel <0-100>` PWM call on the host loop, is
fixed by `common/pwm_worker.c` behind default-off `panel.async_set`; host
completions are -ENOTSUP without a vendor HAL and visible dimming is still
unaccepted).

AGENT-REVIEW-2026-11-05: the original vendor-decoder harness compared shipped
classes with Pillow/host TurboJPEG, not directly with our DSO on generated
variants. The maintained differential now runs both ARM implementations on all
same inputs, including CMYK rejection and the two durable foxxum JPEGs. All
match. Missing explicit extra inputs fail instead of silently skipping. The
new CLI lacked the service's axis/byte checks before hashing; bounded-provider
regressions now cover host/sanitizer/ARM. Grid firmware independently supports
zero side-mask insets; corrected a reversed right-edge formula in its evidence.
The actual getButtonPosition right edge includes the left inset a second time:
fresh10ca8ac ARM proves it; oa_vgrid_button and two wrong test oracles now agree.
Zero-inset portal appearance is unchanged; no native-getter execution claimed.
No complete decoder/frame/worker/display or native authority claim follows.

AMP-VIDEO-OWNER-2026-11-04 corrects the remaining endpoint ambiguity: video24
is extin, not established VPLT ownership. Its simple comp_release fd callback
is distinct from comp_release_func, which can disconnect input through s_input.
Use section-specific ELF relocations when Ghidra lacks callback data refs.
Private controls forward to EX_PLAT; successful ioctl still does not prove
MCU success. Full libv4l2 wrapper behavior/native authority remain open; no live
device open or MCU call, metadata read only after tvssh WoL. See report.

AMP-TRANSPORT-2026-11-07 recovers the write side used by amp Init.
`DEV_GPIO_SetLevel` sends pin <200 to `Hal_Gpio_Write` and pin >=200 to
`PLAT_SYS_SetStbcGpio((pin+0x38)&0xff, level?2:3)`; the wrappers are linkable
(`Hal_Gpio_*` in libNDAL3, `NDAL_VideoExt_STBC_SetStbcGpio` in libNDAL_EX).
`Hal_Gpio_Write/Config` are mutating: they issue the `670a` claim before
`670e`/`670c`. The STBC setter returns the ndcommon ioctl boolean (1 success,
0 failure) and uses the process-global fd installed by
`NDAL_VideoExt_OpenDevice(0,index)`, so it fails closed without the platform
video open. `common/amp_vendor.c` composes injected GPIO/STBC/I2C/delay into
`oa_amp_init_io`; `check-amp-vendor` passes the full sequencer. No hardware
run, no module consumer, and paired shutdown/ownership remain open.
Report: AMP-TRANSPORT-2026-11-07.

AMP-MODULE-2026-11-07 adds the gated `audio_amp` module and the missing
baseline. The vendor Init patches a retained 38-byte global whose initializer
is in aurora.elf `.data` at virtual `0x017640e8` (file `0x017440e8`), embedded
as `oa_ad82587_baseline` with FNV-1a-32 `0xab635b86`; the live 03..05
`1b/05/05` is not the baseline (`0e/0d/0d`). `audio.amp:v1` exposes
`amp-init` (submit only) and `amp-state` (nonblocking completion); enable=1
requires a ready plat service, loads the profile, opens `/dev/i2c-3` for
writing and creates `amp_owner` with the baseline, while enable=0 publishes a
disabled service and ENODEV. Quiesce unpublishes, detaches and joins/closes on
a worker. Host lifecycle/fail-closed test and TV `--check` pass; ARM
`mod_audio_amp.so` `41287a16...`. Hardware 2026-11-07 with the real
`mod_plat` + `audio_amp`: after rebuilding a stale core, `amp-init` completed
on the TV (`result 1`, `reset 0`, `mute 1`). Init deliberately ends muted;
in that state the amp NACKs the read-only I2C probe (`EPERM`). The new
`amp-mute 0` restores I2C and readback `1b/05/05`. The stock runtime image at
`0x17640e8` matches the embedded baseline plus the configure patches, so the
baseline is confirmed. This is register/GPIO/STBC hardware acceptance, not
audible acceptance; no owner listening confirmation, paired shutdown or
in-module readback yet. Report: AMP-MODULE-2026-11-07.

AMP-SHUTDOWN-2026-11-07 corrects "paired shutdown" for the AD82587 this board
actually uses. `AMP_AD82587_Create` @0x8755d0 installs Init/GetCap/Open/Close/
Reset/Mute/SoftMute/volume/balance/HP_Mute but leaves the Term (+0x54),
PowerDown (+0x68) and GetPowerDownStatus (+0x6c) slots NULL; `AMP_AD82587_Close`
is empty. `DEV_AMP_Term` and `DEV_AMP_PowerDown` therefore do nothing. There is
no vendor paired shutdown to reproduce; the module must not invent a
mute/reset-on-stop. Quiesce closes the I2C session; standby/amp-rail policy is a
separate MCU/panel/power-owner contract. Audible output remains the amp
acceptance gate. Report: AMP-SHUTDOWN-2026-11-07.

AMP-BALANCE-2026-11-07 recovers `AMP_AD82587_SetBalance` @0x875204. For
balance 0..100 the vendor writes reg4 then reg5: <50 -> 0, 127-(b*127)/50;
50 -> 0,0; >50 -> 127-((100-b)*127)/50, 0; >100 -> 127,0. The division is
signed/truncating. `oa_ad82587_balance_regs` and `audio.amp` `set_balance`
implement the 0..100 path; `amp-balance` exposes it. SetVolume is the reg3
prescale write plus 3-byte readback, not UI volume; SoftMute is reg2 bits
0x0e; HP_Mute is GPIO0xc3. Those need a general amp read/GPIO descriptor and
remain unwired. 2026-11-16: SetVolume/GetVolume (reg3 write+readback) and
SoftMute (reg2 OR 0x0e / AND 0xf1) are wired via `common/amp_controls.c`, a
general `oa_amp_i2c_read_regs`, typed owner jobs and `audio.amp` v3 behind
default-off `audio_amp.extended_controls`; host tests pass, ARM module builds,
no hardware/audible run. 2026-11-17: `AMP_AD82587_HP_Mute` @0x8753f8 writes
descriptor[1] (pin) with normal (`+0x10`) for on==1 and active (`+0x14`)
otherwise, ignoring the SetLevel result. The descriptor came from the kernel
DTB in the NAND dump: func_pin_tbl HP_MUTE id 0xc3 is pin 207, output, normal
high, active low (the same table matches live EARPHONE 117 and HDMI 274..277
queries). HP_Mute is wired via `oa_ad82587_hp_mute`, board `hp_mute={207,1,0}`,
an HP_MUTE owner job and `audio.amp` v3 behind the same gate; pin>=200 uses
the STBC dispatch. No TV GPIO write. Mute/balance run as typed owner worker
jobs (AMP-JOBS); a pending job or untaken result rejects with `-EBUSY`.
Report: AMP-BALANCE, AMP-JOBS.

AGENT-REVIEW-2026-11-07 (Grok): the adversarial review found a CRITICAL CEC
authority bug. `mmap64` failure returns `MAP_FAILED` ((void*)-1), not NULL;
the opener only rejected NULL, so it published a bad `read_mirror` that would
fault on `MAP_FAILED+0x200`. Fixed in commit f323673 by normalizing/rejecting
MAP_FAILED with a regression test. The HIGH authority-lifetime bug is also
fixed: the `/dev/mem` mapping is retained while a quiesce generation returns
EAGAIN and unmapped only after a successful join; `check-cec-authority-lifetime`
forces a timed-out generation and then a completed one, and fails if the old
unconditional unmap is restored. The HIGH CEC suspend/resume bug is fixed too:
suspend clears opening/session/closing/job/reply state, hands the owner to the
cleanup worker and waits for it because the host has no retry for a SUSPENDED
module; resume reaps, reopens authority, restarts polling and re-acquires.
`check-cec-suspend-resume` fails without the state clear. `mod_cec`
c8f4138c.... The HIGH IR helper defects are fixed: reads are bounded to the
assembly buffer's free space (a 7+65-byte split used to reset/desync), the
header pins the 8-byte record (code@0/aux@4/flag@5) with `_Static_assert`
(ARM probe symbol size 8) and the writer zeroes padding, the forked helper
marks every fd above stderr close-on-exec (UART now `O_CLOEXEC`), and
`blast_helper_stop` uses `WNOHANG` only (100 ms after SIGTERM, 100 ms after
SIGKILL) with a retained-pid retry instead of a blocking `waitpid`.
`check-ir-helper` fails if the old read or a no-op CLOEXEC sweep is restored;
ARM `mod_ir` 87d2f16b..., `oa-ir-blast` 36ef3665.... The last review HIGH is
also fixed: amp mute/balance are typed `OA_AMP_JOB_MUTE`/`BALANCE` jobs on the
owner worker, using the mute record/level mapping and reg4-then-reg5 writes;
the single ordered slot still returns `-EBUSY` while Init is pending or its
result is untaken, and `poll_result` never overwrites the Init result with a
later mute/balance completion. `check-amp-owner-jobs` and
`check-audio-amp-jobs` pass (worker-only callback assertions; negative checks
for allowing a second pending submission and for overwriting the Init result);
ARM `mod_audio_amp` 67d34652.... The tuner p4 MEDIUM is fixed too:
`oa_nim_raw_channel_setup_dvbt` copies the recovered 0..2 operand into
`demod[4]` instead of a boolean and rejects p4>2; `check-tuner-backend`'s
p4=2 case fails with the boolean form. ARM `mod_tuner` 1896d578.... The panel
MEDIUM is fixed: Open/Set 0 is treated as a definite vendor failure, a failed
Open closes any cached fd and retries, failed Set keeps the last applied
percent, and `iface_get` returns -1 until a set succeeds; `check-panel-curve`
fails if the results are ignored. ARM `mod_panel` 46a3c3ff.... The CEC reply
queue is fixed: a failed submission drops only that record, replies are never
sent after close, and a successful release clears the queue;
`check-cec-reply-queue` fails with the old drop-all behavior. ARM `mod_cec`
5083aee9.... The last MEDIUM is fixed: amp Init may be retried after a failed
result (success stays final), and the module now has suspend/resume hooks that
tear down the owner/I2C and restart/republish; `check-audio-amp-jobs` covers
both. ARM `mod_audio_amp` 1c9553a3.... Only LOW review items remain. The
close-path wording was corrected to drop unproven "only reboot" claims.
Reports: AGENT-REVIEW-2026-11-07, AMP-BALANCE, AMP-JOBS, AMP-RETRY-SUSPEND,
TUNER-P4, PANEL-HAL-ERRORS, CEC-REPLY-QUEUE, IR-HELPER.

TAKEOVER-IR-2026-11-05: opening `/dev/ttyS2` is not sufficient for physical IR
under a replacement. The stock parser also polls `DEV_Ir_GetKey`
(`NDAL_VideoExt_BLAST_RX`, V4L2 control 0xf25). The BLAST common fd in the live
stock process is **222 = `/dev/video28`**, the RC type is **1** (protocol 4),
and `BLAST_RX` returns **0 when a key is present** (nonzero is the no-key/debug
path). A raw `open()` fd is not enough; use `v4l2_open`/`v4l2_close`. The BLAST
code carries the profile RC code in its low six bits (Right 22, Down 19, Up 20,
Left 21), bit `0x800` is the RC5 toggle and `flag` is press/release. Earlier
"no BLAST keys" and "MCU handshake missing" conclusions were implementation
errors, not hardware limits. Repeated protocol changes still leak kernel
opens (`DRV_BLAST_Close: over limit`) until reboot; a clean single open works.
The ttyS2/MCU `_HW_MCU_RcInit`/STBC path is a separate fallback, not required
for this remote.

STOCK-PARITY-2026-11-05: P1 stock portal is another pre-correction BGRA
capture and is blue-shifted; the corrected copy is recorded with raw/corrected
samples and geometry. capture_compare.py supports explicit BGR correction,
named regions and JSON, and exactly reproduces the prior portal AE/RMSE
measurements. A fresh apps-grid comparison is prepared with
apps-grid-regions.json and `make compare-stock-apps-grid`, which refuses until
the stock capture exists. Host404 ok, verify45. No stock apps-grid capture,
pixel parity or TV access; the geometry is firmware-grounded but not an
observed stock layout. Reachability audit: navigation code 0x80 constructs FullScreenPortalDialog;
senders are doNavigateFullScreenMarket (0xd1aa2c, market return 0x29a) and
OperationFinder::handleOperation case 0x79 (0xd3e6a0), proving conditional
compiled entry paths; a stock key path on this model is unverified. The
+0x1fc/+0x200 contradiction is resolved:
RectHandler transforms named rectangles before storage; rowPos is the
transform's own mask, so stored rowPos is the cell surface and the fields
reduce to zero-width horizontal masks, not -1015/+1005. check-vgrid covers
first/last cells and a nonzero mask. Operation-0x79 UI mapping and stock
capture remain open.

STOCK-APPS-GRID-PARITY-2026-11-05: the stock full-screen Apps page was
captured read-only after DIAL MENU/Apps navigation. Its layout is a solid
#481730 top strip, background_fullscreen gradient, 5 columns of 294x165 tiles
at cell+7,+7 on 310/230 pitch, focus painting only the 310x230 orange cell
backdrop (the image does not expand), and a white scrollbar over #811924 at
x1750,180..868. paint_apps now renders this stock mode when
background_fullscreen is present. Firmware-dump corpus comparison improved from
AE29.56%/MAE8 75.38 to AE0.0629%/MAE8 0.160. The tile scaler now matches the
firmware OpenGL path: createTexture 0xb32eb0 selects GL_LINEAR_MIPMAP_LINEAR
plus glGenerateMipmap for UIImageScalingType 1..3, and setApplicationImage
0xd21000 uses type 1. Host423 ok, verify45. Limits: exact vendor bitmap fonts;
JPEG staging uses TurboJPEG FASTDCT; Mali's mip kernel is box-assumed; residual
per-cell sampling/source differences; fb1 not HDMI/cold-start scanout.
2026-11-17 correction: the focused app label's 2 px residual came from
centring the ink bbox instead of the recovered physical width + first-bearing
adjustment (UI-HORIZONTAL-ORIGIN). `common/apps_label.c` now uses
`oa_font_text_draw_line` alignment 3 and a new `check-apps-label` test
distinguishes the rules (old placement exits 134). Re-rendered label bbox is
918..998 vs stock 919..999: 1 px left, down from 2. The remaining pixel needs
the unreduced HorizontalMaskScaleTransform of the BinSVG 377 `text`
(236,214,564,254) inside `mRowM` (210,36,570,216) onto the 310 px cell; do not
fit a +1. Evidence: `artifacts/analysis/ui-apps-grid-label-2026-11-17/`.

CHANNEL-RUNTIME-ORDER-2026-11-05: the channel UI now has a runtime-order
path. A channels module parses the recovered ACTIVECHANNELLIST XML into an
order-preserving, bounded list (transactional replacement, entity decode) and
publishes it; ui_vendor prefers it with an amber marker naming the missing LCN/
visibility data, falling back to stored order with the red provisional marker.
channel-ingest/clear/state/list expose the mode over the socket. Host423 ok,
verify45; ARM/qemu passes. This is the ingest path, not live EASI: testtool is
still disabled, ACTIVECHANNELLIST lacks LCN/visibility, and no stock
channel-list geometry capture exists. The read-only fb1 check showed the stock
no-signal frame; stock apps-grid pixel parity still needs an owner-provided
apps-grid screen or HDMI capture.

CHANNEL-LIST-GEOMETRY-2026-11-17 corrects the missing-capture/geometry part:
`artifacts/protocol/p0/04-channel-list.png` is a real stock channel-list
capture, and BinSVG record 80 (`DialogAdvancedChannelList.svg`) supplies the
panel 0,0,780,1080, banner 0,0,780,162, tabs 12..262/264..514/516..766 at
y100..159, filterInfo 123,50,766,95 and list 19,179,769,1090. The capture
(BGRA-corrected) gives rows 19,195 748x66 pitch75, 11 visible (listbox
insets 16/10), focus #FE9419
with 40 px #7E000A number/name text and 34 px white normal text, and a white
ATV marker. `common/channel_layout.c` + `check-channel-layout` encode and test
these. 2026-11-17: a default-off `ui.channels_stock=1` mode paints the stock
panel/banner/tabs/rows with the matching vendor font records (7 title,
12 subtitle/selected tab, 4 unselected tabs, 16 normal rows, 18 focused row,
1 ATV marker). `check-ui-channels-stock` covers the fills/rows and
`check-ui-channels-stock-capture` compares the real-font render to the
corrected capture: panel MAE8 2.314, banner 1.393, tabs 0.132, list 2.510,
focus row 1.510, row 2 2.581, scrollbar 8.319. The tab labels use captured ink
anchors and the unselected 1 px #CC6B74 border; the subtitle uses font 5 at
123,63. The
provisional screen remains the default; the `channel_small` header icon is
wired/staged, Up/Down/Select/Exit is tested (Select emits index 1 `C07`), and
portal rail 3 (monitor/Zenders, shot-launcher sidebar) opens the screen only with `ui.channels_stock=1`. The
stock renderer/input also prefer the ingested runtime active list; a 3-entry
ingest test reports `Runtime A`. The scrollbar is wired from createScrollBars
(768..771 x 195..1011, 11 visible, min bar 36); the 67-row fixture yields a
133 px bar by the shipped formula (capture white grip 134 px at y196, a 1 px
edge/antialias). Live EASI/LCN/visibility, paging and scanout remain open.

PVR-STOCK-LAYOUT-2026-11-17: the stock PVR list is BinSVG 692
(`DialogPlayList.svg`) with panel #DCDBDA, header #481730 at 9/10 (87,43,65),
subheader #010101 at 3/10, rows 26,222 1860x66 pitch75, name/time/duration
columns 181/815/1307 and five text tabs
(HLP_PLAY_OPTIONS/EDIT/DELETE/SORT/SETTINGS). LIBRARY resolves to
"Opnamebibliotheek" (dut, checked with common/langprofile.c) and the columns
come from SVGFullScreenListDialog keys NAME_TITLE/START_TITLE/DURATION_TITLE
(dut Naam/Start/Lengte). createComponents maps recordingIcon 55,237 to image
0x36 (icon_record_small.png), newIcon 93,237 to 0x116 (icon_right_arrow),
lockedIcon 1793,237 to 0x1e (icon_lock), playbackIcon 1833,237 to 0x115
(icon_play_disallowed), partialIcon to 0x114 (icon_exclamation_mark, no rect
in 692) and serviceTypeIcon 1735,236 to 99/6/8 (lost_signal/tv_small/
radio_small). Only recordingIcon is painted, for OA_PVR_RECORDING.
refreshSpaceUsage uses USED/RESERVED/FREE_SPACE_INFO_TITLE + " MB" (dut
"Gebruikte ruimte: "/"Gereserveerd: "/"Vrije ruimte: ") but OA_SVC_PVR has no
disk stats. `common/pvr_layout.c` + `check-pvr-layout` encode/test the layout;
a default-off `ui.pvr_stock=1` SCREEN_PVR lists OA_SVC_PVR rows
(name/start/length/recording icon/focus) and `check-ui-pvr-stock` passes with
a real-font/real-icon recorder candidate. 2026-11-18: the indicator rules are
recovered from SVGFullScreenListDialog::updateRecordingIndicators 0x00df7788
(recording +0x1c; new +0x1c==0 && +0x1f==0; lock +0x1d==0; play-disallowed
+0x1e==0; radio/TV +0x24==2; the partial >=1 branch is unreachable), read
through an optional `pvr.meta` v1 service and tinted with the rects' #111111
stroke; the mod_pvr stub publishes no meta, so the state recording icon is the
fallback. check-ui-pvr-stock renders row 1 recording+TV and row 2
new+lock+play-disallowed+radio. No stock PVR capture, exact tab font, space
values, scrollbar art, recording engine or scanout; recorder evidence only.

EPG-STOCK-LAYOUT-2026-11-17: the multi-service EPG is
MultiServiceTimelineScheduleDialog (internal EPGTimeline) over DialogEPG.svg
(BinSVG 101). PROGRAM_GUIDE -> "Programmagids"; date
"<weekday-short> %02u/%02u/%u" and start/middle/end "%02u:%02u" from
TimeDateServices. createServiceList splits the list at service.x1 =
list.x + EPGServiceListBox.width + 1 -> service column 3..644, timeline
644..1920,319..1043 (width 1276). ServiceTimelineBox::createButton computes
x = width*(eventStart-windowStart)/interval and x1 clamped to width, in
seconds; ListTimelineBox zoom steps 3600..14400 s with an initialized 7200 s
default. The five tabs are text buttons (NOW_NEXT_SCHEDULE, HLP_FILTER,
PREVIOUS_DAY, NEXT_DAY, EXTRAS). `common/epg_layout.c` + `check-epg-layout`
encode/test the rects, split, spans, instant x, explicit-pitch rows and tabs.
A default-off `ui.epg_stock=1` SCREEN_EPG paints the chrome, i18n
title/date/times, service rows and OA_SVC_EPG bars; rows paint only with an
explicit ui.epg_row_pitch because SVGListBoxBase::rowHeight is art-derived and
not pinned. `check-ui-epg-stock` passes and the real-font Dutch candidate is
epg-stock.png. 2026-11-17 follow-up: SVGServiceEventButton::resetSVGNames
0x00dd5404 selects serviceBFA/UFA/FI/UFI (BinSVG 456..459) with recovered
row/time/text fills (FA #F7941E/#D37B1C/#7E000A; UFA #7E000A/#6D010F/white;
FI #EDEDED/#D8D8D8/#7E000A; UFI=UFA fill) and the bars now use them.
showSynopsis 0x00dca1b0 selects record 102 (hideSynopsis returns to 101);
`ui.epg_synopsis=1` renders event title, HH:MM-HH:MM, vendor duration
(%dh %dm / %dm %s) and one clipped description line; the bottom area keeps
the timeline (EPGListBox 0,570..1920,1077 split at 641) with service names and
event bars, with the real-font candidate epg-stock-synopsis.png. The top-band header fill is a family
inference (#481730) pending a capture; exact tab font/icons, selection, synopsis
event image/bottom rows/wrapping, day navigation, live EIT and scanout remain
open. Recorder evidence only.

GUIDE-OPTIONS-2026-11-18: EPG Select opens GuideEventOptionsDialog
(showGuideEvent 0x00dce401; dialog name GuideEventOptions) whose base
OptionsListDialog uses DialogOptionsList.svg (BinSVG 151): bgTextbox
610,806,1310,909 white 7/10, itemPos 610,844,1310,920 #010101, title
634,750,1320,825. calculateItemPosition 0x00ea963c uses pitch 65/height 76;
calculateHeight 0x00ea9700 is 65*count+16; reposition 0x00ea9894 shifts by
base.y1-(height+title.y1) but the base rect is runtime BSS (0x1a1a464), so the
absolute anchor is unpinned and the screen takes ui.epg_options_offset_y
(0 = resource). init 0x00ea5919 adds VIEW_CHANNEL; enhanced: RESTART (restart
URL) else HLP_WATCH (on-demand==2), MORE_INFO (no-information==0); no enhanced:
MORE_INFO; addServicePlayerButton 0x00ea572c adds LAUNCH_SERVICE_PLAYER when a
player is available. OnDemandProgram: HLP_WATCH, MORE_INFO, player. Labels dut
"Zender kijken"/"Restart"/"Bekijken"/"Meer informatie"/"Player lanceren";
selected #FE9419/#7E000A, unselected #010101/white. `common/guide_options.c` +
check-guide-options encode the geometry/height/rules; `ui.epg_options=1` opens
the overlay (Up/Down, Select logs+closes, Exit), with enhanced/description as
the available inputs and restart/on-demand/player 0 (no backend). The
full-screen background/anchor and actions remain open; candidate
epg-stock-options.png.

EPG-SELECTION-2026-11-18: `MultiServiceTimelineScheduleDialog` gives the EPG
keys: `onUpDownPress` 0x00dcd6a1 selects the service row, `onScrollTimeline`
0x00dcd531 maps Left/Right to `ListTimelineBox::scrollLeft/Right`
0x00dc7175/0x00dc7265 and the focused `ServiceTimelineBox::scrollLeft/Right`
0x00dd500d/0x00dd5165, `onSelectPress` 0x00dce625 opens
`GuideEventOptionsDialog` (showGuideEvent 0x00dce401; options unrecovered) and
`onInfoKey` 0x00dcd234 toggles `showSynopsis`/`hideSynopsis` (102/101). The
focused event rule is `ServiceTimelineBox::setFocusedEvent` 0x00dd4c5c: first
event whose end is after the focus time, else the last; `setFocusTime`
0x00dc7098 uses now inside the window and the window middle otherwise. Focused
bars take FA when running and FI when not; unfocused UFA/UFI. `oa_epg_focus_event`
encodes the rule; `ui.epg_stock=1` tracks epg_sel/epg_event with Up/Down and
Left/Right. Our shell has no INFO RC id, so the synopsis toggle is
`ui.epg_info_key` (0=disabled); Select logs the unrecovered options dialog.
The record-102 event image (62,299..382,479, 320x180) comes from
`ImageHelper::displayEventImage` 0x00de660c (`EnhancedServiceEvent::getImage`,
service-image fallback) and is drawn from the optional `epg.image` v1 provider
(borrowed RGBA, scaled); absent provider = blank. `check-ui-epg-stock` covers
selection, FI style, the scaled image and the INFO toggle. Recorder only.

PVR-SCROLLBAR-2026-11-18: the PVR list track is record-692 1910,217,1920,974
(10x757) and the synopsis track record-693 1910,404,1920,984 (10x580). The
screen uses the shipped SVGScrollBar::calculateBarSizeAndPosition with the
20+16 px skin caps (min 36) and the row-pitch page size (10 normal / 7
synopsis); 2 jobs draw no bar, 12 jobs draw a 630 px white bar at the track
top (pvr-stock-scroll.png). The record names no scrollbar skin resource, so
exact PVR scrollbar art remains open.

CHANNEL-GOTO-2026-11-18: AdvancedChannelListDialog::onDigitPress 0x00e7cb18
opens the modal GotoServiceDialog (GotoService) from DialogGoToService.svg
(BinSVG 116): main_rectangle 0,0,540,239 white, serviceNumber -133,98,377,298
authored, animation 0,308,100,408. init 0x00d2296c uses dash/bigFont/
serviceNumber, text entry mode 11, font 15, states 395..398; onDigit
0x00d2262c forwards and restarts a 1500 ms/3000 ms timer; Select 0x20e or the
timer calls findServiceAndEndDialog 0x00d223f8, which reads getNumericContents
(decimal, leading zeros) and looks the number up in the service list; the
result selects the list item. `common/goto_service.c` + check-goto-service
implement the layout/entry/value/lookup. `ui.channels_goto=1` opens the
overlay on `ui.goto_digit_base` digits (0=off; our Select id 53 collides with
ASCII '5'), Select resolves against runtime RSN else lcn/channel_no and moves
the focus, Exit cancels. The authored number x and entry ink are unpinned, so
the screen centres the digits at 122,198 in #231F20; the timer, animation and
dialog position remain open. Candidate stock-goto.png. **Superseded** by
STOCK-UI-LIVE-CAPTURES-2026-11-19 for the rendered position/ink: the live
1500 ms dialog is a 167x167 #481730 box at (41,45) with white centred ink, and
the modal is guarded by a non-empty list.

CHANNEL-EDIT-2026-11-18: `ChannelEditOptionsDialog` (internal
`ChannelEditOptions`) uses `DialogEditOptionsList.svg` (BinSVG 100): panel
0,35,780,1080 white, left strip 0,160,142,1080 #010101 at 6/10 (composed 103),
content 142,160,782,1080 #3F0B13, list 152,211,768,1059. initialiseFields
0x00e8decc adds, in order: ADD_TO_HOME (single selection, not at home),
MOVE_TO_POSITION (multiple), DELETE/REMOVE (not Rovi, deletable; REMOVE for
multiple), EDIT_NAME (editable, single), HLP_LOCK_UNLOCK,
HLP_FAVOURITE_ADD_REMOVE + " " + FAVOURITES, HLP_TAG, HLP_TAG_ALL. Rows use the
70 px settings step/66 px art. `common/channel_edit.c` + check-channel-edit
cover the layout/catalogue/visibility/labels; `ui.channels_edit=1` opens the
pane on Select over the edit tab (Up/Down/Select/Exit), and the option actions
are not implemented. Dutch candidate stock-edit.png.

CHANNEL-FILTER-2026-11-18: `ChannelListFilterSortDialog` (internal
`ChannelListFilter`) uses `DialogFilterSortSelector.svg` (BinSVG 636): panel
60,117,666,467 fill #494949 with #DCDCDC border. initialiseFields 0x00e8f1a4
gives CHANNEL_TYPE (ALL/DVB_AERIAL_ONLY/DVB_CABLE_ONLY/DVB_SATELLITE_ONLY/
IPTV_ONLY/ANALOG_ONLY), FILTER_TV_RADIO_LABEL (TV_ONLY/RADIO_ONLY/TEXT_ONLY),
FREE_PAY_LABEL (FILTER_FREE/FILTER_ENCRYPTED), FILTER_LETTER_LABEL (A-Z) and
SORT_LABEL (SORT_NUMERIC/SORT_ALPHABETIC); the HD values are literal but the
item label is not in the profile. Rows use the captured 70 px settings step
and 66 px row art (5 visible). `common/channel_filter.c` + check-channel-filter
cover the catalogue/layout/navigation; `ui.channels_filter=1` opens the popup
on Select over the filter tab (Up/Down item, Left/Right value wrap, #FE9419/
#7E000A focus, Select/Exit close). Applying the filter view is not recovered.

CHANNEL-KEY-PATH-2026-11-18: `AdvancedChannelListDialog` recovers the stock
keys. `onLeftRightPress` 0x00e7e23c forwards Left/Right to the tab bar
(mirror-swapped), so they move the watch/edit/filter focus; `onUpDownPress`
0x00e7ad28 forwards to the list; `onSelectPress` 0x00e7e2e4 dispatches
displayFilter/displayService/displayEdit for the filter/watch/edit pane;
`onDigitPress` 0x00e7cb18 opens the modal GotoServiceDialog and sets the
selection; MENU 0x210 ends to 0x29a (portal) and GUIDE sends navigation 0x0b
(EPG). The stock ui.channels_stock mode implements tab focus and watch-pane
Select (action emitted), with edit/filter panes and GotoServiceDialog open;
`check-ui-channels-stock` covers Right/Left/Select and the capture check is
unchanged (panel MAE8 2.314).

PVR-MODULE-2026-11-05: the PVR service is now a real mod_pvr with a
vendor-shaped backend boundary (integer recording id, start/stop, index query)
and a persistent offline stub. pvr.path stores up to 256 jobs atomically with
monotonic ids; cancel only moves scheduled jobs; corrupt files fail closed.
Unit and real socket tests cover add/list/cancel/reload and cross-process
persistence; host421 ok, verify45; ARM/qemu passes. Stub only: no active
recording, timeshift/playback, storage/conflict/series engine, vendor SQLite
metadata or repeat-day expansion. No TV access.

LIVE-MODULE-ACCEPTANCE-2026-11-05: the ABI 3 ARM core, mod_epg and mod_tuner
were executed on the TV from /tmp under stock Aurora after on-device hash
verification. Real-socket load/start/scan/reload/stop/unload passed; the tuner
scan reached 12 services with lock/signal transitions and fed 12 EIT events
into mod_epg, whose query returned the expected event/metadata. Exact-PID
shutdown, socket/staging removal and unchanged stock pids (1967 1785) were
verified. This is CPU-only: no fb1/display/HAL/device access, no testtool, no
vendor backend or cold startup. Testtool TCP1986 is still disabled; the owner
decided on 2026-11-05 not to enable it now and to skip fb1/display until an
ownership window. No profile/process/watchdog/display state was changed.

TUNER-NIM-MODULE-2026-11-05: the tuner contract now has a vendor-shaped NIM
boundary (oa_nim_ops) mirroring DEV_NIM_DTV_StartTune(path,params,status),
MonitorTune, StopTune and the signal getters. Only an offline stub backend
exists: paths 1/2/3/5/7, status 3/4 lock words, frequency in kHz,
strength/quality uint32, float BER/SNR and UNC 0xffffffff. mod_tuner publishes
`tuner`, maps DVB-T/C/S/IP (analog ENOTSUP), advances 25% per status poll while
calling monitor/signal, and pushes synthetic EIT sections into `epg.ingest`
when present. A NIM unit test and real socket test cover metrics, scan,
cancel, reload and EPG query results; host419 ok, verify45; ARM/qemu passes.
Stub only: no tuner hardware, transponder scan, demux/PID assembly, real
service discovery, vendor execution or live backend. No TV access.

EPG-EIT-MODULE-2026-11-05: DVB EIT sections are now parsed (0x4e..0x6f,
section-syntax/length/MPEG-2 CRC checks, MJD/BCD time validity, short-event
descriptor name/text, actual/running/version) and fed into the EIT schedule
cache by a real mod_epg. It publishes `epg` (query) and `epg.ingest`
(feed/clear/count), clears on start/reload and replaces matching
(service,event) keys. Control exposes epg-ingest/epg-clear/epg-count, and a
real socket test covers ingest, replacement, bad CRC, non-current sections,
clear, reload and stop/unload. Host417 ok, verify45; ARM mod_epg and qemu
parser run pass. Limits: complete pre-assembled sections only, no PID/EIT
filters, section merging, CRID/first-showing, persistence or live tuner source.
No TV access.

EIT-TS-DEMUX-2026-11-05: the tuner now has a real MPEG-2 TS EIT source
(`nim-ts-replay`, `tuner.ts_path`) instead of synthetic sections only. The
demux filters PID 0x12, validates 188-byte packets, handles adaptation fields,
continuity duplicates/discontinuities, PUSI pointer fields, split/back-to-back
sections and 0xff stuffing, and caps sections at 4096 bytes. mod_tuner opens it
on start and feeds epg.ingest during scans. Unit demux/replay tests and a real
Unix-socket replay produced epg-count 2 with both events; host423 ok, verify45,
ARM/qemu passes. Limits: replay file only; NIM tune/signal still stub; fixed
PID; no live demux/hardware, CRID or persistence; no TV access.


NDAL-TUNER-BACKEND-2026-11-05: the tuner boundary now has a selectable
live-capable NDAL adapter. It opens `/dev/dvb/adapterN/frontendN`, tunes DVB-T
with `FE_SET_FRONTEND`, reads lock/strength/SNR/BER/UNC with `FE_READ_*`, and
resolves the shipped `Nd_NIM_SetScanMode/GetFrequency/GetDeliverySystem/
GetSymbolRate/SetTsOutput/SetStandy` symbols from `libNDAL_EX.so` via dlopen.
`tuner.backend=ndal` selects it; the default remains the stub. Mock ops tests
cover open/tune/scan/frequency/status/metrics/close and error cleanup; host423
ok, verify45, ARM/qemu. Limits: mock only; DVB-T tune only; no live EIT/demux
or PVR stream; hardware lock/signal/scan and cold start/display remain
owner-gated.

EIT-DVB-DVR-2026-11-05: the tuner now has a DVB section-filter EIT source
(oa_eit_dvb_ops: demux open, PID 0x12 filter, section read/close) attached to
nim-ndal via `tuner.eit_demux=adapter:index[:pid]`, lazily opened and closed
on stop. The PVR side has a mockable DVR sink (oa_dvr_ops/open/write/flush/
close) with partial-write handling. Mock tests cover EIT filter/section/error/
lifecycle and DVR lifecycle; a new Unix-socket mod_tuner reload/re-scan test
keeps the TS EIT replay and EPG state. Host424 ok, verify45, ARM/qemu. The
first close path called POSIX close and skipped Hal_Demux_Dvb_Close; that
claim is superseded. The Ghidra ARM listing of libNDAL3.so (MD5
c842bad804302ec822076c3d9d3ce31d) shows Close at 4e7b9c48 does ioctl 0x6f2a
then close and returns close's r0, Set_Sectionfilter at 4e7ba12c takes the
PID-only seven-argument call (flag byte selects flags 5) and returns 0 or -1,
and Dvr_Open at 4e7b9f44 uses mode 0 as O_WRONLY. next now requires one
section (length field 4..4093, byte count 3+length). stop closes a lazy EIT
fd when the frontend is closed. HAL -1 with errno 0 is -EIO. nim_stub and
pvr_stub passed again on host, ASan/UBSan and ARM/qemu. Full host424/verify45
was not re-run. Limits: mock only; PID-only filter; DVB-T tune only; DVR
sink not scheduler-driven; hardware acceptance and cold start/display remain
owner-gated.

BROADCAST-VENDOR-FIELDS-2026-11-05: the broadcast contracts now carry the
recovered vendor fields. oa_tuner_status has lock/strength/quality/unc and
float BER/SNR (unc 0xffffffff unknown), oa_epg_event has
program_crid_id/running_status/first_showing/state/version/actual, and the PVR
request/job carry repeat days and start/end padding. The fixture and control
socket/CLI expose them, and pvr-add accepts an optional
`repeat start_pad end_pad` group. Added an in-memory EIT schedule cache keyed by
(service,event): seconds start+duration query, exact get, now/next, capacity and
bounded titles, built on common/eit_time.c. Host415 ok, verify45; ARM/qemu
passes. Fixture/project code only: no vendor execution or hardware, no CRID
string resolution, EIT filters, persistence, series/conflict handling, and no
EITEventRecordList find/remove semantics. No TV access.

VENDOR-BROADCAST-ABI-2026-11-05: aurora.elf grounds the broadcast contracts.
EIT ranges are uint32 Unix seconds decoded from MJD (>=40587) + BCD hh/mm/ss,
with duration appended; 0/0 is empty, 0/0xffffffff infinite. Range algebra
(merge/grow/shift/clip/moveInto) has vendor-specific sentinel and clip-edge
behaviour. Vendor EPG queries take (DateTime seconds, duration seconds, service
index), identity is (service id, EIT event id), and ScheduleEvent persists
StartTime/EndTime/FirstShowing/ProgramCridId. ScheduleEvent text is joined from
ProgramInformation. Tuning goes through DEV_NIM_DTV_StartTune(path, params,
status) with lock/strength/quality/BER/SNR/UNC getters; PVR uses
DvrController recording ids, index-based queries and EASIReminder+
explicit start/end scheduling, plus NebulaPvrRecordingScheduler handles with
repeat/padding. common/eit_time.c reimplements the recovered codec; host414 ok,
verify45; ARM/qemu passes. Static RE only, no vendor execution or TV access;
contracts not yet extended with the missing fields.

BROADCAST-IPC-2026-11-05: the tuner/epg/pvr fixture contracts are now exposed
through the control socket as tuner-state/scan/cancel/select, epg-query and
pvr-list/add/cancel. Argument validation happens before service lookup and
handles are released per call. tests/broadcast_ipc.cjs drives the real binary
and fixture through scan/select/cancel, EPG windows/caps, PVR ID/cancel/repeat,
reload reset, stop->ENODEV and shutdown; host413 ok, verify45. Fixture backend
only: no tuner/EIT/PVR hardware, vendor backend, UI or persistence. No TV
access.

BROADCAST-FOUNDATION-2026-11-05: added project-internal tuner/epg/pvr v1
contracts and a host fixture. Tuner scan state machine, EPG overlap/bounds/
caps, PVR add/list/cancel and reload/teardown pass; host412 ok, verify45. These
are fixture contracts, not vendor ABI or hardware parity: no tuner scan, EIT/
EPG semantics, recording engine, production module, UI or persistence;
CLI/socket coverage was added later in BROADCAST-IPC. No TV access.

TUNER-VENDOR-CHANNEL-2026-11-07: `HAL_Demod_User_Initialize` and
`HAL_Demod_User_SetChannel` are exported by **aurora.elf only**, not
libNDAL3/EX; `HAL_Demod_Set` is the linkable NDAL tail. A replacement cannot
call the Aurora-only symbols, so the DVB-T SetChannel body is reproduced:
build the recovered 0x5c record (freq kHz `+0`, bandwidth MHz `+4`, IF mode
`+0x10`, p4 `+0x14`, signal type 2 `+0x1c`, `ff ff ff 00` `+0x24`), run the
MxL661 DVB-T program sequence, then `HAL_Demod_Set` with
`demod[0]=0x12`, `[1]=bandwidth_MHz`, `[4]=p4`, `[5]=1`, `[0x14]=freq_kHz`.
`tuner.vendor_channel=1` selects it; no duplicate `program_tuner`. Host tests
and one no-RF TV run pass. No RF tune/lock acceptance, no execution of the
Aurora-only symbol, and the 6/7 MHz/platform-IF-mode variants remain
unvalidated. Report: TUNER-VENDOR-CHANNEL-2026-11-07.

PANEL-BACKLIGHT-2026-11-07: the stock process's populated descriptor table
shows backlight id `0x6c` -> pin 108 -> PWM channel 0 (`astPwmBasePin`
`0x175f320`); `gu32PanelFreqInHz` is 30000, `genPwmdimMode` 0 and the current
level 1000. `mod_panel` defaults were corrected from 20000 Hz/mode 1 to
30000 Hz/configurable `panel.mode=0`; the open request remains mode 1. A clean
50% run loaded `plat_stub` + `panel`, opened `/dev/ntkled` and reported
`panel-state 50`, but no measured/owner-confirmed brightness was obtained. The
same run's negative no-dimming result is explained by a units bug, not a wrong
path: `DEV_PANEL_SetPWMBacklightLevel` produces a 12-bit duty, and
`plat_set_dimming` @0x0092e668 converts it with `duty<0x1000 ?
duty*1000/4095 : 1000` before `Hal_Pwm_Set_ByChannel`; the module had passed
`0..4095` directly, saturating 50%/100%. It now converts once at the HAL
boundary, and `check-panel-curve` asserts 1000/600/200 for 100/50/0%. Visible
brightness, panel power and resume remain unaccepted. A first stage
accidentally used the real `mod_plat`; it was restored by reboot and is not
panel acceptance. `DEV_PANEL_PowerSequence` @0x00857ac0 is not a boot
initializer: its callers are `ICE_HardwareActiveStandby` and the
`PLAT_SYS_PowerOffNow`/`Reset`/`PowerSavingNow` paths, so the boot logo/panel
power comes from xboot/kernel/PreInit. The standby polarity was recovered
read-only (PANELPWR pin110 on=1/off=0; BKLTPWR pin111 on=0/off=1 on the live
profile), and `mod_panel` now implements the recovered LVDS/PWM/power order
behind `panel.standby=1` (default 0) with `check-panel-standby` asserting the
exact order and testing a wrong order as failure. The live panel-extra delays
are 30/580/220/30 ms + a 70 ms pre-backlight delay, and TCON PMIC is disabled
by `+0x4a == 0`. The sequence has not been run on the TV; standby/suspend
remains unaccepted. Report: PANEL-BACKLIGHT-2026-11-07.

AUDIO-CEC-TAKEOVER-2026-11-07: the first audio/CEC control-plane group is not
hardware acceptance. The `audio_amp_profile` config key is
`amp_profile.hwprofile`; using `audio_amp_profile.hwprofile` makes start return
EINVAL (the ARM parser on `/conf/mb230_hwprofile.bin` returns rc0, 12Watt,
prescale27). With the correct key, plat stub + audio_amp_profile + audio_curve +
audio + cec start; profile query 12Watt/27/5/5/128, curve50=8137,
`audio-state` enabled0 volume-1, `cec-state` supported0 local1. The host opens
no snd/i2c/video28/ntkcec fd; no volume/mute/amp or CEC bus operation. Read-only
mixer values0 and amp 1b/05/05 are unchanged. Native amp and CEC hardware
backends remain open. Report: AUDIO-CEC-TAKEOVER-2026-11-07.

CEC-RAW-BACKEND-2026-11-07: the native CEC path is wired behind `cec.enable`
with a read-only `/dev/mem` authority check at `0xfc040200` (bit1 must be set;
the TV read `0x000001ab`), async owner acquire/receive/send, a 100 ms poll and
`cec-open`/`cec-close`/`cec-send`. A clear authority bit fails closed because
no userspace STBC `0xf011` write path is recovered. Hardware: after stock
SIGTERM, the kernel thread `DRV_CEC_CALLBACK` still held the KER_CEC exclusive
semaphore (`kcec: CEC Try lock fail`), so the raw open returned EPERM and no
CEC frame was sent or received. Stock restore by reboot created its own
callback thread. This confirms the close/open defect from CEC-OWNERSHIP:
process death is not a graceful CEC release. Follow-up: `ICE_CECClose`
@0x806e44 is a debug-only stub, `PLAT_CEC_Close` @0x88bff4 is never called
internally, and `NDAL_VideoExt_CEC_Init(NULL)` from a new process reports
success without stopping the orphaned kernel thread. No tested userspace
stock-close trigger was found for the SIGTERM case (indirect callers were not
exhaustively checked); a raw takeover still needs an early boot-order start or
shared stock-owned monitoring, not a driver-global patch.
Report: CEC-RAW-BACKEND-2026-11-07.

INPUT-PVR-TAKEOVER-2026-11-07: `mod_ir` used `dlopen` without `-ldl`; the TV
preflight rejected it (`undefined symbol: dlopen`, fixed to NEEDED libdl).
More importantly, `NDAL_VideoExt_BLAST_RX` blocks in `blast_io_get_key` and
was called from a 50 ms host timer. The single host thread then blocked and
every control command timed out; a poll-readiness gate did not help. BLAST RX
now runs in the killable `oa-ir-blast` child, which owns `/dev/video28` and
writes fixed 6-byte records to a pipe2 stdout; `mod_ir` emits on the loop and
SIGTERM/SIGKILL/reaps the helper. The fake blocking-lib test passes; real
BLAST shows host main `poll_schedule_timeout` and child `blast_io_get_key`,
source/PVR commands responsive, quit clean with no helper, and `reload ir`
changes the helper pid (6277->6300) cleanly. A `fcntl` binding required
GLIBC_2.28 on the TV's glibc 2.23; `pipe2` (GLIBC_2.9) fixed it. Physical
remote press/repeat/release remains unverified. Report: IR-BLAST-HELPER.
With BLAST off, source-select 17 (vin3) then 0 (vin1)
and offline PVR add/cancel work. Report: INPUT-PVR-TAKEOVER-2026-11-07.

EASI-PROBE-2026-11-05: testtool TCP1986 exposes read-only GETCHANNELLIST
(RSN/name) and ACTIVECHANNELLIST XML (RSN/name/handle/ONID/TSID/SID/type). A
whitelist-only probe client with bounded parsing, host fixture and ARM build
passes; host411 ok, verify45. The TV testtool server is disabled
(is_testtool_socket_enabled=0, TCP1986 refused). Enabling requires
profile+restart or a live-process pause, deferred without physical recovery.
Active LCN/visibility still need a runtime call path; no vendor process was
paused/restarted.

SERVICE-DB-2026-11-05: firmware SQLiteStreamStorage maps service table types
0xc9/0xca/0xcb to DVBSerTable/EASISerTable/AnalogSerTable. A new read-only
adapter and mod_service_db expose service.list v1 with 525 dumped rows
(445 DVB/67 EASI/13 analog), bounded text and missing-table failure. Exact
StoredDvbServiceData stored-flag predicates (visible/available/encrypted/
numeric/missing), stats, and name/channel_no query ordering with filters are
included; the dump totals 67/338/67/0/0. A read-only live DB fetch found
54 DVB/67 EASI/13 analog and m_lcn low16=0xffff sentinels. getLcn (0xefce65)
and isHiddenService (0xefba80) use runtime EASI, so active-list LCN/filter
parity needs a runtime probe or an explicit provisional-order decision.
Synthetic, real-dump, reload/stop and real socket lifecycles pass; host409 ok,
verify45. A provisional `ui_vendor` channel-list screen over the stored
channel_no/name query is recorder-tested, with an explicit "NOT RUNTIME EASI"
marker; host410 ok, verify45. Production `system()` calls are removed (display
mdev uses posix_spawn/waitpid; test cleanup uses nftw). Runtime EASI LCN/
visibility, stock channel-list
key path/geometry/typography/scrolling, tuner, EPG/PVR and stock parity remain
open. No persistent TV write; tvssh sent WoL for the read-only fetch. Cold
bundle not rebuilt.

PLAT-CONSUMERS-SOCKET-2026-11-05: a fake plat service provider starts the real
host-build audio/source/ir/panel modules over the socket with hardware paths
disabled. Services publish, plat reload is refused while they are active,
dependency-ordered provider reload and consumer reloads pass, and a fresh
unload/load/start cycle works. Five consecutive runs; host403 ok, verify45.
Fake plat only; real HAL/devices, hardware-module reload and cold startup
remain.

GRAPHICS-SOCKET-2026-11-05: real graphics + scene_display over the Unix socket
with oa-scene-broker and the fixture renderer. graphics publishes display.gpu;
scene_display publishes display/alpha/async. Reload and dependency-ordered
reload pass; graphics reload is refused while display.gpu is held; the broker
child is replaced then reaped; unload/load/start reuse works. Host402 ok,
verify45. Fixture renderer only; real EGL/Mali, physical fb1 and cold startup
remain.

FAKE-FB-SOCKET-2026-11-05: an LD_PRELOAD fake /dev/fb1 with the recovered
region/MAU/pan ioctls runs the real mod_display_fb over the socket. A self-test
paint changes yoffset/region/pixel FNV; suspend, stop, start/reload and
unload/load/start all restore the initial yoffset, MAU, eight region words and
pixel hash. Host401 ok, verify45. User-space fake only; real kernel/TDGA,
physical fb1, vendor coexistence and cold startup remain.

FIXTURE-MODULES-IPC-2026-11-05: a real `--sock` host runs ui_theme (synthetic
BinSVG), ui_profile (synthetic EFSL), audio_amp_profile (extracted hwprofile),
audio_curve (synthetic 1668-byte AQ/profile0) and audio_mixer (host broker).
All publish services, reload, stop/start or unload/load, and exit cleanly.
Host400 ok, verify45. Host fixtures only; hardware modules, physical fb1 and
cold startup remain.

SKIN-SOCKET-2026-11-05: the existing skin_socket.sh test is wired into make
check with recorder display, ui_engine, ui_vendor and ui_omarchy. Missing/
invalid startup skins fall back to vendor; runtime omarchy/vendor switching,
enter-failure fallback and clean quit pass. Host399 ok, verify45. Recorder-only;
physical fb1 and cold startup remain.

MODULE-MATRIX-IPC-2026-11-05: a real `--sock` host runs ticker ->
ui_clock -> ui_anim, plus ui_navigation, ui_list, power and cec with no
display/HAL. All load/start; nav/list queries and dependency-ordered reloads
pass, including CEC's asynchronous cleanup retry. Host398 ok, verify45.
Hardware modules, physical fb1 and cold startup remain open.

UI-STACK-IPC-2026-11-05: a real `--sock`/stdin non-HAL stack runs
settings/launcher.db + image.decode + recorder display + ui_engine + ui_vendor.
Launcher rows, decode hash, ui-state and dependency-safe reloads of all five
providers pass. Host397 ok, verify45. Non-HAL only; physical fb1, full hardware
module set, all-consumer holds and cold startup remain.

UI-VENDOR-IPC-2026-11-05: `ui-state` queries the real ui.portal screen; a
host with mod_nav_display (recorder display), ui_engine and ui_vendor is driven
over `--sock` and stdin through start/use/stop/start/reload/unload/reload,
including display-provider reload and consumer restart. No TV/HAL/framebuffer;
host396 ok, verify45. Recorder-only, not physical fb1/cold startup.

IMAGE-DECODE-IPC-2026-11-04: the real host `--sock` control plane (plus stdin)
runs image.decode through `image-decode <path>`: load/start, PNG/JPEG FNV,
invalid-file errors, status, suspend/EAGAIN/resume, stop/ENODEV/start reuse,
reload and unload/reload. Empty autoload, no display/HAL/TV. Host395 ok and
verify45. This closes the host socket/CLI lifecycle milestone, not
ui_vendor/display reload or cold startup.

VENDOR-DECODER-DIFF-2026-11-04: an ARM LD_PRELOAD probe runs the shipped
PngImageDecoderImpl/JpegImageDecoder under qemu before vendor main, using
vendor MemoryBufferSource/MutableImage and requested RGBA ImageProperties
(model3; model2 is BGRA). Nine corpus PNGs plus gray1/2/4/8, gray+alpha,
palette, palette+tRNS, RGB16, RGBA16, interlaced and gAMA variants are
byte-exact RGBA. DMR-small/large JPEG are byte-exact against TurboJPEG
`TJFLAG_FASTDCT`, now used by image.decode; ImageMagick accurate DCT differed
by up to8. A progressive JPEG is exact, a generated CMYK JPEG is rejected by
both classes, and two available real foxxum JPEGs are exact; the other two were
not offline. No TV/HAL/UI. Remaining two foxxum files, YCCK/APNG,
worker/frame lifetime and stock parity remain.

STOCK-PARITY-2026-11-04: old shot-launcher-right.png is an R/B-swapped
pre-correction capture; after RGB swap its Prime/Canal colors match the
current downloaded sources. The corrected stock portal and offline portal
share 171x95 card geometry and rail focus color, but card artwork/crop differs
(Netflix RMSE0.376, Prime0.216, others0.066..0.104), background differs
(13,14,14 vs36,38,40) and stock status chrome is absent. It is not an apps-grid
or pixel oracle; a fresh corrected same-session stock apps-grid capture is
still required. No TV access.

FB-SNAPSHOT-COLD-BUNDLE-2026-11-04: common/fb_snapshot snapshots pixels,
var/fix, the8-word OSD region (RD0x8020c86c/WR0x4020c86b), read-only MAU and
pan; restore verifies MAU and restores pixels/region/pan. display_fb config
`display.restore_snapshot=1` snapshots before region change and restores on
stop/suspend, with resume re-snapshot. fb-restore stores FBR2. Fake-fb
library/tool/actual-display tests pass, host354 ok, focused ASan/UBSan clean.
`make cold-bundle` builds an ARM bundle (25 modules, oa-supervise, fb-restore,
cold config) and manifest-verifies29 entries. No TV execution; live-driver
equality, cold startup and MCU/watchdog authority remain unverified. TV
access was revoked for that original run. FB-RESTORE-REVIEW corrects "full"
restoration: var/fix are saved metadata; changed backing/layout/mode/MAU now
rejects before writes, mmap failure still attempts region/pan and failed file
close cannot report successful backup. Strict host/sanitizer/fresh ARM-qemu
library/tool/both-display tests pass. DISPLAY-CLEANUP subsequently fixes the
module's snapshot discard: failed synchronous suspend retains state and returns
error; stop/unload cleanup uses an owning worker and actual nonblocking join.
Both variants pass host/sanitizer/ARM and full host382. Vendor TDGA RemoveRegion
is a no-op; pool destruction unmaps and driver close releases GPU/fds, while
kernel PMI restores registers separately. New snapshot/retry behavior is
project reload policy, not vendor lifecycle parity. DISPLAY-DSO now verifies
actual display_fb host/loader/control-dispatch hold, blocked/forced reload,
deferred resume, failed start and shutdown: five host/sanitizer/ARM groups and
full host387 pass. It reproduced a completed-worker poll(-1) shutdown hang
after the last timer disappeared; GDB evidence drove a20ms shutdown poll cap.
Quiescence is now retried without a later notification; permanent failure still
retains the module. Exclusive authority/native equality remain open. No TV access;
current permission excludes active fb1.

VISIBLE-IMAGES-2026-11-04: the supervised no-plat candidate painted the live
apps grid on vendor-initialized fb1 from an empty ui.dir and the real
/buffer/downloaded_images (18 items,15 visible, scrollbar0/600). The capture
contains two visible JPEG foxxum cards (3753/1685,384x216) and13 PNG cards;
the two JPEG crops match nearest-scaled originals within≈2.1%/1.1% AE. fb1
pixels/yoffset were snapshotted and restored; bundle removed, /proc scan0,
vendor PIDs intact. Supervised only; no full region/MAU/pan equality or
independent startup. The current owner override revoked TV access after this
run; no TV command followed. See VISIBLE-IMAGES.

AMP-INIT-2026-11-04 adds injected blocking Init control policy.29952 cases
match complete native Init/Reset/Mute traces/image/cache/return;45 total native
groups and host/sanitizer/ARM/full host366 pass. Raw reset-pin operations leave
the reset cache untouched; GPIO failures do not stop Init; only nonzero level
returns update cache bytes. No default native I/O, ownership, module/worker
hookup, paired shutdown or audible acceptance in that milestone. AMP-OWNER
now supplies an injected owning thread, copied input/value completion and
retained state; shutdown drains and nonblockingly joins through real TLS
destructors. Four host/sanitizer/ARM groups and full host370 pass. Backend
context/code stays borrowed until join, not just a published completion;
joining alone performs no physical shutdown. Module/consumer/native backend
integration remains open. The worker's four injected-I/O groups subsequently
passed on actual TV glibc/pthread under the owner's non-fb1 test permission;
temporary staging removed/no helper and boot/vendor PIDs unchanged. No devices
or framebuffer opened. Create seeds private reset/mute cache0/1 and does not
reset the global image; a fresh ELF image is not a running-state snapshot.

AMP-I2C-2026-11-04 supplies an owned blocking bus3/address34 fd session,
explicit write permission and correct errno-to-Init-boolean adaptation. Fresh
default-write/NDAL3/PreInit instructions establish two-message packets and10ms
lower post-write delay; no duplicate delay belongs in the orchestration loop.
Exact-count checking deliberately rejects the HAL's false-success cases and
does not claim vendor failure parity. Three host/sanitizer/ARM groups and full
host390 pass; the refactored native read03..05 returned1b/05/05 on TV. Staging
removed/no helper, boot/vendor PIDs unchanged; no fb1 or audio write. Writes
are injection-tested only. Fd ownership is not exclusive amp authority, and
GPIO/MCU/module/image/paired lifetime acceptance remain open.

AMP-GPIO-QUERY-2026-11-04 corrects a getter trap: Hal_Gpio_GetDirection issues
mutating670a before GET670f; normal Hal_Gpio_Read exports through sysfs. Direct
kernel670d/670f for114 do not claim/change pins; an8-byte packet contains a
one-byte reply at+4. The new helper/probe passes two host/sanitizer/ARM groups,
full host392 and native level1/cached direction0(output). Staging removed/no
helper, boot/vendor PIDs unchanged, no fb1/config/level/MCU call. The GPIO
fd's fops has no open/release callbacks; fd close is not global ioctl6702.
Cached direction/output latch are not independent voltage or ownership proof.
Do not repair missing pin context by claiming it under stock Aurora.

AMP-STBC-2026-11-04 establishes a different GPIO domain: MCU getter has three
arguments, pin plus TWO uint32 output pointers; no historical reset cause is
inferred from that fact. Driver replies are raw bits23..16/15..8; Aurora's
GetLevel consumes the first, not a proved direction/level tuple. Separate
control0 device status can be0 even with successful ioctl/NDAL transport bool.
The injected codec checks it and returns stricter errors; no failure-parity
claim. Two host/sanitizer/ARM groups/full host394 pass, no TV/MCU operation or
native fallback. OpenDevice type10 resolves video24/process-global fd state;
that helper alone does not establish native acquisition/release/MCU authority.

AMP-PROFILE-MODULE-2026-11-04 adds reloadable audio.amp_profile v1 and the
amp-profile query over actual local Unix IPC. Caller-owned copies/names and
provider holds/removal/failure/fd/suspend/reload lifecycle pass host/sanitizer/
ARM; socket tests include the saved target profile. Full host361 passes.
Audio consumer/retained image/worker/hardware lifecycle still open. No TV
access, deployment or hardware operations; offline-only restriction remains.

AUDIO-AMP-PROFILE-2026-11-04 adds bounded hwprofile inputs for the amp image:
power string/legacy enum, empty-name8Watt lookup, scalar defaultc0/DRC default-1.
The saved profile selects12Watt with1b/05/05/fine80. Host/sanitizer/ARM and full
host356 pass;2312 native payload comparisons make44 total reference groups.
Values and name bytes copy into caller storage; the struct borrows that name
buffer. No vendor getter cache or hardware ownership is claimed. Offline only;
TV restriction remains in force.

AUDIO-AMP-NATIVE-2026-11-04 supersedes static-only image verification:6000
profile/current-image cases and all38 write failures match the complete shipped
Init body under ARM/qemu (controlled hardware callees, absent GPIO descriptions).
All43 reference groups pass in a fresh identified binary. Real profile/image
ownership, GPIO/MCU/I2C/worker lifecycle and audible/standby acceptance remain
open. No TV access; owner offline-only restriction remains in force.

AUDIO-AMP-IMAGE-2026-11-04 adds pure AD82587 profile-image conversion from
decompiled ARM. Retain the preceding image between inits; state-control OR bits
are persistent. Open/Close only return object!=NULL, ResumeDevice starts a task,
and its completion flag does not carry init success. Strict host/sanitizer/ARM
units and full host349 checks pass; no native Init differential, hardware
ownership or audible/standby acceptance yet. No TV access or deployment.

HOST-CONFIG-2026-11-04 fixes the process-global append-only configuration table:
snapshot entries/count now belong to each host. Cross-host isolation and caller-
torn-down reinitialization pass strict host, leak-enabled ASan/UBSan and fresh
ARM/qemu tests;54 core checks pass. First duplicate still wins, and module
reload does not reread config. No TV access or vendor persistence parity claim.

TODO-REAUDIT-2026-11-04 reviewed all183 checks at172cd57;182 were retained at
bounded scope and PNG was reopened at that snapshot. The reopened item is now
narrowed by the classic-libpng/JPEG follow-up: non-image/truncated inputs,
suspend/resume/reload and provider-copy release are covered; a vendor-class
differential, APNG/CMYK policy, worker scheduling and on-TV decode remain open.
Recorder alpha composition passes; scene transforms are only metadata in its
captures. Full host and42 maintained ARM reference groups pass. No TV access
or deployment.

IMAGE-DECODE-JPEG-2026-11-04: image.decode v2 uses the shipped libpng1.6
classic API with Aurora b30918 setConversions for PNG and the vendor
libjpeg-turbo2.0.1 TurboJPEG API for JPEG, returning straight RGBA. Nine real
downloaded PNGs (RGB/RGBA/colormap,400x225) and two real vendor JPEGs (48/120)
match independent ImageMagick SHA256/FNV exactly; truncated/non-image inputs
reject, suspend returns EAGAIN and reload republishes. ui_engine tries PNG then
JPEG in ui.download_dir (default /buffer/downloaded_images), copies pixels then
releases the provider under hold. check-ui-png/jpeg-cards prove the source
dimensions/first pixels. Host395 ok, focused decoder/UI ASan/UBSan clean and
ARM/qemu passes with vendor libpng/zlib and libjpeg-turbo. Limits: actual
foxxum JPEGs were not copied offline; APNG/CMYK/YCCK reject; the vendor-class
differential is separate and covers PNG variants/JPEG fast-DCT; worker, on-TV
decode and stock pixel parity remain. No TV access after the owner stop
instruction.

ALPHA-RECORDER-2026-11-04 corrects the offline recorder: cap_blend now uses
oa_canvas_over (straight source-over, destination alpha preserved) and the
test display publishes display.alpha, so clear_rgba keeps transparent regions
instead of ui_engine's opaque fallback. check-ui-sources verifies transparent
and opaque panel regions, invalid clear alpha and half-alpha composition; host,
focused ASan/UBSan and ARM/qemu pass. This is production-canvas fidelity, not
vendor-Mali pixel or stock-scanout parity. It closes the TODO-AUDIT reopened
item; the earlier opaque-only note below is superseded.

UI-FB-SIM-2026-11-04 (addendum) adds offline layout capture: the host test
display recorder rasterizes its draw calls into 1920x1080 RGBA frames under
OA_NAV_CAPTURE, and check-ui-settings-panel writes a .panel snapshot. The
captured portal (ui-layout-portal.png) comes from the real ui_vendor draw
calls, no TV or GPU. The synthetic panel test paints only 4x4 stand-ins and no
background, so a real-asset preview needs the captured panel as OAI1 and a
real ui.dir; GPU composition still needs the Mesa-wrapped renderer DSO. This
is layout evidence, not scanout/vendor-render parity.

UI-FB-SIM-2026-11-04 establishes what can replace a TV run. The real fbdev
display module can run against a fake framebuffer (link-wrapped open/mmap/
ioctl) on the host and as an ARM binary under qemu-arm-static: eight
composition/pan/failure groups pass. The GLES scene code runs offline on host
Mesa llvmpipe by redirecting the production `eglGetDisplay(1)` contract to
EGL_DEFAULT_DISPLAY (`make scene-gles-mesa`); all nine transition types are
pixel-exact. User-mode qemu cannot emulate Mali or the ntk `/dev/mali`
ioctls, and the sysroot has no ARM EGL other than the vendor blob, so vendor
rasterization and stock-vs-ours scanout comparison still require the set.
Next offline step: a 1920x1080 fake-fb capture harness and a Mesa-wrapped
renderer DSO so the full settings preview can render without the TV.

# Current findings and correction map

Initial offline audit:2026-10-31. Subsequent dated reports add implementation
and TV evidence, including UI-SCENE-REVIEW on2026-11-01. This guides conclusions;
topic reports retain detailed provenance. See [report index](artifacts/reports/README.md).

## Evidence rules

TODO-AUDIT-2026-11-04 reviewed all182 checked milestones. Reopened recorder
RGBA fidelity: cap_blend forces alpha255 and no display.alpha service is
published, so captures are opaque layout approximations.181 checks remain
as bounded research/helper/test/historical milestones;66 descriptions remove
stale missing-helper, timing, version, snapshot or hardware-acceptance claims.
The full source/font/theme/ARM/Mesa checks pass; no new TV observation or
complete native-feature acceptance is inferred. See the per-item audit ledger.

WORK-REVIEW-2026-11-04 corrects the later work: scrollbar+6c is SVGWindow's
four states, not orientation; two-entry caches omitted inactive states.
Calculate uses wrapped32-bit math and the first window query, while render
places from the second. Both reference groups now use the real divider;
14,576 geometry/state,32 skin and36 render cases pass. imageCreate+0xb0 is a
byte, not word truth. Launcher ad/tracking columns and propagation are removed;
the three deliberate privacy differences are explicit in native comparisons.
Apps selection survives reload, new rows replace old rows on restart, sorting
precedes the64-card cap, and hidden tracks/shared-cache exhaustion are fixed.
Strict host/sanitizer/ARM and focused TV CPU/GET-only checks pass. Revised
display_fb cannot initialize HAL or run mdev and has no HAL dependency, but
full hardware restoration/ownership/startup remain open. A historical
FreshWDT return1 did not prove refusal or native-watchdog impossibility.

UI-DISPLAY-REVIEW-2026-11-04: the preview's clean focus bar erased the captured
slider/selection children; live text alone did not restore them. Skin now draws
shipped sliderFA/UFA tracks/PNG knobs and focused choice chevrons, with explicit
reconstruction row/range inputs. Firmware10c4530/10c41ec/10c4af0/10c4a80 and
10b3798/10b4020 supply the composition rules. Seven real GPU states captured;
independent stock Contrast/Modus widget regions agree within2/255 per channel,
full framebuffer/region/MAU/pan restoration verified. Stock Contrast was in
buffer0 while buffer1 retained Modus: never assume a fixed active buffer.
This closes missing preview children only, not native settings, focused font,
tabs, general SVG raster or independent startup. No persistent deployment.

UI-REVIEW-2026-11-04 corrects the recent work: UIImageResource is32 bytes,
not16 (supplier copies through1c); create now has aligned full-size storage and
full-payload tests. Renderer percentage subtraction/division had UB; shared
checked wrap math fixes it. All native zero divisors reach unconditional
raise(8), invalidating the old INT_MAX/MIN return claim. EDOM is an explicit
replacement error policy, not crash parity. Native divider now runs in both
reference groups. Raw checked bytes and independently varied paired child
states close additional coverage gaps.1771396 renderer/276 setter/56 image
cases plus host/IPC/sanitizer/ARM-qemu/TV CPU pass; real rendering/startup open.

SVG-SCROLLBAR-RENDER implements renderBackground (0x10c3658) and renderBar
(0x10c3bac) as ops-driven sequences. Both cache the supplier image per
orientation, resize the background (this+0x98) or bar (this+0xa4) surface,
configure the top/bottom masks with align3/4, draw gTopM/gBotM/gRowM (or
bar_gTopM/bar_gBotM/bar_gRowM) under the mTopM/mBotM/mRowM (bar_m*) masks, and
stretch the middle row rect {0,top_cap,width,height-bottom_cap}. renderBar
calls calculateBarSizeAndPosition first, so it queries the window rect twice;
an empty bar clears both surfaces and clears +0xc8. The +0xc8 byte is a
background-rendered flag (renderBackground sets it; setScrollPosition renders
the background only when clear), not a hide flag; the API name is corrected
from background_hidden to background_rendered. 8 native/C cases compare the
full sequence, cache and flag with host/ASan/ARM-qemu/TV CPU and verify.cjs42
ok. The vendor mask/surface/renderer calls remain stubbed; no pixels, apps-grid
screen or rasterizer are wired, so no visible scrollbar parity is claimed.

SVG-SCROLLBAR-SKIN implements SVGScrollBar::calculateMinBarSize (0x10c397c,
CRC0xd9fdda32). Widget IDs0x20/0x21/0x22/0x23 resolve bar_gTopM/bar_gBotM/
bar_mTopM/bar_mBotM; the BinSVG elements give cap heights20 and16, so the
apps-grid scrollbar minimum is36px. The body caches the supplier image per
orientation (+0x74/+0x84), leaves +0xb8 unchanged if there is no image, resets
it otherwise, calls the renderer vtable slot+0x14 for the two background names
and adds the two moving-cap heights.16 native/C cases compare min/cache/trace
with fake supplier/renderer/RectangleContainer/name stubs; host/ASan/ARM-qemu/
TV CPU and verify.cjs41 ok. The renderBackground0x10c3658/renderBar0x10c3bac
bodies (mask transforms/SVGSurface), the apps-grid screen, display/scanout
binding and independent startup remain open; the home portal has no scrollbar
and there is no stock apps-grid capture.

SVG-SCROLLBAR implements the shipped scrollbar state/geometry.
setScrollPosition (0x10c4138) stores total+0xbc, visible+0xc0 and first+0xc4,
rejects not-created or first>total without storing, calls renderBackground only
when +0xc8 is clear, then renderBar, and returns1. calculateBarSizeAndPosition
(0x10c3af0) gets the track height from UIWindow::getWindowRect (vtable slot
0x28, rect bottom-top): total==0 -> size=height then hidden; total<=visible ->
0/0; negative total preserves; otherwise size=height*visible/total clamped to
min+0xb8 and height, position=(height-size)*first/(total-visible) when
total>visible+first else height-size, and a size==height bar is stored as0.
The apps-grid scrollbar is 1750,180,8x720. 3120 native/C cases compare fields
and reject writes outside+0xb0..+0xc8; host/ASan/ARM-qemu/TV CPU and
verify.cjs40 ok. The skin calculateMinBarSize (widget IDs0x20/0x22/0x21/0x23
through the SVG supplier/renderer/RectangleContainer), background/bar drawing
and the apps-grid screen remain unimplemented; the home portal has no
scrollbar, so no visible scrollbar parity is claimed.

OA-CANDIDATE builds modules/display/display.c with -DOA_DISPLAY_NO_PLAT
(mod_display_fb.so), so a candidate host can bind to the vendor-initialized
fb1 without OA_SVC_PLAT. Running settings,display_fb,ui_engine,ui_vendor with
the live /conf/sqlite_db/settingsDB.db and ui.screen=apps painted
"apps grid: 18 items, first 0, scrollbar 0/600"; candidate-apps_1.png is a
real 1920x1080 fb1 capture of the grid/scrollbar. Vendor Aurora remained
owner; the candidate was stopped, /buffer/oa_candidate and /tmp staging
removed, and the stock no-signal screen verified. This verifies the supervised
display/scanout binding to an existing vendor-initialized fb1, not a cold
independent startup. WORK-REVIEW withdraws the inference that a FreshWDT
return1 proves kick refusal or makes native watchdog maintenance impossible.
Ownership/watchdog/fallback remain unverified and vendor stop/watchdog disable
remain unauthorized. The stock screenshot was not a full state-restore proof.
That cold takeover was not executed. Real downloaded-PNG decoding, stock apps-grid pixel
parity and the independent startup remain open.

UI-APPS-GRID adds SCREEN_APPS5 to ui_vendor (ui.screen=apps): the live
parent-0 type2 LauncherItem rows page through a 183,180,1554x720 grid of 5x3
310x230 cells; the top strip is0,0,1921,162 #481730 and the scrollbar is
1750,180,8x720. paint_apps feeds the recovered
oa_svg_scrollbar_render_background/render_bar ops into a rasterizer: track
surface0 #811924, bar surface1 #FFFFFF, caps20/16, row from the shipped
formula, min36; the bar size/position use oa_svg_scrollbar_calculate. Synthetic
20 rows ->15 cells/bar540; dumped18 rows ->15/bar600; offline and TV-CPU
recorder rasters exist. The visible probe confirmed screen=5 and held, but the
layer-1 capture returned the vendor "Geen signaal" frame and the probe restore
refused after the vendor region changed, so no visible apps scanout is claimed.
There is no stock apps-grid capture: grid chrome/cell fitting/scrollbar colors
are a geometry/resource reconstruction, not pixel parity. Display/scanout
binding, independent startup, live-DB visible and real PNG decoding remain open.

UI-LIVE-CARDS wires the settingsDB rows into the portal. launcher.db now
exposes a borrowed row view/get; ui_vendor reads parent0 with read_parent(0,0,0),
keeps item_type2 rows with a non-empty thumbnail name (skipping slash names),
sorts by m_order_index then id and loads each named OAI1 asset. The explicit
ui.cards override wins and ui.live_cards=0 restores DEFAULT_CARDS; missing
service/DB/rows also fall back. Recorder tests: synthetic3 rows/3 visible;
dumped and live DB12 selected/9 visible (the dump has20 parent0 type2 rows, the
first12 selected and the first9 fit the row). Offline portal capture and a
visible TV layer-1 capture show the stock order (Netflix, Prime, YouTube, tabii,
Canal Digitaal, TV VLAANDEREN, TELESAT, Digiturk, GAIN). The visible probe
restored bytes=16588800 yoffset=1080 MAU=0 region_match=1 snapshot_match=1 on the
dumped-DB run; a live-DB visible attempt reached the hold but captured the stock
frame and refused restore after the vendor region changed, so it is not claimed
as a visible live capture (the live rows were rendered in the recorder test).
The rail is still static; PNG decoding, live refresh, scrollbar/skin and scanout
remain open.

LAUNCHER-DB implements the settingsDB LauncherItem read half. The member map
from NovoLauncherItemInfo::launcher_item_info_struct (0xfabf50) has16 scalar
columns at+4..+0x34 and10 fixed text columns at+0x38..+0x93e with sizes
300/60/150; the DB blobs are exactly those sizes. copyLauncherInfoToItem
(0xfac334, 0xf4 bytes, CRC0xa089d47e) decodes one record: id/parent/order/
type/original/server/menu-return into item+0/+4/+8/+0x14/+0xc/+0x10/+0x18,
ten UString assignments in a fixed order, update times/image CRC at+0x44/
+0x48/+0x4c, five flag bytes at+0x50..+0x54 and channel at+0x90. 8 native/C
cases pass. getAllLauncherItems (0xfacff1) reads every row; 
getLauncherItemsByParentId (0xfacef9) keeps the requested parent and skips
m_is_deleted/m_is_out_of_sync unless requested; NovoLauncherDataProvider::
getLauncherItems (0x107a0c4) is only a vtable forward. common/launcher_db.c
reads the real table read-only (dumped50 rows, live TV54 rows) and mod_settings
publishes a reloadable launcher.db service plus the launcher-items CLI. The
shipped SequentialQuery/MemberAccess engine is not ported and no UI consumes
the rows yet.

LAUNCHER-ITEM implements LauncherItem::LauncherItem(NovoLauncherItem const&)
(0xe4794c, Thumb, 500 bytes): the settingsDB resource conversion used by
LauncherDialog::getLauncherItemsList (calls at0xedb2ac/0xedb40a) after
NovoLauncherDataProvider::getLauncherItems reads the 26-column LauncherItem
table. It copies17 word fields and4 bytes, constructs10 UStrings plus one
default at+0x2c, copies the shared_ptr control/raw pair at+0x8c/+0x90 with a
control+4 refcount increment, initialises+0x94=-1 and+0x98..+0xa0=0, and when
the thumbnail-name UString at source+0x3c is non-empty builds
"/buffer/downloaded_images"+"/"+name at+0x2c. The body does cbz on isEmpty, so
the path block runs for non-empty names; an initial inverted reading was caught
by the differential. 8 native/C cases compare trace,164-byte output and
refcount; host/ASan/ARM-qemu/TV CPU and verify.cjs38 ok. The SQLite
adapter/provider is not implemented; UString ops and the shared_count
destructor remain stubs. The C side always takes the atomic refcount branch.

SVG-WIDGET-STATE implements the widget-state qualification renderItems uses:
SVGWindow::setFocus (0xeeebd4) remaps 0->1/2->3 when focused and 1->0/3->2 when
unfocused at +0x6c; SVGWindow::setActive (0xeee4ec) has an inverted argument
(zero activates 0->2/1->3, non-zero deactivates 2->0/3->1); SVGTextBox::setFocus
(0x10c8a28) saves the state, forwards, and only on a state change with
UIWindow::isCreated calls drawTextBox then performTextSlideAnimation;
SVGTextBox::setElipses (0x10c6f48) ignores switching on when the +0x220 mode
word is5 but still stores off at +0x1b1. 36 native/C cases compare traces and
resulting state after 0xAA poisoning; host/ASan/ARM-qemu/TV CPU and verify.cjs37
ok. All four bodies are Thumb (force-thumb required). Vendor redraw/slide calls
remain stubs; live resources, scrollbar/skin and display gates remain open.

SETTINGS-ROW-CONSTRUCT implements SettingItemsListBoxRow's constructor
(0xd53d0c, Thumb, 0x4cd bytes): base SVGListBoxRow plus 17 children at fixed
offsets (textboxes 0x104/0x3c4/0x1ca8/0x1f68/0x2228/0x24e8, button0x684,
selection0x1014, slidebars0x13c0/0x1498, progressbars0x1570/0x1724,
textentry0x18d8, checkbox0x27a8, images0x2b28/0x2c0c/0x2cf0), 10 UStrings
(0x2dd8..0x2e3c, 0x2e24 default), and 47 default fields including per-child
name-id defaults and 0x2dec=27/0x2df0=-1/0x2df4=1/0x2e49=1/0x2e68=0x234. The
mirror probe rewrites 0x2e4c/0x2e50 to120/119. 96 native/C checks (2 mirror
states x48) and the ordered call trace pass; host/ASan/ARM-qemu/TV CPU and
verify.cjs36 ok. Child ctor internals/vtables remain outside the differential.
Visibility internals, live resources, scrollbar/skin and display gates remain
open.

SVG-IMAGE-POINT-IDM implements SVGImage::create(int,EASIPoint const&,UIWindow*)
(0x10c9554): setId, supplier resource gate, rectangle x/y from the point; with
a parent, three getClientRect calls add the client origin and clamp
width/height (resource words +8/+12) to client.w-x / client.h-y; without a
parent the resource sizes are added directly; then imageCreate. Also implements
LauncherHelper::convertOperationIdToIDM (0xe4ae0c): a 62-entry signed 16-bit
table at 0x14efd84 with -1 for unknown operations. svg-image is now 80
native/C cases and the launcher group 536 comparisons; the point body
(CRC 0x09f01190) and IDM body (CRC 0xf2156f40) are copied verbatim. Vendor
getClientRect/EASIRect ctor/imageCreate remain stubs. Row construction, child
visibility internals, live resources, scrollbar/skin and display gates remain
open.

SVG-IMAGE-CREATE implements SVGImage::imageCreate (0x10c9430): set parent
window and window rect; when created, resizeUISurface + targetHandle +
drawImageResource(res,0,0,byte0xa8,target,word0xac,float0xb4,float0xb8,
word0xbc) + release; when uncreated, createSurface(this,rect,1,0) +
setUISurface, targetHandle and either drawImageResourceScaled (byte0xb0 set)
or the full draw, release, then UIWindow::create. 72 svg-image native/C cases
(16 new) pass. The differential retargets three targetHandle BLs into the
body page because 0x1149000 is held by an earlier group, and dereferences the
shared_ptr pointer so both sides compare the token. Vendor surface/draw calls
remain stubs. A second overload, SVGImage::create(int,EASIPoint const&,
UIWindow*) at 0x10c9554, is recovered but unimplemented.

SVG-IMAGE implements SVGImage::create (0x10c9638) and SVGImage::destroy
(0x10c8ef4) orchestration in common/svg_image.c. create: UIWindow::setId,
SVGContext::getImageSupplier, the supplier's vtable slot2 resource lookup
(which gates everything), a copy of the rectangle, an optional parent
client-rect offset into words 0/2 (x) and 1/3 (y), then imageCreate. destroy:
SVGWindow::destroy then SVGSurface::setCleanUISurface at this+0x9c. Verified by
18 native/C cases against the verbatim bodies copied at their original
addresses, with a fake supplier object/vtable and the shipped EASIRect::offset
fragment. Boundary: imageCreate (0x10c9430, the SVGSurface/UISurface/
drawImageResource raster and actor subsystem) remains an ops callback, as do
SVGWindow::destroy, setCleanUISurface, setId, the supplier and getClientRect.
Row construction, child visibility internals, live resources, scrollbar/skin
and display gates remain open.

SETTINGS-ROW-SELIMAGE implements the row-level setSelectionBoxImageId
(0xd54374) instead of a stub: store the id at row+0x2e54, look up the "image"
rectangle, destroy row+0x2cf0 unconditionally, then re-read the id and create
from rect+8 when non-zero. The shipped 140-byte body is copied verbatim and
called by the copied renderItems case-0x3 path; only its stack-guard and key
literals are redirected. A 15th presence key ("image") widens the sweep to
1770796 native/C comparisons. Two harness issues were fixed: the key literal
is a pointer-to-pointer (redirect must target a const char* slot) and
verify.cjs's 30s qemu timeout was too short for the doubled sweep (raised to
180s; ~33s run). SVGImage::destroy/create internals remain stubs, as do row
construction, child visibility internals, live resources, scrollbar/skin and
display gates.

LAUNCHER-IMAGEID implements the real LauncherHelper::getImageId
(common/launcher_image_id.c): a 62-entry tbh switch where op>61 returns -1,
state==1 selects the alternate id and every other state takes the default.
Ops 30/31/36/37 share the -1 block, 42/56/57 ignore state, 20-23 and 43-44
share 781/782, 32/50 share 799/800, 46/47 share 763/764, and op52 is
asymmetric (825 vs 790). 469 native/C comparisons call the verbatim shipped
body (guard literal 0x01791d68 backed by page 0x1791000) and match exactly;
the render ops glyph_id hook is proven to accept the real function. The
adjacent convertOperationIdToIDM (0xe4ae0c) is separate and still open, as are
setSelectionBoxImageId/SVGImage internals, row construction, child visibility
internals, live resources, scrollbar/skin and display gates.

SETTINGS-ROW-17-19 closes the renderItems switch: types 0x17/0x18 are
progressbar+text2 and 0x19 adds image1/image2 first. Percentage is
100*(row[0x2dfc]-row[0x2df0])/(row[0x2df4]-row[0x2df0]) with 32-bit wrap and
truncating signed division (the shipped __aeabi_idiv at 0x1285478); bars are
row+0x1570 (0x17) or row+0x1724 (0x18/0x19). 0x17 alone consults the prologue
alexa rect (setFont 0x1e on the text box; four 0x26a names + ball image 892 vs
names 0x35/0x38/0x36/0x37 + images 169/169/170/170), and row byte 0x2e46
gates names/balls. 0x18/0x19 always write names 0x1bd/0x1be/0x1c0/0x1bf and
apply setDoubleDirectionalBar(1) when 0x2e46 is set. 0x19's image refresh sets
setVisible(1) on both, unlike 0xb. 886060 native/C cases pass; every
renderItems case 0..0x1a is now implemented. getImageId's real mapping, image
internals, row construction, child-visibility internals, live resources,
scrollbar/skin and display gates remain open.

SETTINGS-ROW-11-15 closes the remaining text-entry variants 0x11..0x15
through the shared parameterised body: selectionbox key via their own
literals (0xd55498, and 0xd5574c for 0x14), child row+0x18d8, names
0x2ec0/0x2ebc/0x2ec8/0x2ec4 in slots 1/0/3/2, create(0,0xc,0xd,empty). Mode/max
pairs are 3/10, 4/5, 5/none, 2/4, 9/15 — 0x13 returns right after setEntryMode
with no max or cursor call — and the created source is setText on row UStrings
0x2e0c/0x2e14/0x2e1c/0x2e24 except 0x15, which calls
setNumericContents(row[0x2e00]). 394384 native/C cases pass. The ops surface
now routes every row UString through the generic row_ustring. Cases 0x17..0x19,
construction, child-visibility internals, live resources, scrollbar/skin/
visible gates remain open.

SETTINGS-ROW-C implements renderItems type 0xc: four lookups
(slidebar/text2/text3/text4) through its own literals; text2 drives row+0x1ca8
with the formatted row[0x2df8] value; text3+text4 (both rects required) drive
row+0x1f68 and row+0x2228 from row UStrings 0x2e2c/0x2e34, with alignment 6
and setElipses only on 0x1f68; the shared row+0x1498 slider, when uncreated,
does setFocus(0)+create+value with NO name writes (0xd55872). 312224 native/C
cases pass under the full 13-key presence mask and separate image/textbox
state passes. The callee audit caught SVGTextBox::setTextAlignment
(0x10c72a8) having no trampoline. Cases 0x11..0x15, 0x17..0x19, construction,
child-visibility internals, live resources, scrollbar/skin/visible gates
remain open.

SETTINGS-ROW-B implements renderItems type 0xb: "slidebar" then its own
"image1"/"image2" literals; the image block requires BOTH rectangles and
forks on each image's own isCreated, refreshing with plain setWindowRect (no
point offset) or re-creating from row[0x2e4c]/[0x2e50] — including the quirk
that a created image1 plus an uncreated image2 re-creates image1. The
row+0x1498 slider uses 0x214/0x216/0x215/0x217 and finishes with
setSliderValue(row[0x2df8]). 74604 native/C cases pass. The harness now
distinguishes the two image children's created state from the row child, with
a dedicated type-0xb pass covering the mixed state. Case 0xc, 0x11..0x15 and
0x17..0x19, construction, child-visibility internals, live resources,
scrollbar/skin/visible gates remain open.

SETTINGS-ROW-A implements renderItems type 0xa, the second slider row: its
own "slidebar"/"text2" literals, the 0x1e8/0x1e9/0x1ea/0x1eb text-box names in
slots 1/0/3/2 with no font, the formatted row[0x2df8] value, and the
row+0x1498 slider with 0x214/0x216/0x215/0x217 names plus
setSliderRangeValues on the created path. 70456 native/C cases pass. A full
callee audit preceded the sweep (fourteen direct call sites plus both shared
created blocks) and needed only the case's own key/label literal redirects.

SETTINGS-ROW-COVERAGE corrects a silent harness hole: the presence mask
iterated only 7 bits, so image2/banner/slidebar/text2 were never present and
type 0x9's case body never executed. The sweep now has a full 11-key pass and
a separate point/word/label/flag pass, and type 0x9's created slider
(setWindowRect + setSliderRangeValues(row[0x2df0],[0x2df4]) +
setSliderValue(row[0x2df8])) is implemented. 66312 genuine comparisons pass.
A third NUL-sled was caught: SVGSlideBar::setWindowRect (0x10c4790) had no
trampoline and slid into the range stub. Enumerate every callee before
sweeping a new case.

SETTINGS-ROW-SLIDER implements renderItems type 0x9: the "slidebar" then
"text2" lookups (that order), a row+0x1ca8 text box created with the empty
char* label and extra 1 that receives the %d-formatted row[0x2df8] value, and
a row+0x13c0 slide bar created from row[0x2df0]/[0x2df4] then setSliderValue
from 0x2df8. 95624 native/C cases pass. Corrections landed: types 5/6's
rebuild fold reads text1 (slot 12), not image1, and setScalingType receives
the stale isCreated result while only create gets 0x92/0x93. Cases 0xa..0xc,
0x11..0x15, 0x17..0x19, construction, child-visibility internals, live
resources, scrollbar/skin/visible gates remain open.

SETTINGS-ROW-BUTTON8 implements renderItems type 0x8, the type-4
key1-missing button branch as its own case: "button" lookup, row+0x684 child,
0x2eac/0x2eb0/0x2eb4/0x2eb8 names in slots 1/0/3/2, icon-0 create and a
created setWindowRect+setText refresh, with no images, glyphs, stores or
draw-on-top and no rebuild branch (so no crash input). 43976 native/C cases
pass; no new callbacks were needed. Cases 0x9..0xc, 0x11..0x15, 0x17..0x19,
construction, child-visibility internals, live resources, scrollbar/skin/
visible gates remain open.

SETTINGS-ROW-BANNER implements renderItems type 0x7: a direct "banner"
string lookup (0xd54b30 holds the char*, unlike the pointer-to-pointer keys),
row+0x684 button, no destroy/images/stores, type-5 names, four glyph ids,
elipses 1 and shadow 0x94, icon-carrying create, created refresh with
setWindowRect only (no setText) and setDrawOnTop(1). 40904 native/C cases
pass. The rebuild path folds the text1 rectangle and faults when it is null.
No new callbacks were needed. Cases 0x8..0xc, 0x11..0x15, 0x17..0x19,
construction, child-visibility internals, live resources, scrollbar/skin/
visible gates remain open.

SETTINGS-ROW-BUTTON implements renderItems types 0x5/0x6, the launcher
button plus two images: three rectangle lookups, refresh-or-destroy+reinit,
type-5 vs type-6 name sets in slots 1/3/0/2, four glyph ids from
LauncherHelper::getImageId(row[0x2dd4], state), highlight/sub-launcher/
elipses/shadow ids, a create carrying the icon id, inline 0x92/0x93 scaling
stores and setDrawOnTop(1). 38216 native/C cases pass. Two ABI corrections:
getImageId takes only (op,state), and SVGButton::create needs the icon
argument. The rebuild path faults with a null image1, so that input is
excluded. getImageId's real 62-way mapping stays a controlled stub. Cases
0x7..0xc, 0x11..0x15, 0x17..0x19, construction, child-visibility internals,
live resources, scrollbar/skin/visible gates remain open.

SETTINGS-ROW-TEXTENTRY closes the text-entry family: one parameterised body
serves 0xd/0xe/0xf/0x10 with names 1/0/3/2 from 0x2ebc/0x2ec0/0x2ec4/0x2ec8
and an empty-label create; trailing setters differ (mode/max 0/4, 0xa/5,
0xa/5, 1/10) and the created source is setNumericContents(row[0x2e00]) for
0xd/0xe/0xf versus setText(row[0x2e04]) for 0x10. 33608 native/C cases pass.
The differential caught an un-stubbed SVGTextEntryBox::setText (0x10b8160)
that let the guest slide through zero halfwords into a neighbouring stub;
a callee audit now covers all twelve call sites. Cases 5..12, 0x11..0x15 and
0x17..0x19, construction, child-visibility internals, live resources,
scrollbar/skin/visible gates remain open.

SETTINGS-ROW-13 implements renderItems type 0xd (text-entry box): looks up
"selectionbox", drives row+0x18d8, writes row[0x2ebc]/[0x2ec0]/[0x2ec4]/[0x2ec8]
into slots 1/0/3/2, creates from an empty label with (0,0xc,0xd), then sets
entry mode0, max chars4 and automatic cursor; created adds
setNumericContents(row[0x2e00]). 24392 native/C cases pass. Two harness gaps
were the per-case key literal (0xd55140) and the empty-label literal
(0xd55144), both needing owned redirects. Cases 5..12, 0xe..0x15 and
0x17..0x19, construction, child-visibility internals, live resources,
scrollbar/skin/visible gates remain open.

SETTINGS-ROW-SELECTION implements renderItems types 0x2/0x3: both look up
"selectionbox" and drive row+0x1014; case 0x3 additionally calls the row's
setSelectionBoxImageId with row[0x2e54], and the differential proved that call
comes AFTER the lookup and BEFORE the null check. Uncreated names use slot
order 1/3/0/2 (0x26b+font when case2 has key1, else
0x2e9c/0x2ea0/0x2ea4/0x2ea8) — distinct from the shared tail's 1/0/3/2 —
and create from an empty label; created adds setSelectedItemWithId(row[0x2de8]).
21320 native/C cases pass. setSelectionBoxImageId internals (0xd54374) remain
a controlled stub. Cases 5..21 and 23..25, construction, child-visibility
internals, live resources, scrollbar/skin/visible gates remain open.

SETTINGS-ROW-16 implements renderItems type 0x16: getRectangle("checkbox"),
isCreated(row+0x27a8), then names 9/10/11/12 into slots 1/0/3/2, alignment 5,
a seven-argument empty-label create and setChecked(row byte 0x2e44), or
EASIRect math + setWindowRect/setText(empty) when created. 7592 native/C
cases pass. Two harness fidelity fixes were required: row label slots are
UString objects (first word is the char*) and must be dereferenced
everywhere, and the checkbox create is a seven-argument call needing the
wide preserving trampoline. The five-key presence grid replaces the four-key
one. Cases 2..25 except 0x16, construction, child-visibility internals, live
resources, scrollbar/skin/visible gates remain open.

SETTINGS-ROW-1A implements renderItems type 0x1a: the shared 0x104 tail's
0x1a sub-branch writes 0x2e8c into all four name slots and skips setFont,
then the case body looks up "button" and drives the 0x684 button with
0x2ed0/0x2ecc/0x2ed8/0x2ed4 (create) or EASIRect math + setWindowRect/
setText (created). 3032 native/C cases pass. The case body resolves "button"
through its own literal (0xd54e24, second level 0x178d5e8) which must be
redirected to the owned string or the body faults on vendor rodata. A null
key2rect sends the switch straight to the case body with no tail. Switch
cases 2..25, construction, child-visibility internals, live resources,
scrollbar/skin/visible gates remain open.

SETTINGS-ROW-RENDER implements renderItems for types 0, 1 and 4 plus the
0x1b/default exits: prologue base render with three rectangle lookups, the
shared 0x104 tail for every non-4 type with a key2 rect (type 1 uses
row+0x3c4), type-4 button block with key4 lookup, and a switch whose table
entry for type 4 was read from the ELF. 2264 native/C cases pass. The tail's
create rejoins the switch; the button create passes key4rect directly (the
fold temp is dead); the rebuild flag_store slot is key2rect, replaced by
key3rect on the reconstruct path, and null with the flag set faults
natively (excluded). Saved Ghidra ASM had phantom instructions past the
switch head; objdump is the source of truth. Switch cases 2..25, row
construction, child visibility internals, live resources, scrollbar/skin/
visible gates remain open.

SETTINGS-ROW-SETTERS implements the saved label/progress/range bodies: label
selects +0x3c4 for type 1 else +0x104; progress drives +0x1570 for 0x17 else
+0x1724 with wrapped ((value-lo)*100)/(hi-lo) and always formats the stored
value into +0x24e8; range drives +0x13c0 for type 9 else +0x1498. Widget calls
run only when created; stores always run. 324 native/C cases pass. Fragments
must include the final pop; the progress format literal points at the shipped
empty string. The old divide-zero claim is withdrawn by UI-REVIEW: every zero
divisor raises; replacement returns EDOM explicitly. Case bodies 2..26, construction/visibility-
internals/live resources/scrollbar/skin/visible gates remain open.

SETTINGS-ROW-TYPE implements setType: changed cache/rebuild stores precede
renderItems, unchanged clears rebuild but still queries visibility, and the
query follows rendering.12480 native cases pass. Exact qualified child calls
matter: type24 omits1ca8, unknown types only update two label children. Do not
substitute hide-all or a generic visibility mask. Saved actual renderItems reads
the flag, so no invented post-render dirty clear. Host/sanitizer/ARM-qemu/TV CPU
join to owned model/cache passes; actual widgets/rendering/live resources open.

SETTINGS-MODEL replaces placeholder text/vector providers for an explicit owned
decoded snapshot: all item strings/value texts/image bytes/default localization
are copied, temporary capacities avoid hidden assignment/append allocation
failure, and copied values have distinct lifetimes.2048 real-provider calls plus
fault/reentry checks pass host/sanitizer/ARM-qemu/real-TV CPU. Row sink remains a
recorder, not a widget renderer. Firmware operator<< uses %d; empty/equality
results must be read from ARM clz/shift, not void-looking metadata. Full UString,
live DB/resource/module/widget/rendering/startup/visible gates remain open.

SETTINGS-DRAW implements the parent dispatcher previously saved by SVG-LIST-
REFRESH:18441 native/C cases and prior groups pass. Progress/mixed modes mutate
backing item types, not only local row type; image/button/selection/text/slider/
checkbox paths and temporary string/vector order are explicit. Empty value-list
buttons use resource key OK unless no-default; numeric endpoint fallback builds
and copies separate min/max strings. Actual provider/formatting/widget/rendering
behavior remains unproven; controlled dispatcher traces do not close those gates.

SVG-LIST-REFRESH implements single-row base/manager refresh and row setChecked;
2880+24 native/C comparisons pass. Refresh uses total+8 capped by allocated
slots, not visible size+0x10; unsigned first+count can wrap, unlike a relative
bounds test. Parent+0x60 is SettingItemsListBox::drawRow, now SETTINGS-DRAW.
Uncreated checkboxes do not update the row cache; created ones set then store.
An additional row-view test bug formed out-of-bounds rv_slots[i*8] pointers;
corrected indexing and all prior reference groups pass. This is not a proven
historical crash cause. Concrete parent/provider/rendering gates remain open.

ARM-HARNESS-REVIEW supersedes the14-case animation acceptance below. Owned opaque
strings/context, character-bounded slicing (NULL names are empty), parsing before
destruction, comparison operand order and signed container counts now pass153
native cases. Helpers are controlled valid-UTF8 fixtures, not full UString proof.
Scrollbar stub10c3f50 previously wrote through the wrong mapping; installers now
check allocation bounds. OAL1 payload checks previously hid behind publication;
unpublished restore now rejects invalid geometry/handled values atomically. Text
temporary is max-aligned. Old SIGSEGV has no retained core and didn't reproduce
in the reviewed starting binary; don't claim a historical cause or TV fault.
Use working host ARM GDB; bundled GDB's ncurses5 dependency is absent.

SVG list animation: SVG-LIST-ANIM implements startSelectAnimation gates,
rect snapshot and first-match animation start; 14 native/C comparisons
pass. Disabled/missing-row/unchanged-rect exits, the +0x24c/+0x25c
archive/store, the +12 name/+28 duration fields and atof*1000.0f float bits
are asserted. UString-deref, atof-PLT and ARM-trampoline slips were caught
and fixed. Parent refresh, scrollbar construction/rendering,
backend/visible gates remain open.

SVG list slide: SVG-LIST-SLIDE implements setSlideValue progress/slider/text
routing; 72 native/C comparisons pass. Two flag bytes and the type word
select progress vs slider paths; +0x1498/+0x13c0 bar, +0x1ca8 box, empty
UString format and +0x2df8 store are asserted; progress paths store nothing.
Page-size, stub-convention and stale-store slips were caught and fixed.
Parent refresh, scrollbar construction/rendering,
backend/visible gates remain open.

SVG list widgets: SVG-LIST-WIDGETS implements the numeric forward and the
selected-id gates/walk; 21 native/C comparisons pass. The +0x28c cell holds
the array address (two loads, not one); the +0x18d8 row offset is pure
arithmetic. Row editing (slide/progress/text paths), parent refresh,
scrollbar construction/rendering, backend/visible
gates remain open (animation closed by SVG-LIST-ANIM).

SVG list module: SVG-LIST-MODULE publishes ui.list v1 as the first consumer;
host/sanitizer/ARM-qemu/actual-Unix-IPC pass. Owned 9/5/16 geometry with
page aliases; verified chain with inert render counters; list-state/list-key
over socket/CLI; OAL1 reload persistence; suspend/shutdown gates; clean exit.
Widget getters/editing, parent refresh, scrollbar construction/rendering,
display/scanout/startup and visible parity remain open (animation closed by SVG-LIST-ANIM).

SVG list update: SVG-LIST-UPDATE implements the row-view getters
(total/last/item) and the full refresh; 100+20 native/C comparisons pass.
Total is slots, last wraps, item bounds-checks; update stores the virtual
total then refreshes window/scrollbar/animation in order. Entry-point calls
in this harness go through a volatile pointer (direct memcpy-init calls
miscompile at -O2). Widget getters/editing/parent/construction/animation/
backend/visible gates remain open.

SVG list scrollbar: SVG-LIST-SCROLLBAR implements create (thin forward) and
setScrollPosition (gate/store/show); 294 native/C comparisons pass. Create
forwards unchanged; setScrollPosition stores only when created and signed
first stays within signed vis, draws the background only with a clear +0xc8
byte, then draws the bar. A page-mapping slip (stub outside the mapped page)
and a fragment-length slip (line count reused as byte count) were caught and
fixed. Construction/rendering/backend/visible gates remain open.

SVG list impl: SVG-LIST-IMPL implements updateImpl and rotateRows; 6952
native/C comparisons pass. Rows +0x1C/+0x28/+0x2C/+0x34 are setFocus/(sret)
getWindowRect/setWindowPosition/setVisible; owner +0x58/+0x5C/+0x60 are
displayMessageIfListEmpty/drawRowWithListEmptyMessage/drawRow. A prior
+0x28/+0x1C slot reading is corrected here: decimal-28 is 0x1C setFocus,
decimal-40 is 0x28 getWindowRect. Getters/editing/parent/construction/
animation/backend/visible gates remain open.

SVG list scrollbar: SVG-LIST-SCROLL implements updateScrollBar; 4320
native/C comparisons pass. Create iff nonzero size with signed size below
the signed +0x6c total or the +0x22c flag is set; rect from literal offsets
with wrapping arithmetic, shown iff the list is visible, then positioned;
otherwise a created bar is hidden. A harness stub defect that clobbered r3
is fixed; preserving installers verified. Construction/position/animation/
backend/visible gates remain open.

SVG list rows: SVG-LIST-ROWS implements the manager field layout, focusItem
and updatePartial; 324 native/C comparisons pass. +12 first, +16 count,
+20 selected-rel, +28 row array; rel=index-first wraps, returns on zero
count/rel-reach/rel-selected, otherwise row +28 (0 then 1) and rel store.
selectedItem is first+selected. Partial forwards (index,false). updateImpl,
row widgets, getters/editing, scrollbar/animation, backend/visible gates
remain open.

SVG list moves: SVG-LIST-MOVE implements the eight primitive move/selection/
window bodies; 5040 native/C comparisons pass with exact call order/args.
Window to-top posts partial 0, to-bottom posts aux-size unchecked; up/down
shift first-visible by n with no animation, selection up/down focus
selected-item by n, of-window variants focus first-visible edges. Move/window/
animation target the list box; only manager queries and focusItem target
this+0xf8. Void bodies: errno only. Move targets/RowManager/getters/editing/
backend/visible gates remain open.

SVG list bodies: SVG-LIST-BODIES implements the seven lower key bodies;
26048 native/C comparisons pass with exact call order/args and handled truth.
Unhandled on zero +0x1ec count or zero size with no callbacks. Pure size reads
repeat as shipped. Page-down wraps past the signed last-page start and scrolls
otherwise (the native run corrected an inverted first implementation). Move/
window/animation run on the list box; only manager queries and focusItem run on
this+0xf8. Select consumes with or without a parent; first/last synthesize
group indices 0/count-1. Primitive implementations/getters/editing/backend/
visible gates remain open.

SVG list input: SVG-LIST-INPUT implements key/message/typed-value routing;
999216 shipped key cases,49344 message joins and68640 row-value cases pass.
Select/layout movement precedes page-down, page-up, then first/last; full-width
aliases can collide. Only first/last/window take the original message. A false
key result doesn't retry Window. Row type chooses selection ID/numeric/check
getter or raw+2df8/+2dfc cache; unknown full-width types return0 without a getter.
SVG-LIST-BODIES implements the seven lower bodies; primitive implementations/
getters/editing/backend/visible gates remain open.

Settings list: SETTINGS-LIST implements map and Right/Left/Digit bodies;65600
native map/matcher and138240 body cases pass. Select20e routes Right/Left. Digit
returns row presence independently of child result. Vertical writeback captures
row, dispatches key, resolves the record selected afterward, reads original-row
value and stores it in that record. Pin both lifetimes. Horizontal mirror swaps
fresh Left/Right events; don't reuse the parent's Up/Down conversion. Missing-
record guard isn't native bad-tree parity. SVG-LIST-INPUT later adds the saved
lower routing/value dispatch; actual lower actions/getters/editing/backend/
visible gates remain open.

Settings navigation: SETTINGS-NAVIGATION implements d56a24;101384 native ARM
logical-write/action/state matches plus strict host/sanitizer/ARM and prior
groups. Active vector holds IDs passed to getItemIndex(int), not SettingItem
pointers or widget indices. Cursor wrap/first-last jumps precede lookup; viewport
comparisons are signed32 with wrapping arithmetic. Captured rows survive setter
changes. Invalid-count/cursor errors are explicit non-parity bounds. SETTINGS-LIST
later implements the widget map/two bodies; typed rows/underlying SVG and real
backend/visible integration remain open.

Base settings input: SETTINGS-INPUT implements qualified map and five body
callbacks;65600 actual ARM map routes and86400 native method traces pass. Don't
reuse the Tab map:255 versus2bb, Select/paging/parent and menu truth differ.
Mute returns captured match truth, not DemoApp result. Description sentinel is
the pointer to14d4d52 BLANK, not null/text equality. Preserve prior nonempty text
when sentinel skips assignment; test empty after possible assignment. Horizontal
mirror translates fresh navigation events, ordinary Up/Down retains the original.
Primary+84 is concrete updateSettings (base pure virtual), not updateDisplay.
SETTINGS-NAVIGATION later implements navigation; real list/parent refresh and
owned backend/consumer remain open.

Tab/settings leaves: TAB-LEAF implements volume/digits/removal and qualified
base menu/quit/guide.238860 actual ARM cases include shipped signed division.
Volume tests content+18 isShowing, not a capability or focus flag. Digit raw32
wrap precedes signed remainder10000; store precedes direct SVG end at1104/4725.
That qualified end differs from the others' virtual end. Exit210 ends29a,
Menu22d/25b/251 resets picture selection then ends0. Guide pushes navigation0xb,
not a key; Quit/removal synthesize owned keys. No callback is a permission or
hardware-success proof. SETTINGS-INPUT subsequently adds the base map and five
input bodies; real list/navigation/backend/UI remain open.

Tab fallback dispatch: TAB-DISPATCH implements d6fe14's type1004 map and the
pre-first caller join.65600 shipped map/matcher routes and16384 caller joins
pass; the latter uses the separately verified C pre-handler as a virtual method.
Full-width types/IDs matter; no wildcard entries occur in this concrete map.
Menu22d/251/2bb/25b/210 calls qualified SettingsDialog::onMenuPress and consumes
regardless of its result. Extra2c9/2c8/2da route unchanged to Right/Left.
All callbacks receive the original borrowed event; pre errors/consumption skip
fallback. Remaining base/leaf methods and backend/consumer are not attached.

Outer pre-handler: TAB-PREHANDLE implements d700a0 via owned backend callbacks;
65664 valid-tree shipped ARM traces/state/handled truth match. Marker is
vertical_tabs. Vertical Right rechecks activation after focus and may delegate
to base (d703bc ->d70526); don't flatten it to unconditional consumption.
Focused Left/Right consumes independently of child result; Menu/25b can delegate
to base after side effects. Original event identity differs from synthesized/
posted owned keys. Native caller tests zero/nonzero, so API normalizes handled.
Missing required child returns ENODATA instead of a native invalid dereference;
that safety path is not native parity proof. TAB-DISPATCH subsequently implements
the fallback map; real backend/UI integration remains open.

Tab events: TAB-EVENTS implements native onUpDownPress/onRightLeftPress behind
ordered backend callbacks;1008 actual shipped method-body traces/state matches
pass under qemu. Up/Down updates the list before clearing open, then reads the
possibly changed activation/content state. Left/Right gates once then hide/group
key/title/show even if hide changes the gate. These methods are not the outer
pre-handler: do not route every raw key to them or infer successful focus from
an action. No UI consumer/native backend/rendering is silently attached.

Hotel context: HOTEL-CONTEXT maps the separate HMCSettings table and raw
mode byte+1d/OSD word+28/picture byte+2d. db_tables is BSS initialized by
NvramStorage; its +60 binding is verified from the constructor. settings.hotel
and hotel-state SELECT only, unlike the vendor initializer's schema sync.
Saved DB row0/1/0 is not a live cache poll. SQLite int conversion precedes byte/
word stores;345 actual shipped row-copy cases and real vendor-SQLite ARM tests
pass. Publication failure/stop no longer removes peers or leaves cached DB reads
available; closed writable connections report unwritable. Full defaults/cache/
writer/controller/hardware acceptance remains open; no TV access.

Content header: CONTENT-HEADER-OWNERSHIP resolves Picture show's primary+50:
destroyComponents clears only that content object's own+140..150 pointer fields.
It is not paint and does not target TabDialog's separate header. Source ownership
does not establish matched-frame execution or raster parity.

Retained mutation: TAB-WRITEBACK adds ui.navigation v2 independent setters,
preserving the v1 prefix; OAN2 keeps all stored tab/item bits/submenu bytes and
reads legacy OAN1. Setters do not enqueue/draw/update/focus or infer a close.
1792 shipped setter cases/1792 DSO snapshot round-trips pass alongside full host,
sanitizer/ARM/actual Unix IPC. Picture content vptr14e8878 proves+8 show/+c hide/
+18 isShowing/+1c isFocused; old “validity/instant destruction on failure” claims
are corrected at source. hideSubMenu checks showing; TabDialog destroy handles
nonnull content and conditionally restores saved open for global search. These
are separate lifecycle paths, still awaiting the actual UI consumer. No TV access.

Profile context: TAB-CONTEXT resolves DemoApp+314/slot3c to getMenuCapability,
whose byte9 becomes TabDialog37a0 (record at least11 bytes). Normal source is
swprofile Config/Connectivity:Connectivity, default0, enabled exactly when1;
hotel support is Config/HotelTv:HotelMode/default1, also exactly1. Null capability
object's menu fallback sets connectivity1; Wi-Fi is a different gate. Bounded
scalar reader and reloadable ui.profile supply copied immutable facts only.
65281 actual shipped hashes/27 saved-profile lookups, host/sanitizer/ARM DSO
lifecycle and23-module host loader pass; no TV access or consumer/native context
acceptance. Saved profile header size exceeds file; do not copy beyond actual
bytes or assume a complete profile-integrity check from numeric lookups.

Initial selection: TAB-SELECTION resolves missing/unavailable requested tabs to
the first created tab (UIGroup selected index0); requested raw IDs map to
creation-order indices. Empty group has no focused tab while initial content
tab remains0. Common helper matches shipped group functions in9216 qemu cases,
with stubbed vector/focus callbacks, not full native UI execution. Later key/
modal/writeback/runtime context and consumer integration remain open.

TabDialog prerequisites: TAB-NAVIGATION-2026-11-03 recovers hotel/profile/app/
entry-dependent availability and signed item>0/open-submenu focus request.
Predicate matches the actual shipped ARM function in884736 qemu cases; native
context acquisition/content validity/focus permission/writeback/UI remain open.
QuickMenu(false) and launcher(true) entries are distinct. d6faec is
updateGlyphAndTitle; the real preHandleKeyPressMessage is d700a0. Older Select/
per-type key summaries conflated layers and cannot serve as a key controller.

Navigation provider: NAVIGATION-SERVICE-2026-11-03 implements reloadable state/
queue and actual nav-* CLI/Unix IPC. Firmware constructor defaults fields0;
message ctor stores route, not selection. Requests read current retained state
at take, so multiple pending requests can observe the later selection. Enqueue
is not construction/dispatch. OAN1 preserves queued IDs without native-struct
serialization. Capacity16 is a project limit; full pressure parity, actual
focus/modal/UI consumer, TabDialog writeback and4b/a6 context remain open.
Host/sanitizers/ARM-qemu/local Unix IPC passed; no TV access or drawing.

Launcher result contract: LAUNCHER-ROUTING-2026-11-03 follows the guarded main
Select/modal-return path to OperationFinder navigation13, distinct from QuickMenu
navigation12. Full62-entry signed conversion and28 unconditional ordered settings
plans are implemented/tested against firmware. Base network retains row; base
entries retain open-submenu flag. Enqueue-front is not immediate construction.
Do not equate this with every Select or wire the captured shortcut screen
straight into a full list.4b/a6 require extra portal/runtime context; no such
work, logging/telemetry or service/UI integration was silently included.

Subsequent-agent review: AGENT-WORK-REVIEW-2026-11-03 corrects scanner partial/
unterminated keys, unrestricted pointer reads and snapshot offsets. Fresh ARM
shows+ac lookup keys can survive UString assignment; raw+a4 metadata is always
retained but is not displayed character data. Menu inventory154 cases checks
out as syntactic case-local calls, not resolved goto/delegate outcomes.
SubLauncher setFocus/isShowing virtuals are verified. TabDialog was absent from
the identity table: no old scan proves it absent or identifies the visible tabs.
VK1043 differs from ICE593/0x251; matching XML names and DIAL app receipt do
not prove the internal key was handled. No-effect1043 does not identify a
profile/modal/translation failure. Apparent slider+30 remains conditional on
unmatched capture/candidate evidence, not a proved per-type renderer rule.

Glyph routing/background (2026-11-03): UI-GLYPH-ROUTING proves the firmware
nonnull-context GPU branch and checks saved vtables/context bytes; it does not
trace the captured frame. Opaque-parent native comparison gives1318 white core/
1072 differences vs vendor1446; opacity alone does not close the mismatch.
Title alpha255 is an explicit test condition, not independently observed there.
Actual parent paint/active FBO/presentation is next; do not refit title geometry
or infer CPU rendering from the existence of CPU fallback methods.

GPU title limit (2026-11-03): UI-FONT-GPU implements coverage textures/font
shader plus the shipped RGBA FBO/composition pass in the lower GLES owner.
Native private-pbuffer checks pass; they do not establish title parity. One-pass
core1971/vendor1446 differs525, two-pass core1228 differs1150. Native varying
declarations give the same full output as the old composition shader here;
neither GPU usage nor precision changes close the saved pixel discrepancy.
Configured context association is not execution tracing of the title command.
The earlier Surface address is now freed/rejected: do not follow its stale fields.
No new geometry correction follows from these raster results. Service text
integration, actual rendering route/state and independent acceptance remain open.

Font X correction (2026-11-03): FONT-X-OFFSET checks the actual ARM b4247c
ldrsb from object+5 and b42482 rsbs. This is -signed global minimum-left,
NOT a zero getter. Earlier claims inferred a return value from vtable identity
and misread saved instructions. Font18 minimum-23/live header e9 and font7
minimum-18 account for title23 and normal MODE-row18 without fitted geometry.
Boxed renderer now reserves that offset; raw glyph origins remain explicit.
Title matches retained position and capture bounds, not yet all raster pixels.

Retained title origin (2026-11-03): UI-TITLE-LIVE-GRAPH follows read-only native
widget->Surface->TextCommand->LineObj fields while owner shows stock settings.
Surface108,5,691,95 and LineObj23,5 account for current ink136..388/31..85;
exact text and zero margins/unit glyph ratio verified. Correction: the
BitmapFont getter is not zero; FONT-X-OFFSET proves its metric-derived23.
Do not shift widget/resource geometry to implement that offset.
Flag+1b1 flows to CharClipping, not bold/font type. Early framebuffer samples
captured launcher frames before the second owner cue; no MAU bug follows.

Title layout correction (2026-11-03): UI-TITLE-BOX integrates the existing
boxed renderer into ui.title. The previous diagnostic bypassed vertical layout;
font18 height80 in a90px viewport accounts for5px Y via center positioning.
Glyph bearing invariance did not force shifted widget geometry. Full viewport/
clipping now used;23px X delta remains open, title default-off, no fitted inset.
Native CPU corpus passes without drawing or relinquishing stock ownership.

Subsequent UI review (2026-11-02): UI-WORK-REVIEW fixes scanner read span after
extended draw-control fields and gates presets on ui.edit=1. Later saved live
scan has a created font18 title candidate and list/row geometry, superseding
the earlier no-created-instance sample. Matching geometry narrows the remaining
title delta; non-atomic candidates without draw-control/frame association are
not definitive proof that every other transform/input is excluded. Title stays
default-off. Focused ink and lab slider edits are not full focused-font/widget
or settings parity. Research preserved under workbench/agent-ui-review-20261102.

Label content (2026-11-02): UI-ROW-LABELS traces ordinary SettingItem key
localization and drawRow without a prefix. Profile section Languages/value
Dictionary resolves MODE to exact Dutch Modus, with no hidden spaces/control
markup. Custom hashed IDs and locale slots are now established for this record;
the flattened string inventory alone did not establish them. The translation-
fit branch can choose a maximum-width translation; its live enablement is
unread. Stored Dutch MODE is ruled out as an18px-padding source, while actual
parent/window/resource/ratio and visible parity remain open. Character-conversion
slim_i18n symbols are not the UI dictionary-key lookup entry point.

Live UI scope (2026-11-02): UI-LIVE-OBJECTS scans only readable private [heap]
for known firmware vptrs; matches are non-atomic candidates, not active-window
proof, and absent matches do not cover other arenas/subclasses. Current scan
finds only6 uncreated textbox candidates. Owner confirms HDMI1 video playing:
blank OSD and WS OTHER must not be called standby or a failed display. Menu
HTTP201 did not prove handling. Old wspoll.c has an8-byte read into ext[4] and
other framing/state defects; it was not run. Host WS queried state instead.

Local text rendering (2026-11-02): UI-TEXT-VIEWPORT verifies widget alignment4
maps to HAL start/center; all9 mappings/default implemented in text_origin and
the new unit-ratio single-line font_box renderer. Local Y2/1 for actual tested
regular/bold surfaces is not absolute live placement proof. Dialog margins,
initial list insets and setLabel itself add no fixed padding. Correction:
font7's global minimum-left-18 DOES explain conditional X31 -> fitted49.
Use the recovered FONT-X-OFFSET rule, not a fitted18px constant; other labels'
indentation and live style/interaction integration remain open.

Textbox composition (2026-11-02): UI-TEXTBOX-COMPOSE confirms lines==1 uses
full-height horizontal row slices, without subtracting top/bottom caps. Actual
489/488 give corrected text heights66/70 and regular/bold font7/20 for the
tested explicit parent, not a measured live instance. Their text colors are
raw stroke strings; fill is none. A new normal fresh-box composer covers
geometry/style only; actual parent/glyph/ratio/clip and visual acceptance open.
Pre-mask textPos returns ENOTSUP pending full second-pass/cache behavior.

Ordered masks (2026-11-02): UI-ROW-WINDOWS proves renderGroup clears/builds
the same container consulted by its transform. First mask is stored raw;
pre-mask rectangles are identity, later rectangles use the cached first mask.
Prelooking up all raw rectangles would change behavior. New ordered geometry
helper composes actual460 child windows for a supplied parent; it does not
establish live parent/font/raster parity. Animation-group seek/depth quirks are
explicitly outside this helper's supported path, not silently normalized.

First theme consumer (2026-11-02): UI-THEME-SKIN replaces ui_vendor's hardcoded
marker-presence list with actual held provider lookup, testing all8 numeric
priorities and removal/rebind. No view persists beyond selection; active mode
is a scalar. This is the existing ui.launch_anim=1 stand-in diagnostic, not
evidence of a vendor launcher transition or complete theme/widget integration.
Real pack still selects DialogLauncher mode60/type4; settings origins stay fitted.

Theme ownership (2026-11-02): UI-THEME-PROVIDER adds owned index/binary snapshots
and ui.theme v1. Case-sensitive CRC32 name lookup is the first matching hash,
ID lookup is index position. All record boundaries validate before publication.
Returned views/strings borrow provider memory: keep the registry hold until
finished, not just through lookup. File edits cannot change published bytes;
reload rereads paths but not host configuration. Host old-binary rollback and
actual UI consumer/style/rendering integration remain open.

Runtime resource view (2026-11-02): UI-BINSVG-VIEW adds bounded single-record
parsing and raw named rectangle lookup. All702 shipped records validate;
resource477 geometry feeds maintained layout helpers without hardcoded slice
coordinates. RectangleContainer returns the first duplicate; group selection
includes descendants of the first matching group and stops at its closing tag.
Raw resource geometry is not transformed widget/window or framebuffer geometry.
Indexed loading/provider and UI integration remain open.

Horizontal text correction (2026-11-02): UI-HORIZONTAL-ORIGIN checks the ARM
glyph-data offset: end alignment subtracts final right ink boundary byte3,
not advance byte4. Physical width excludes final spacing and adjusts first/last
bearings; pen advance is a separate API. Center overhang trims both ends and
successful slices reset X0. End traversal paints in reverse. New plain aligned
line renderer is tested offscreen; full widget/style/shaping integration is open.

Text origins (2026-11-02): UI-TEXT-ORIGIN confirms concrete list/row/textbox
zero-margin bindings and recovers vertical policies. Center's half-division
truncates toward0; per-line ratio conversion floors two reference-dependent
positions separately. Existing font_text_draw still takes a caller-supplied
glyph origin, not a recovered complete baseline. Horizontal style/direction/
truncation and actual widget inputs remain open.

Horizontal stretch (2026-11-02): UI-SLICE-STRETCH preserves double ratio and
separate truncation of relative X and width; independently scaling corners can
misplace an edge. Nonpositive mask width retains prior ratio; changing surface
does not reset mask validity. The477 composed arithmetic path passes, but actual
runtime parent/window/text origin and UI integration remain open.

List measurement (2026-11-02): UI-LIST-METRICS recovers two phases: raw slices
reset top/bottom/steps, then painted rowPos updates cached row size/side insets.
Visible count precedes that loop, so horizontal count sees previous insets.
Missing rowPos retains state. The old text-setup widget-name expansion and
four-variant-table theory are withdrawn: pointer chains prove normal IDs
14/17/18/22/23=mTopL/mRowL/mRowM/mRowR/mBotL. Runtime UI integration is open.

Mask/row layout (2026-11-02): UI-MASK-LAYOUT records exact numeric anchor
cases rather than an assumed centered grid. Mask positioning preserves spans;
unsupported alignment still subtracts mask origin. Mirrored horizontal rows
use window.right, not width. Tested pure helpers exist, but runtime field
population, complete slice composition and text baseline remain open.

Text setup correction (2026-11-02): UI-TEXT-GEOMETRY closes the single-line
consumer: textPos is copied to+1ec then used by foreground; +254 is addition.
The manual correction scales height with float32/truncation toward zero, not
width or round-half-away. Font-marker65 is fontRegular. Newer text-setup prose
did not override the already preserved instruction evidence; corrected there.
49,728 VFP comparisons pass qemu/TV, but full mask/row/baseline layout is open.

Native font correction (2026-11-01): the theme's38 EF41 font records contain
signed metrics, packed UTF8 keys and raw8-bit coverage, decoded by UIBitmapFont /
hal::BitmapFont. Its file-font pack is empty. FreeType/browser references alone
did not prove the settings-row raster path. UI-FONTS records the bounded reader
and all-record host/sanitizer/ARM-qemu/TV checks. UI-FONT-SELECTION later recovers
startup20 IDs/heights and generic typed selection with global-smallest fallback;
per-widget font choice and text layout/render integration remain open.
Some oversized signed metrics wrap;
vendor draw loops leave those glyphs blank, rather than reading a huge bitmap.
UI-GLYPH-DRAW subsequently supplies a tested single-glyph compositor and resolves
SVG font-marker priority. Focused label488 changes to fontBold and textPos height42,
while unfocused489 has no font marker and height40. Recoloring captured white
ink alone therefore does not establish focused text parity. Whole-string layout
and actual widget setup remain open; glyph tests draw only offscreen memory.

UI engine review correction (2026-11-01): posting engine code under the skin
owner did not protect engine lifetime and leaked heap userdata when skin posts
were purged. ui.engine v2 now posts only skin-owned trampolines, uses a bounded
value queue and re-registers both skins after engine replacement. See UI-ENGINE-
REVIEW for242 host checks/sanitizers/native contracts and real GPU restoration.
Earlier v1 seam evidence does not establish those failure paths.

“Implemented,” “loads,” “read back,” “historically visible,” and “works independently
at cold boot” are separate claims. Tests only support their exercised scope.
A failed probe may show a bad request or missing init, not an unusable API.

Use the TV's own firmware dump. Medion/sibling-kernel findings in old chronology
are not target evidence. Ghidra signatures and decompilation can be wrong:
check instruction arguments/return paths and relocations. Aurora's regular ELF
symbol table is stripped but rich dynamic symbols remain; nm -D works.
Symbol/function counts depend on the counting method and do not establish an ABI.

## Known red herrings and replacements

| superseded claim or tempting detour | current conclusion and evidence |
|---|---|
| A failed module load returning NULL means fallback can start immediately | Init can retain a busy DSO despite NULL. SKIN-SELECTION tracks the retained candidate and waits for normal unload/quiescence before loading vendor; native injected-gate tests verify no overlap. |
| `gridFA.svg` `rowPos` (208,160,81,69) is the portal's item geometry | gridFA (18, 1280x720) is a scrollbar template used by later screens. The apps portal uses `FullScreenGridFA.svg` (375): rowPos/mRowM (225,121,320,230), mRowL (156,122,0,230). Its mTopL/mBotL are zero-size paths/polylines, not rectangles. APPS-GRID. |
| Readiness must track the newest queued UI serial, or a retained old receipt is enough after reload | Track the first accepted request of that UI/provider generation. Any later actual successful receipt in that namespace can acknowledge it; old serials cannot. Chasing each new request can starve readiness under repaint/coalescing. UI-ASYNC. |
| The TV's installed OAI1 bundle includes the recovered rail-highlight animation | Its /buffer/openaurora/ui inventory still lacks rail_hl01..11. RAIL-ASSETS exports verified vendor frames to durable ignored workbench and tests a private temporary complete bundle on the real GPU; installed assets are unchanged. Visible frame order/30ms cadence remain open. |
| The original rail test proves a full asset bundle loops all eleven frames | It loaded only highlights. MAX_ICONS24 silently admitted just nine frames alongside title/five glyphs/nine cards. RAIL-ASSETS derives capacity29 from maximum content, reproduces the old failure and checks every frame/wrap with a full normal bundle. GPU image receipts do not establish scanout frame order/cadence. |
| A unique completion ticket also makes image cache revisions safe after consumer reload | GPU upload revisions must increase independently. scene_display uses host-owner-id revision namespaces and increments activation revisions when reusing an open provider; an old cached revision cannot identify a newly allocated canvas. SCENE-DISPLAY. |
| GPU enqueue success can replace synchronous display.present success or acknowledge UI readiness | scene_display publishes separate display.async request/latest receipts; its legacy present rejects ENOTSUP. Coalesced serials do not get success receipts. ui_fb must consume actual completions before writing readiness; that integration is still pending. SCENE-DISPLAY. |
| A client DSO's static ticket counter guarantees public ticket uniqueness across reload | Unloading can reset that counter. mod_graphics maps internal tickets to host owner-id/sequence tokens; actual DSO reload tests reject old tickets. GRAPHICS-MODULE. |
| Reaping a signaled GPU child certifies EGL cleanup or permits automatic recovery | Raw wait status proves process death. Graphics quiescence latches unproven cleanup and retains the faulted provider; native abnormal release/recovery remains a separate firmware investigation. Device-free fixture only; no actual GPU was killed. GRAPHICS-MODULE. |
| A sealed image cannot be mapped on the TV, or qemu's ancillary leak proves a kernel leak | Actual target mmap_region rejects VM_SHARED when sealing made the writable count negative, even for PROT_READ. MAP_PRIVATE passes with all seals retained. Excess-descriptor cleanup passes on TV; the small-control-buffer leak occurred only under ARM/qemu. SCENE-BROKER records both distinct findings. |
| Closing inherited fd>=3 in a directly Mali-linked helper is necessarily safe | Library constructors run before main and can own descriptors by then. SCENE-HELPER now tests an EGL-free bootstrap that closes inherited fds before loading the renderer. The renderer remains loaded until child exit; no async host service exists yet. |
| A10ms controller tick requires100Hz scanout; pbuffer readback timings describe direct GPU presentation | Controller sampling, display refresh and renderer pacing are distinct. Native EGL window/cache diagnostic achieved its50Hz target and owner-observed smooth full-screen effects, with complete restoration. Production async service/worker remains open. EGL-WINDOW. |
| Successful GPU rendering/readback means smooth native display, or the driver says a shared segment was created so remove it | Offscreen Mali tests pass, but1080p round trips cost about60ms/frame before display commit. Native-window/swap ownership is still open. Existing stock-owned key33787/shmid32769 merely had attachment timestamps updated; never remove it. EGL-SCENE. |
| A quad with vertical sides implies bilinear UV interpolation; geometry alone reproduces the animation | Vendor draws GL_TRIANGLE_FAN with w=1, uses GL_LINEAR texel sampling and an alpha shader/blend. Correct fan interpolation, filtering and fade are implemented; real fb1 commits/restoration pass, but general CPU transforms are slow. UI-SCENE-REVIEW. |
| Sending dialog progress to display guarantees frames appear; a v1 pointer clear also clears v2 | ui_fb now paints on every progress event without unrelated timers and clears both aliases before provider dlclose. Interrupt/failed-resume/provider removal regressions pass. UI-SCENE-REVIEW. |
| GetOPUGain can back up and exactly restore raw gain | Kernel getter reads cached fields, then reply handler remaps exactly100 to0x8000. Those raw values cannot be distinguished by this query. No DSP/audio ACK exists. SPEAKER-GAIN. |
| SetOPUGain accepts the UI's0..100 speaker-volume scale | Direct channel operands are bounded0..0x8000 and bypass Mod_Cell_SetVol's AQ/balance/ratio path. UI speaker out gain is a separate ALSA control; lower codec/client tests do not establish audible application. SPEAKER-GAIN. |
| posix_spawn return0 proves helper exec/startup succeeded; qemu return0 for missing exec is a bug | Target libc forks, returns PID/0 and can later exit127 after exec failure. Direct ARM instructions and minimal reproduction confirm it. Module handles delayed EOF/reaping; X_OK only catches obvious missing paths. MIXER-MODULE. |
| Moving I/O to a worker makes its service RPC nonblocking | Owner open/send/gain/receive RPCs still wait for the worker. Loop-thread bind_session now refuses all arguments until async completion exists. Quiesce no longer waits 500ms. WORK-REVIEW. |
| Animation service timer_add automatically belongs to the provider | Service calls inherit the consumer's current owner. ui_anim now registers its timer through its own owned post; resume restores the timer. WORK-REVIEW. |
| An empty post queue proves a busy shutdown gate cannot finish | A worker can post later. Busy gates may wait indefinitely; no-work errors concern non-quiescence holds. WORK-REVIEW/SHUTDOWN. |
| SSH closed, no root/RCE, TV offline | Historical pre-root/outage states. Current last verified rooted stock UI is in MEMORY and STABILITY. |
| Web OmarchyTV currently boots by default | Historically proven; now web/native boot disabled, oa_safe present, oa_boot absent. MEMORY owns state. |
| Every aurora.elf path names vendor code | artifacts/payload/aurora.elf is a shell boot hook. vendor:/com.nvt.idtv/aurora.elf is the ARM application. Check file type/provenance. |
| Any recovery image/stick builder restores current protections | Only the hashed recovery-stability pair is the tested current pair. Raw mtd13/pre-stability files are older. Artifact map distinguishes them. |
| Failed USB attempts proved malformed .scr syntax | 2026-12-16: the exact 584-byte script blink-looped with no USB reads (xboot triggers on OK with no media, T1–T3); removing only `start_progress_bar`/`stopprogressbar` (v3, same fatload/ubi/fatwrite lines) completed the /conf recovery to stock. LED blinking is not execution proof; the progress-bar hang point inside xboot is unestablished. STABILITY. |
| Stock Set_DpSource sends only desc words 0..2 | Disproved 2026-12-16 (aurora MD5 64c252340d3af6c5d66072611b7bad7a; NDAL3 MD5 c842bad804302ec822076c3d9d3ce31d): `plat_drm_connect_dpsource` @0x92cbe0 memcpy's desc[3..] to stack args (`ldmia r4,{r1,r2,r3}` + `memcpy(sp, desc+12, 0x198)`), and `Hal_Video_Drm_Set_DpSource` @0x4e7c472c rebuilds the full 0x1a4-byte descriptor and ioctls `0xc1a46451`. Stock `plat_drm_get_dpsource` @0x92cac8 fetches via `G_EXT_CTRLS 0xa00968` on fd=`info[1]` (`ldr r0,[r7,#4]`) with no zeroing. Our zeroing of words 2..8 deviates: words 3/4 are htotal/vtotal, and a fetch raced ahead of receiver lock returns the previous port's totals (2026-12-16 captures), which the kernel latches verbatim. Fix implemented 2026-12-16: `drm_connect` polls VIN lock (bounded 40×50 ms) before the fetch and sends fetched words unzeroed, zeroing only on timeout (log `timing=fetched|zeroed`). On-TV owner-verified: HDMI1 select fetched 4400x2250, correct full-screen, drops gone; HDMI1↔HDMI2 switches clean both ways (one return select timed out to zeroed yet stayed clean — latched modeinfo persists). Raw dumps: artifacts/analysis/dpsource-2026-12-16/. |
| Empty inputs showing VIU vertical bars need no UI state | `ui_omarchy` now paints an opaque No Signal dialog over external inputs when lock is absent: HDMI types dialog on definite RX loss (`video_status()==0`, `source.vin_status=1` in the native profile), other external inputs dialog when the status query is unavailable (no lock seam for AV/VGA in this tree — a working AV device would false-positive). The 1 Hz clock presents through the dialog clears. Owner-verified on-TV 2026-12-16: dialog on empty inputs, Deck back clean, no bars/drops. Host coverage: `check-ui-skin` fake-VIN dialog scenario. |
| `/dev/kmem` can be re-enabled by rebuilding the vendor kernel | No: kernel is signed (never patch ker0/xboot/U-Boot) and built without devkmem. `oa-mem` (loadable miscdevice, root-only 0600) provides the kmem-equivalent streaming read/write/lseek instead: amode 0 phys-ioremap, 1 phys-direct (delta), 2 raw VA, per-open via `OA_MEM_IOC_PARAMS`. Verified on-TV 2026-12-16 (direct RAM re-read/write-back-same, ioremap EHCI caps, raw `_text` read; clean rmmod, no new oops in final build). Vendor VFS quirk found en route: chardev `read` ppos ignores `llseek`-set `f_pos` (starts 0, advances by bytes) — oa-mem tracks `ctx->pos`. Recipe: `tools/boot/kernel/README.md`. |
| Wedged `oa_dummap` (Loading) can be rmmod'd live | 2026-12-16: `rmmod oa_dummap` returns EBUSY — the loader thread stuck in the init oops (`oa_dummap_init` → `kallsyms_lookup_name` → `mod_find_symname` strcmp on a bad pointer, right after the fb-wipe peekpoke/drmmaster probes in the takeover sequence) holds the refcount; it clears only on reboot. The bundle binary is the Dec-15 verified md5 `7f356f0e…`, so the wedge is sequence/environmental, not a stale build. `takeover-full.sh` no longer auto-loads `oa-dummap` (optional; `mod_display` falls back to fbdev) — insmod it manually only for dumb-GEM experiments. `oa_viu` loads Live and is unaffected. |
| Cold-boot HDMI shows VIU stripes because desc timing is zeroed/stale | Corrected root cause (2026-12-16, cold boot; supersedes the earlier FR2IP-ctx+0x2c theory — kernel asm shows HDMI code 7 never enters `KER_FR2IP_DRM_SET_DP_SOURCE`): card0 ioctl 0x51 → `ndp_drm_crtc_set_dp_source_ioctl` → `NDP_VIDEO_SET_DP_SOURCE(dev,desc)` → `NDP_ExtSrc_CheckDPSource` case 6/7 → `_VIU_CheckReconnect` → `NDP_ExtSrc_ChangeInput(path,12..15)` + kernel `PLAT_VIU_ChangeInput`. Live at cold boot all of that works: connect-info populated (+0x1c=1, +0x20=source id 12..15 via s_input, +0x24=path), `g_v4l2_drm[0]` latched code7 4400x2250, curtype[0] switched 12/15 — yet the panel/vidcap still show the VIU test pattern. The HDMI `ChangeInput` closes FR2IP (dmesg: `FR2IP_SYS_Close`, then dev0 `InstallStatusCallback fr2ip sys context doesn't ready`, `KER_FR2IP_DRM_Close plane0 already closed`) and nothing reopens it at cold boot; stock runtime works with the identical userspace sequence, so the missing piece is boot-time kernel display state (FR2IP/PRELBM open, test-pattern/SetVID path), not desc timing and not ESPlayer (aurora imports only `ESPLAYERSRV_Open` and never calls `ESPLAYERCLIENT_Send_Cmd`). Ruled out live: 6 s lock-wait + fetched timing, `plat.drm_init=1`, `Hal_VideoDec_Init/Open`, decoder set_fmt+Streamon session, `ESPLAYERSRV_Open`, `oa-viuctl change` re-runs, code-0 submit (opens FR2IP dev1, closed again by the next HDMI select), SETPLANE fb65/63 commits. Fix = replicate the stock kernel open/SetVID/test-pattern state in the cold path (oa-viu direct-call ioctl added for the live experiments). Runtime takeover is unaffected (stock populated the state during its boot). Production fix verified on-TV 2026-12-16 (cold boot, no manual helpers): mod_plat sets the panel at init (`NDAL_VideoExt_SetPanel`, DE height 0→2160); mod_source cold path overlays the recovered timing blocks in drm_connect for 4400x2250 (kernel G_EXT fetch returns 720x480 defaults at cold), then OpenFr2ip + plane commits + FindMode/ConfigMode_HDMI/SetVID via oa-viu, plus a syncinfo-derived correction of the transposed VidSetting crop-end words (1080x1920 → 3840x2160) that otherwise stretches the picture. HDMI1 full-frame correct proportions owner-confirmed on the panel; HDMI2 capture-verified. Note: cold boots also require refreshed bundle manifests after deployment (takeover-full.sh verifies sha256 and aborts to stock on mismatch). |
| Cold-boot intro does not play because gst env is inherited from stock | `wp_intro` now force-sets GST_PLUGIN_PATH[_1_0]/SCANNER/OMX_CONFIG_DIR/REGISTRY[_1_0] and merges librt+libnpc preloads (stock env shadows with `GST_REGISTRY_1_0=/tmp/gst-registry.bin`, an empty-registry scan missing h264parse/omx elements). Pipeline then runs at cold boot (127 frames, fb0 pans rc=0) but the panel still shows video-plane garbage: fb0 scanout composition is not enabled at cold boot (same missing display-init class as the HDMI latch). Manual env-identical introplay run works (126 submits). Fixed 2026-12-16: at cold boot fb0 `fix.line_length` reads 0 (log hint `fb0 1920x1080 line=0`) and the plane is never activated, so converted frames overwrote row 0 and nothing scanned out (black intro). `oa-introplay` fb0_init now re-PUTs the var with FB_ACTIVATE_NOW before mmap and re-reads fix info (line=7680 after); intro verified visible full-frame mid-playback on cold boot captures 2026-12-16. UI fade-in over the intro added 2026-12-16: ui_omarchy paints the full UI during the intro's last 40% under an OA_FS_UNIFORM_ONLY scene-alpha ramp (smoothstep of elapsed/expected duration, 66ms intro tick); coldfull enables display.renderer=egl so the fade composites on GPU (Mali window worker ready at cold boot) instead of the ~900ms/frame CPU warp that read as a wipe. Owner-verified on panel: much better. |
| Cold-boot source selection failed because mod_source was down | Surviving last-boot `/buffer/oa-full.log` (2026-12-16) shows mod_source started, HPD poll reporting connections, IR and UI presented, and no select attempt reaching `change_input` in that boot; `oa-full.log` is truncated per boot, so earlier attempts' logs are lost. `takeover-full.sh` now rotates it to `oa-full.prev.log`; the same-source return and no-VIN-tile paths now log. Remote SOURCE is NEC 56/KeyAux (IR-KEYMAP). On-TV cold source switching remains unverified. |
| Mains-cut gate exhaustion is reliable | Unsynced `/conf` token writes could be lost on abrupt power loss, and any boot left to stability clears the token (history stuck at fail=1 on 2026-12-16); `oa-boot-gate.sh` now syncs token writes. Deterministic in-UI path: Settings → Troubleshooting → Failsafe to stock (two OK presses) → core `failsafe-stock` sets `oa_safe`, removes `oa_boot`, pins both fail counters at 3, syncs and clean-exits; the supervisor stops the feeder and the MCU resets to stock. The same page shows loop-safe status (eth0/carrier/address, SSH/telnet/DIAL listeners, NAM/DIAL/keepalive pidfiles, plat HAL, source and network services — never the blocking BWL `is_up`) and a Reactivate network button → core `net-reactivate` loads `ntkethmac` if eth0 is absent, `ifconfig up`, detached DHCP for the usual lease. Host-tested (`check-ui-skin`); bundles prepped on-TV, on-TV execution unverified. |
| Native replacement can be reduced to an HDMI launcher | No. Tiers order full parity work; only telemetry/ads are excluded by owner. ARCHITECTURE/TODO. |
| Revisit script.txt, IRsim or broken Robotest to obtain root | Root already exists; AURORA-INFLUENCE records those old dead ends. IR driver injection paths also do not prove active app startup paths. |
| fb0 BGRA but fb1 RGBA | All measured 32bpp OSD layers are BGRA. Old tvshot red/blue decoding was wrong; pre-fix captures need provenance. UI-PARITY. |
| Correcting BGRA means swapping every RGBA buffer or saved PNG | OAI1/blit inputs intentionally use RGBA; display converts to BGRA. Screenshot PNGs are already RGB. tvshot's separate RGB565 decoder and legacy splash writer were corrected offline. UI-PARITY. |
| 1.62/255 image error proves UI parity | One selected framebuffer comparison, not interactive behavior, all screens or visible independent startup. UI-PARITY/TODO-AUDIT. |
| Captured background RGB(14,14,13) proves the vendor portal is opaque | It does not establish alpha or composition over video. UI-TRANSPARENCY recovers the unnamed#242628/raw opacity6 rectangle and ARM conversion to alpha153. display.alpha and corrected source-over/CPU premultiplication now produce actual GPU BGRA24,23,22,153. Independent real-video appearance remains open. |
| Static screen parity permits omitting animations or UI flair | Vendor transitions, focus/selection feedback, scrolling and other UI/UX effects are required. List/dialog controller behavior is offline in mod_ui_anim; the text-slide caller is wired in mod_ui_fb with the vendor repeat. The full-screen progress mapping is recovered and encoded (`oa_fs_apply`), but no renderer consumes it; rail button mapping and frame sequences remain open. |
| `setFullScreenAnimationProgress` has no recovered mapping | `SVGDialog::startAnimation` @0x10c5009 maps dialog modes 0x39..0x40 through the table at 0x153b80c to HAL types 1..8 and starts a 1000 ms controller; `onAnimationProgress` feeds `min(1,1+(p-1)^3)`; `destroy` forces 1.0. The HAL transforms one 4-vertex clip-space quad: type 1 scales the right vertices (keystone), 2/3 shift x, 4/5 shift y, 7/8 scale. `SVGDialog::create` tries the static mode table 57..64 in order and starts the first whose animation widget exists. Display v2 now warps an offscreen scene and ui_fb consumes it; the widget binding for our stand-in dialog is still a config selection. UI-ANIMATIONS. |
| The category rail animates its item positions | `MainLauncherMenuDialog` moves items synchronously; the five category buttons get `setMainlauncherHighlightId` in `init`, and `renderForeground` creates the highlight image at the dialog's `mainlauncher_highlight` rect. `DialogMainMenu.svg` button windows are `(6,y,160,160)`; the capture places the 210x210 highlight at `(focused_x-5, focused_y+10)`. Implemented: 11 frames at 30 ms played once per focus (the last frame is held; decodeNextFrame does not rearm), playhead reset on focus. The 0.3 s scale records on 536/537 are launcher tiles, not the rail. UI-ANIMATIONS. |
| 0x96 in the animation timer is a 150 ms frame delay | It is the message id; the recovered controller starts immediately and schedules later ticks after 10 ms. UI-ANIMATIONS. |
| Animation time is ordinary monotonic milliseconds with uint32 rollover | FROST_Time uses a 90,000,000-ms period and a 12,343 correction quantum with strict comparisons. ui.clock and ui.anim are tested offline. Absolute live vendor phase remains unverified. UI-ANIMATIONS. |
| Theme linear mode means every vendor transition is linear | Dialog progress is min(1, 1+(p-1)^3) over1000ms; list selection truncates a linear blend. Text slide has its own pause/rate (800ms,50px per1000ms); the category rail uses the recovered11-frame30ms APNG loop. UI-ANIMATIONS/RAIL-ASSETS; visible cadence remains unaccepted. |
| The text-slide repeat is a repeating timer | `SVGTextBox::onAnimationProgress` @0x10c8e48 arms one 2000 ms timer when progress > 0.99 (0x10c8ee8) in state 3 (`setTimer(target,2000,200)` → `CabotTimerStart(handle,2000)`); the next pass restarts at margin 0. mod_ui_fb re-arms only after that pass completes. Only the 10 ms framework sample repeats. UI-ANIMATIONS. |
| svg.bin has length-prefixed names and no vector/animation data | It is a typed binary BinSVG stream with NUL-terminated ids, vector primitives and animation records. Outer record lengths come from the index. The bounded reader walks the entire target pack. UI-ANIMATIONS/UI-ASSETS. |
| BinSVG hashes require guessed widget names | Exported svg_name_list resolves all 702 names/IDs; CRC32(name) matches every index entry. All 39 animation descriptors are named; ad-banner effects remain excluded. UI-ANIMATIONS. |
| WIDGET_STATE uses FA/UFA/FI/UFI array order | Internal order is UFA/FA/UFI/FI (0/1/2/3); category code remaps {1,0,3,2} into its FA/UFA/FI/UFI resource arrays. Active and focus are independent. UI-ANIMATIONS. |
| Kernel fbs are created only by Aurora | KER_OSD_DrvInit registers five framebuffers. Registration, node publication and presentation differ. OSD-KERNEL-INIT. |
| 131/132 acquire/commit a framebuffer | Palette set/get, 12-byte {start,count,32-bit pointer}. Do not repeat descriptor permutations. OSD-BUFFER-CONTRACT. |
| Dumb-buffer mmap failures or mode_valid=0 rule out DRM | Driver CREATE_DUMB allocates only 4096 bytes; actual Aurora OSD uses private GEM create and ADDFB2/SETPLANE. OSD-BUFFER-CONTRACT. |
| Hal_Video_DrmInit/_kms_init or FlushPlaneInfo commits the OSD | ID discovery/cache path, not explicit SETPLANE. Separate OSD Update_Enable commits. DRM-PLANE-CONTRACT. |
| display.pan=0 means omit FBIOPAN_DISPLAY | It disables rotation only; every present must commit. Fixed/tested offline; not deployed/accepted on panel. OSD-BUFFER-CONTRACT. |
| Pixel readback/present success/ready receipt proves scanout | None proves hardware is displaying that buffer. Cold ownership, enable/crop/alpha/resume acceptance stays open. RECOVERY/TODO. |
| Doubled framebuffer metadata guarantees doubled mapped storage | Initial front requests S; Sync advertises 2*align4096(S). OSD commit retrieves GEM-derived address/size. Keep metadata, crop and backing extent distinct. OSD-BUFFER-CONTRACT. |
| Successful MAU0 query explains old invisible output | It only shows primary memory selected at query time. Earlier failure cause remains unproved. OSD-MAU-SELECTION. |
| Missing alpha/show/resume calls must be added to mod_display | Normal-plane blend-enable does no register write; SetPar sets global alpha. PanDisplay handles first show/region enable, and registered kernel PM restores cached state. Validate the existing fbdev path first. OSD-KERNEL-INIT. |
| ndp_osd_restore_plane_mode_set restores all OSD planes | It conditionally replays logical plane0 only. It is not an all-plane resume API. OSD-KERNEL-INIT. |
| dp_order/stacking is the established visibility fix | Previous invocation reset the set; no cause established. Do not retry as a guess. DRM-PLANE-CONTRACT. |
| Watchdog requires cold NDAL STBC calls | That path reset the set. pcbconfig/wdtctl packet path was recovered and tested; no further takeover currently authorized. PANEL-TAKEOVER historical evidence plus RECOVERY. |
| Watchdog disabled means recovery guaranteed | Separate supervisor has fake-hardware tests; it cannot recover every kernel/hardware/supervisor failure. Real cold takeover unverified. RECOVERY. |
| PWM Open five words / Set three words / all return void | Open six words, Set four; Init/Open/Set/Terminate scalar returns verified in ARM instructions. Close no channel. PWM-CONTRACT-RECHECK/header. |
| PWM nonzero means brightness changed; sweep channels until it works | A nonzero shortcut may skip ioctl. Board constants exist; trace profile/driver and ownership first. Panel independent acceptance open. |
| Reusable HAL counts 121/643/160 imply missing APIs | Defined unique dynamic function names recount: 321 Hal_* in NDAL3, 80 NDAL_* in NDAL_EX. Counts are navigation only. PLAT/DEV/ICE implementations stay inside Aurora. |
| TV uses musl / compiler glibc <2.34 guarantees loadability | TV is glibc2.23. Check actual required versions/closure, then preflight. Musl target is stub/sanity only. ARCHITECTURE/RUNTIME-CHECK. |
| RTLD_LAZY / loader exit0 means all imports work | Missing V4L2 imports were reported despite exit0. --check parses diagnostics; rebuilt closure passes. RUNTIME-CHECK. |
| IR key map recovered means UART protocol solved | NEC/RC/ICE/DFB/DIAL differ. RC field, repeats/releases and integration remain unverified; reading ttyS2 consumes stock input. IR-KEYMAP/TODO-AUDIT. |
| Standalone dialserver means no Aurora needed for TV services | Transport runs independently; execution/state still use vendor engine. DIAL/WS/DLNA replacement remains work. |
| mem/WoL test proves native standby lifecycle | Raw suspend/wake only. Host service/CLI coordination is now tested offline; device/wake/hardware acceptance remains open. POWER-STANDBY-CONTRACT. |
| idtvSuspend/Resume are optional empty middleware hooks | They own wake-network/PHY policy, audio/tuner/VBI, UART synchronization and device restoration. POWER-STANDBY-CONTRACT. |
| MCPU_MonitorTask_Reset disables the hardware watchdog; Uart_SuspendSend sends an MCU packet | The first changes mutex-protected vendor monitor state; the UART send pair waits/signals a sender semaphore. Neither is a guessed MCU packet API. POWER-STANDBY-CONTRACT. |
| Ethernet 0x89f0 opcode 1 immediately powers down the link | It stores next-suspend policy. Value 0 keeps PHY powered; value 1 requests PHY shutdown during driver PM. Other opcodes can write hardware directly. POWER-STANDBY-CONTRACT. |
| Native RAM entry explicitly keeps the wired PHY powered | The power service previously relied on existing driver state. It now writes the keep-PHY policy for an up eth0 before RAM entry. Host and ARM/qemu cover ordering and rollback. Live wake with this change is pending. POWER-STANDBY-CONTRACT. |
| HAL call did not crash, therefore audio/source/platform works | Audible output/routing/ownership and omitted routing operations remain open. TODO-AUDIT and current modules. |
| AD82586C symbols/config references identify this TV's main amp | Verified live descriptor/object/vtable selects one ESMT AD82587_D (id1). AD82586C is another supported driver; subwoofer helper names are not main amp selection. AUDIO-ROUTING. |
| Decoder main volume, speaker gain and amp volume are interchangeable | Separate controls/scales: decoder opcode33, per-speaker EasySet items42/45/4f/4a, amp I2C register3. Registered speaker0 does not prove native audible/mute parity. AUDIO-ROUTING. |
| AD82587 mute is another normal SoC GPIO; vendor address68 is seven-bit | Mute resolves to physical208/STBC8, reset to normal GPIO114. I2C bus3 uses seven-bit34 (vendor eight-bit68). Fixed register read passed; no MCU/reset/write acceptance. AUDIO-BOARD. |
| Both READ flags in vendor I2C messages prove a malformed transaction | Target PreInit adapter takes the first buffer as subaddress and second flag as direction. Both messages completed on real hardware. Generic adapter assumptions do not describe this custom path. AUDIO-BOARD. |
| Hal_Iic_Read success proves all data transferred | NDAL only checks negative return; disabled bus can return0. New fixed probe requires count2 and returned1b/05/05 on the actual amp. AUDIO-BOARD. |
| UI volume is a percentage to write directly to amp register03 | The traced path selects speaker gain through101-entry AQ DSP tables. New decoder matches all101 live entries; amplifier and decoder-main-volume controls are separate. Complete policy/integration remains open. AUDIO-VOLUME. |
| PLAT_AOUT_SetMainVolume success means volume was applied | ARM instructions only range-check r1<=100; no device write. Use the recovered speaker-gain path, not this misleadingly named wrapper. AUDIO-VOLUME. |
| Correct scalar audio ABI means return0 proves a gain/table command succeeded | Message-backed Hal_Audio_Send returns0 even after sendmsg failure. Kernel receiver failure does not reach that wrapper. Preserve explicit transport/completion/lifetime checks. AUDIO-GAIN-TRANSPORT. |
| ALSA speaker gain readback certifies DSP application | Setter caches the request before lower calls and returns0 regardless; getter reads that cache. Real-TV metadata/value query passed, but audible/DSP acceptance remains open. AUDIO-GAIN-TRANSPORT. |
| Fresh-process ALSA hw:0 lookup failure means no speaker control exists | Vendor ALSA requires ALSA_CONFIG_PATH=/vendor/etc/alsa.conf, set by run.sh. The unchanged diagnostic then returned one integer control, range0..100/value0. --check does not validate resource configuration. AUDIO-GAIN-TRANSPORT. |
| Mixer table pointer must remain valid indefinitely, or full send means operation success | Target netlink invokes the callback synchronously; the receiver copies the table before return. Callback results are discarded. Retain through the syscall; dispatch is not an operation/DSP/audio ACK. AUDIO-NETLINK. |
| Any fresh netlink port can receive a mixer reply; HAL socket can be duplicated freely | Reply helper requires a real process id matching the bound port; HAL same-pid binding can conflict. Native integration needs coordinated ownership. Fresh-process GetOPUGain passed. AUDIO-NETLINK. |
| _cmd_capability_p or GermBeacon is a harmless query | The first sets bypass capability; the second loads/reloads command text. Neither was executed as a query. AUDIO-NETLINK. |
| Hal_Audio_Ctrl/Protect/Mixer/Proxy have void returns; audio should repeat init | Instructions show scalar returns. Shared vendor_audio.h and single plat prelude ownership are implemented/tested offline; routing/partial-init restart remain open. CEC-AUDIO-CONTRACT. |
| TV sends Initiate ARC C0 to the amplifier | Audio System is ARC receiver and sends C0/C5; TV is ARC transmitter and sends C1/C2/C3/C4. Old CEC-SPEC direction/conformance claims corrected against 1.4. CEC-AUDIO-CONTRACT. |
| CEC audio volume 127 is maximum volume | 127 means unknown, 101..126 reserved, 0..100 percent. cec.audio stores Report Audio Status as external UI state and mod_audio refuses local volume and mute while System Audio Mode is on. CEC-AUDIO-CONTRACT, OWNER-WORKER. |
| A source going to sleep sends Standby, so the TV must suspend | 2026-11-12 stock observation: Deck sleep left the TV on and switched it to a tuner input; resume switched to HDMI1. Instruction check of `handleCECMessage` @ `0x0102fce0`: 0x82 calls `selectSource`; 0x9D returns unless the TV is in the standby transition and does **not** clear the active source, so the sleep fallback is the external-interface disconnect policy, not 0x9D. Not Standby (0x36). SOURCE-LOSS-FALLBACK, CEC-LIVE, CEC-SPEC-VS-AURORA. |
| HDMI source loss always returns to the tuner | SOURCE-LOSS-FALLBACK: `InputManager::handleExternalSourceDisconnected` @ `0xfb1fbc` compares the disconnected source's video group with `this+0x68` and gates on `this[0x88]`. It selects the saved tuner service `this+0x90` via `requestSelectServiceForDisplay` @ `0xfb19f0`, or the previous external source `this+0x94` via `requestSelectExtSource` @ `0xfb1c50`. A matching group with `this[0x88] != 0` only clears the flag. Do not substitute an always-switch shortcut. |
| The TunerManager display-select mute/decoder/hide/show body is only partly known | Corrected 2026-11-16: the full `requestServiceSelectForDisplayInternal` @ `0xf771e0` contract is recovered (empty-list/standby/handle gates; result-0-or-4 pre-mute gate with the cached-result/country split; ordered `muteOn`/`headphoneMuteOn`/`muteScartOut(true)`/`enableSPDIFOut(0)`/`selectVideoDecoder(0)`/`hideVideo(0)`/`subtitlesOff(true)`/`setTeletextFont(-1)`; post-select `requestServiceSelectInternal` + second select; standby/authorization/dual-view/subtitle-gated unmute and `showVideo`). `common/tuner_select.c` + `check-tuner-select` model it with injected effects. 2026-11-16: a pure replacement EASI effect-state backend `common/easi_effects.c` now consumes that model, emits the 17 effects in firmware order and tracks mute/headphone/scart/SPDIF/decoder/hide/subtitles/teletext state; it is wired into `mod_source` as `OA_SVC_TUNER_SELECT` behind default-off `source.tuner_select_effects` (`check-easi-effects` and the fake-service `source_path` test pass, TV `mod_source.so` builds). The vendor EASI methods need live C++ objects and cannot be called from a replacement process; 2026-11-16: `common/easi_sink.c` is a real consumer of those emitted effects
behind default-off `source.tuner_select_sink`; it maps MUTE_ON/OFF to the
HAL-backed `OA_SVC_AUDIO.set_mute` (a real speaker-mute effect) and counts
every other effect as unsupported instead of faking success (`check-easi-sink`
and the fake-service `source_path` test pass, TV `mod_source.so` builds). The
vendor EASI methods still need live C++ objects; the mute mapping is a
replacement policy, not a proved firmware path, and mod_audio's CEC System
Audio policy conflicts if both are enabled. 2026-11-16: `common/video_mute.c` adds a real video hide/show backend from the
firmware `plat_drm_set_mute` @ `0x92cec8` chain: `Hal_Video_Get_DrmDeviceId`,
`VideoPath_to_PlaneType`, `Get_DrmPlaneInfo` and `Hal_Video_Drm_Set_Mute` ( DRM
ioctl `0xc00c6455`, path 0 for main video). `common/video_mute_vendor.c` binds
the four libNDAL3 symbols on ARM; `mod_source` publishes `OA_SVC_VIDEO_MUTE`
behind default-off `source.video_mute` and the sink applies HIDE/SHOW through
it (`check-video-mute`, fake-service `source_path`, full suite rc=0, TV
`mod_source.so` builds). This is a real DRM ioctl, not visual/scanout proof.
2026-11-16: `common/effect_worker.c` moves the mute and DRM mute calls off the
loop (bounded FIFO, loop-side service resolution, queued-not-applied status,
collected completions; `check-effect-worker` and fake-service `source_path`
pass, TV `mod_source.so` builds). The copied set_mute pointer and worker
lifecycle: 2026-11-16 `check-tuner-select-ipc` drives the real host with the
fake module and proves queued/completed effects, the DRM mute trace and clean
reload/stop/unload (host evidence, not TV). Decoder-select is not a HAL effect:
`EASIControlTask::selectVideoDecoder` @ `0x98d37c` only validates and stores a
value at `this+0x364`; do not invent a decoder backend from it. Decoder/scart/SPDIF/
headphone/teletext/subtitles still have no real backend;
2026-11-16: with owner authorization, the recorded on-TV window was executed.
The staged core started with DRM init and all gates enabled, but the first
`tuner-select-display 1` queued the four real effects and the core SIGSEGVed
(`[COREDUMP] SIGNR:11`) before any completion was collected; the last log line
was `mute -> 1`. There is no core/fault address. Root cause found offline the
same day: `Hal_Video_Get_DrmPlaneInfo` writes 48 bytes (documented in
DRM-PLANE-CONTRACT-2026-10-31, missed by the initial docs-first search), while
`common/video_mute.c` passed a 16-byte buffer; the 32-byte worker-stack
overwrite on `hide_video` explains the crash. Fixed by a 16-word buffer with a
static assert, plane-index validation, int-returning HAL wrapper, and a raw
`audio.effect` setter so the worker makes no host API calls. Host/qemu suites
pass and ARM modules build. A second authorized on-TV run with the fixed
artifacts completed all four queued effects (4 completed, 0 failed; two real
DRM plane-mute ioctls accepted; no coredump) and the core stayed alive, so the
SIGSEGV regression is CLOSED. Audible/visible parity is still not claimed; the
other 12 effects were only traced. Stock was restored by `reboot -f` and
verified both times (final appmgr 1571, Aurora 1777, no staging/helper,
unchanged /conf); logs in `/buffer/oa-tv-accept2-20261116`.
SOURCE-LOSS-FALLBACK. |
| A valid-var fb model exercises the cold OSD repair path | QEMU-TV-SIM 2026-11-16: with opt-in `OA_FAKE_FB_ZERO_VAR=1`, `fake_fb_preload.c` starts fb1 unconfigured and applies `FBIOPUT_VSCREENINFO`; `qemu-cold-display-check.sh` runs the real ARM `mod_display` with `display.cold_init=1` and asserts the shipped 1920x1080/2-frame template repair plus region/pan. The default valid-var snapshot check still passes. Ioctl-boundary simulation only; no cold boot or scanout proof. QEMU-TV-SIM. |
| A permissive qemu ioctl log proves IIC/SPI bus transactions | QEMU-TV-SIM 2026-11-16: with opt-in `OA_TV_IO_STATE`, `fake_tv_io.c` decodes the recovered `0x707` `i2c_rdwr` payload (addr/flags/len/buf) and the SPI `0x8018531e` `{offset,size,buf}` request. `qemu-iic-spi-state-check.sh` runs the real libNDAL3 `Hal_Iic_*` and the project SPI transport under qemu and asserts addr 0x34 read data `0xa5..`, offset 16 size 4 data `0x10,0x11`, and matching probe output. This is an ioctl-field model, not an I2C/SPI controller, chip register or electrical bus proof. QEMU-TV-SIM. |
| A permissive qemu ioctl log proves PWM/GPIO register effects | QEMU-TV-SIM 2026-11-16: `tests/fake_tv_io.c` gained an opt-in `OA_TV_IO_STATE` state file (default remains permissive logging). `tools/qemu-panel-state-check.sh` runs the real ARM platform/panel under qemu and asserts pin levels 110=1/111=0, PWM channel 0, 30000 Hz and duty 1000 → 499 (50% via the recovered curve) → 1000 plus power/PWM/backlight order. It decodes ioctl fields only; no kernel register, panel timing or brightness claim. QEMU-TV-SIM. |
| Pre-stock hook SSH is reliable enough to coordinate a long CEC test | Boot 6's pre-stock eth0/DHCP failed (`Network is down`), the armed raw-RX monitor waited with no `/tmp/cec-go` trigger, and the TV required USB recovery. The monitor sent nothing. Use a short fixed capture window with unconditional stock fallthrough; never gate a pre-stock test on SSH. CEC-FIRST-OPENER. |
| Normal CEC frames use MCU UART / ttyS2 | Private V4L2 controls feed ntkdriver_nondovi CEC. MCU enable/wake/authority is separate; UART reads would steal input. CEC-TRANSPORT-CONTRACT. |
| NDAL Process_Command success proves a message was accepted | It returns ioctl success but drops a separate driver-result byte. Driver filtering also rejects some spec-valid frames while upper layers process them anyway. CEC-TRANSPORT-CONTRACT. |
| Bug-for-bug parity requires copying CEC spec violations | Owner explicitly requires spec compliance first. Directed OSD-name and broadcast System Audio Mode regressions override the vendor filter. The injected cec.audio route follows 1.3a System Audio and 1.4 ARC; native bus acceptance remains open. CEC-LIVE, OWNER-WORKER. |
| Missing /dev/ntkcec means no native character device is registered | Live /proc/devices lists major 229; temporary node open failed with EPERM under the stock exclusive owner. No independent raw initialization has been accepted. CEC-LIVE. |
| Steam Deck is at LA8 because vendor cache slot 8 contains its name | The cache loop printed the array slot index, not a proved wire logical address. On 2026-11-12 raw first-opener TX to LA8 NACKed while LA4 and broadcast ACKed; LA4 accepted a TV announcement, poll and 83/46/8f but sent no reply. Device identity and fresh replies remain unproven. CEC-FIRST-OPENER, CEC-LIVE. |
| CEC operands only need 14 bytes of receive storage | VPL receive copies 16 bytes even on failure paths. Tested raw/VPL marshalling requires 16-byte storage and explicit status/metadata validation. CEC-TRANSPORT-CONTRACT. |
| NDAL CEC Init / Init(NULL) implements safe module reload | Kernel close stores fd 0 and passes a null close argument; open treats fd != -1 as already open. Native hardware ownership/lifetime must be recovered separately. CEC-TRANSPORT-CONTRACT. |
| vu_ioctl/vu_open are ordinary Linux system calls | They are PreInit's kernel emulation API. The same driver also registers a real Linux cdev; the new raw backend uses independent native fds. Offline authority and workers are in OWNER-WORKER. Hardware open remains unaccepted. CEC-OWNERSHIP. |
| Host exit can dlclose after one ignored quiescence failure | oa_host_run retries stop/unload after completion posts, module timers and module watches. A remaining module with no such path returns an error and stays loaded. SHUTDOWN. A failed CEC close does not post, so that wait is intentional. OWNER-WORKER. |
| Failed CEC hardware close can be followed by discarding the fd/session | The raw backend and owning worker retain fd and state. Each quiesce generation retries close once. The worker does not exit or call on_settle while close fails. Only a successful hardware close, or the client's final OS close for audio, consumes the fd. CEC-OWNERSHIP, OWNER-WORKER. |
| One yielding quiesce is enough for an idle owner reload | A yield loop can return before the worker is scheduled, leaving cleanup_pending and blocking later suspend. Quiesce no longer waits 500 ms (see the corrected row above); an open CEC session still returns immediately, so a failed close does not stall shutdown's poll. OWNER-WORKER lifecycle follow-up. |
| Flattened language inventory contains proven IDs/Dutch slot | 56,715 text lines are an inventory; original IDs/grouping/alignment not recovered. UI content work remains. |
| Text-slide margin returns to zero at/after the duration | Forward direction ends at **distance**; `margin = (int)(distance×frac)` with `frac` clamped only above. Only the reverse flag (`distance − margin`) ends at zero. Re-read of instructions at 0xef0264, 2026-11-01; helper constants pause 800 ms, divisor 50, ×1000 confirmed from 0xeefc54/0xeefc8c/0xef0260. Implemented as `oa_anim_slide_duration`/`oa_anim_slide_margin` (`ui.anim` v2), host/ASan-UBSan/ARM-qemu tested. UI-ANIMATIONS. |
| Load average ~15 means the TV is struggling or something is leaking | Measured 2026-11-01: `runnable 1/496`, `CPU 97.6% idle`, and `D total = 15` — all of them vendor **kernel threads** (`ppid=2`): `_NerveMTask_`, `TCON_ARM_TASK`, `PLAT_WDT`, `DRV_DBG_UART`, `DRV_TVADC`, `MHL_MID_EvtThre`, `DRV_VD`, `_VPL_SRC_KADC`, `SRC_ModeTask`, `SRC_MonitorTask`, `VPL_SCLR_CTRL_M`, `DRV_VBI`, `PQ_MPFW_TASK`, `PQ_SHELL_DBG_TA`, `KER_CI_Timer_Ta`, all in `msleep`. This 4.9 vendor kernel maps `msleep()` to `schedule_timeout_uninterruptible`, so every sleeping driver thread counts as load permanently. Aurora's 239 threads were 0 in D; none were ours. Flat 13-15 all session incl. fresh boots. Not a health signal on this set — judge by runnable count, CPU idle and UI/ssh response. |

| The vendor nvtvideosink will present an intro clip under takeover because gst-launch + OMX decode works | Under takeover the sink wedges inside NDAL3 DRM init (single thread, unix-socket read at `NDAL3.0 Open DRM:[/dev/dri/card0]`); it only reaches PLAYING with stock Aurora alive. CPU-present takeover blocks identically, so it is not DRM-master ownership. libgstlibav registers zero `avdec_*` elements (demuxers only), so no software-decoder fallback exists in GStreamer. `wp_intro` therefore ships watchdog-bound (25 s kill -> still repaint); visibility needs Aurora's NDAL3/appmgr registration replicated or an appsink-helper probe. WP-INTRO-VIDEO. |

## What is established

- Root boot/access and privacy maintenance survived the tested recovery boot;
  internet consent must remain 1. Standby still closes services.
- ABI 2 worker ownership/descriptor checks, registry regressions and state-aware
  reload have host/sanitizer/ARM evidence. Suspended reload defers hardware start;
  restore failures reject/clean the candidate. Required-service/lookup dependencies
  now order lifecycle transitions and errors reach CLI. An internal sleep-cycle
  engine adds final entry/ledger restoration and nine fake-entry regression groups;
  seven wrapped-power groups also cover service/CLI and notification integration.
  Native device/wake/hardware acceptance and binary rollback remain open.
- Full-table status memory corruption was reproduced with ASan and fixed through
  bounded reply formatting. Full list/status socket replies pass host/sanitizer/
  ARM-qemu tests. Unix transport now has bounded nonblocking queues and five
  backpressure/partial-write/disconnect/input/cleanup regression groups on those
  targets; console stdout remains synchronous and is separate open work.
- Rebuilt core and eleven matching modules passed read-only preflight on real
  hardware from /tmp. The persistent installation remains ABI 1.
- Vendor OSD allocation and commit are recoverable from offline firmware; current
  evidence now replaces blind draw/allocation/stacking probes.

VENDOR-INVENTORY-2026-11-07: 389 ELF files in the extracted `/vendor` tree
plus 72 outside it (461 total, 15 platform kernel modules; 41 .ko total) were hashed and dumped read-only (SONAME/NEEDED, sections, symbol tables,
dynamic symbols, strings); Ghidra inventories cover aurora and 15 library/
kernel projects. The GPIO function-name table has **208 entries, IDs 0..207**
(`au8GPIOFuncName` 0x175f350; `astPwmBasePin` 0x175f320). The live GPIO probe's
printed `id`/`pin` labels were swapped: the ioctl word 0 is the pin, word 1 the
function id, and `DEV_GPIO_GetDescription` returns `entry+8`, so descriptor[1]
is the pin used by `DEV_PANEL_*`. VPLTIO recovered 45/45 call-site immediates
(39 unique) and `Hal_Audio_Ctrl` 58 immediate call sites (37 unique opcodes). Report:
VENDOR-INVENTORY-2026-11-07; raw data under
artifacts/analysis/vendor-inventory-2026-11-07/. An independent NDAL/kernel
pass adds 132 NDAL3 + 36 NDAL_EX distinct ioctl immediates and module
init/exit details; 9 of the 16 platform modules still lack a Ghidra project but now have objdump/relocation inventories (grok-findings-2) covering codec/tuner/demod/TSD/PQ/PreTcon/PCI/kteec/HDMI.

APP-MANAGER-KEYBOARD-2026-11-07: `libappmgr.so` is unstripped (MD5
413930d9366b4f8e76e5ebc2db246a72, BuildID fd36d8414541b839f57ab5ab732ba4054897f707;
2,476 symbols, 693 exports). `keyboard_layout` at 0x52f50 is 0x180c bytes:
a 0x3c-byte header (US English, 119 keys) followed by 127 slots × 0x30 bytes.
Each entry has a Linux keycode, modifier flags and up to two 12-byte subrecords
{codepoint, codepoint, label}; `KBL_findCode` selects by modifier flags and
`KBL_mapExtKeycode` scans by keycode. The full table is
`keyboard-layout-us.tsv` (119 populated keys, including DirectFB nav/F-key
codes). HID/IR path: `HID_CommandIrInput` 0x30f74, `COM_SendKey` 0x3678c,
`HID_NamKeyToDfbKey` 0x32c14 (field copy, not a table lookup),
`HID_DfbKeyToNamKey` 0x32b98, `HID_HandleWindowEvent` 0x313c0 and
`MGR_SendCommand` 0x2a550. Static only; `HID_LoadKeycodeExtMap` reads `NVT_KEYCODE_EXT_MAP`
(default `/mtd_apexe/board/data/nvt.keycode.ini`) through Jsoncpp, but the
runtime `.ini`/full schema is not in the rootfs. The shipped app configs show
the stock appmgr uses `nvt.app.debug.ini` (dial/Netflix/Amazon/YouTube
disabled, `run_aurora.sh` as idtv), while retail `nvt.app.ini` enables them;
hotkeys f1=idtv/f2=netflix/f3=demo1 and YouTube repeat 19000us x4 are recorded
in APP-MANAGER-CONFIG.

COLD-DISPLAY-REPAIR-2026-11-07: `ntkdriver_nondovi.ko` `gstOSDfbOps` at
0x75494 carries `fb_check_var` -> `_ker_osd_fb_CheckVar` (0x754a8) and
`fb_set_par` -> `_ker_osd_fb_SetPar` (0x754ac); `FBIOPUT_VSCREENINFO` therefore
runs the vendor SetPar path. `mod_display` adds opt-in `display.cold_init=1`:
if fb1 has no valid xres/yres/32bpp/line_length, it writes the shipped
1920x1080/2-frame/32bpp BGRA template, re-reads var/fix, then uses the normal
region + FBIOPAN_DISPLAY path. Both bundles set it; a valid var is untouched.
`check-display` covers zero-var repair, region-before-pan and first buffer 0;
skipping the repair fails the test. This is offline mode-request evidence, not
cold boot/visible scanout acceptance.

APP-MANAGER-ENTRY-2026-11-07: `tools/boot/run-aurora.sh` is the intended
appmgr idtv entry. It resolves the bundle, verifies `manifest.sha256` when
present, clears stale heartbeat/ready/socket files and execs `oa-supervise`
with `--wdt /buffer/wdtctl` and the stock fallback, or execs stock if the
bundle is missing/bad. `OA_DRYRUN=1` prints the plan without execution.
`tests/appmgr_entry.sh` covers dry-run, missing bundle, complete supervisor
argv and manifest failure (all pass). The wrapper is bundled (and in the
manifest) but NOT installed; appmgr launch/suspend/resume and persistent boot
integration remain unauthorized/untested.

NATIVE-UI-2026-11-07: `mod_ui_omarchy` is a functional native shell over
ui.engine: Home grid (Sources/Apps/Settings/About) with 2D focus and accent
frame; Sources rows use the recovered source types and `source.select_type`;
Apps reads `launcher.db` via `read_parent(0)`/count/get, filters deleted/
out-of-sync rows and de-duplicates names (the earlier `read_all` exposed 54
hidden rows; the live TV showed 19 apps); Settings reads
`m_current_source`/`m_cec_enabled` and toggles CEC; About; live HH:MM clock;
optional EF41 text. No vendor skin assets, portal, telemetry or advertising.
`check-ui-skin` covers home tile/focus moves and all four sub-screens; the
72-byte state handoff is unchanged and `check-ui-omarchy-quiesce` passes. The
module is in the 32-module bundle but not autoloaded. Apps Select emits
OA_ACTION_SELECT (index + name), Sources Select emits OA_ACTION_SOURCE only
after `select_type` succeeds, Exit emits OA_ACTION_BACK, and the app list
reloads on launcher.db change/removal. There is no in-process app launcher;
the action event is the seam. The live TV emitted
`action kind=0 index=1 name=Prime Video`. Actual process launch, hardware input
and scanout remain open.

TAKEOVER-ACCEPT-2026-11-07: the 32-module real-platform bundle ran under
`oa-supervise` with all modules started and a visible vendor portal at
1280x720; `ui_omarchy` loaded/selected and painted the native home/apps/
settings screens. `reload-suite` changed the core PID 10483->11346 while the
supervisor stayed 10480. Process-only `restore` brought stock back but left the
**optical-S/PDIF soundbar silent**; stock Aurora restart did not recover it,
`reboot -f` did (owner confirmed optical audio back; appmgr 1577/aurora 1769,
fb1 1920x2160). TV internal speakers are intentionally muted; this is not
amp/speaker acceptance. A future takeover needs an optical/SPDIF restore step
or a reboot. Post-restore OSD also stayed at 1280x720 until reboot.

AUDIO-COLD-SPDIF-2026-12-17: cold-boot audio silence was three replacement
bugs, not a missing hardware step. (1) `speaker_volume_apply`'s
`spk_out==0` guard blocked speaker 0 (connected output unit 0;
unconnected is >=3) so EasySet main 0x42 never applied cold — ALSA
`speaker out gain` stayed 0 while Hal returned 0 in helpers is a
separate session trap (in-core calls work). (2) The dec0 EasySelect tab
was truncated to {1 "dec0 open"}; the vendor tab @0x1772acc also has
{2 "dec0 start"} (stride 0x2c), without which dec0 readback stays
"dec0 open" at cold even though TV-speaker audio (hdmirx→adc path)
sounds. (3) State-only SpeakerConnect left every ALSA output
`Main disconnect`; coldfull now applies verified direct ALSA connect
writes, and sound-output routing mirrors
`ICE_SoundControlSetSoundOutputMode` @0x78e664 (TV mute KItem 0x43,
speaker-3 gain EasySet 0x4a/unmute 0x4b, datatype EasySelect 0x1b,
SPDIF_OUT GPIO146 altmode via ntgpio description). DB enum =
ICE enum passed straight through (0 TV, 1 SPDIF, 2 ARC, 3 HP,
4 LINEOUT); Settings row + iface v3 persist/apply it. Owner-verified
at cold: SPDIF → soundbar only, TV → TV only. Traps: never zero
`netflix ease`[4] via ALSA (kills audio, restore does not stick,
reboot resets); direct ALSA dec0-start returns -1 before open/once
started. ARC port enable and DD datatype selection remain unmodelled.

CEC-COLD-BOOT-2026-12-17: cold-boot CEC sequence is rc.local
(load-bearing: UBIFS mounts + PreInit insmod inside
nvt_bootlogo.sh) → hook replaces aurora (KER_CEC lock free,
first-opener proven 2026-11-12) → mod_cec raw acquire. Vendor
ICE_CECInit opens CEC only when an HDMI ident is asserted
(ice_cec_OpenModule @0x806ebc); ours opens unconditionally when
enabled. Missing piece added: broadcast <Report Physical Address>
announcement queued on acquire success (host fake-TX asserted).
Coldfull now enables cec.enable + active_source/identity/
power_status/standby/rcp; inactive_fallback stays off pending the
tuner marriage. rc.local is retained deliberately — neutralizing
nvt_bootlogo.sh would skip the PreInit insmod and break CEC/GPIO
registration; its logo flash is cosmetic and not interceptable
from the hook position. Staged to bundles only (owner: no takeover
this round); live wire proof (peer 0x84 reply, LA claim, CEC wake)
still needs a permitted cold boot.

BOOTSPLASH-FIRMWARE-2026-12-19 (supersedes the "logo flash is
cosmetic" clause above): the firmware bootlogo never displays on
this set. rc.local -> nvt_bootlogo.sh -> PreInit.ko + bootlogo;
bootlogo's ParseArgs_from_dts reads a kernel-held args string via
/dev/ntklogo ioctl 0x4001b410 and ignores real argv (DTS success
skips argv; DTS failure falls back to the same wrong defaults).
The kernel string carries `-s 1048576` but mtd15 "logo" is
1572864 bytes, so the JPEG parse always fails (live-verified,
stock args identical). Native cover is oa-splash (private GEM
0xc0106440 flags 0x40000 -> MAP_DUMB -> ADDFB2 -> plane_enable ->
SETPLANE plane 60/CRTC 26; SETPLANE returns ENOSPC pre-core yet
commits visually). Plane 60 = main from NDAL type-indexed records
(oa-planeprobe). Hook waiter on /tmp/ntkdriver_completed, takeover
skips mute/sweep for it, ui_omarchy stops it at first paint;
self-bound 50s, /conf/no_splash disables. Boot #10: splash
6.35-17.36s monotonic, gate cleared. Report:
BOOTSPLASH-FIRMWARE-2026-12-19.

SUSPEND-RESUME-2026-12-17: sleep-cycle quiescence audit. All 28
coldfull modules now have suspend/resume hooks (gate refused
without them). Real resume work: display (layer reopen + scene
recommit + EGL restart), panel (PWM reapply), audio/audio_amp/
audio_mixer (owner/broker teardown+recreate), cec (release/
reacquire), plat (cold panel reapply when plat.drm_init=1),
source (slot dropped + frontend rehandshake forced + full
connect re-run — fixes the observed post-wake VIU-stuck/garbage
until `reload source`). Power button (stock): IR/keypad while on
→ ICE_HardwareStandby → PLAT_SYS_PowerOffNow = panel off, unmount,
sync, reboot(POWER_OFF); the STBC MCU owns wake (IR/keypad/CEC/
LAN/RTC) and cold-boots the SoC, aurora reads GetPowerOnEvent.
Set keypad is MCU-wired (ADC) in all states. Ours: remote Power
(id 12, previously unhandled) + CEC 0x36 → RAM suspend instead —
deliberate divergence, documented in SUSPEND-RESUME. Wake sources: WoL proven on-TV (also in cold mode); RTC via
NDAL_VideoExt_STBC_SetMcuWakeUpTime available; CEC wake is
MCU-hardware: DRV_STBC_CecAutoOn (IPC 0xa6) via V4L2 ext ctrl
0xf170f21 on /dev/video24 (2-control framing; video10 is MFC and
EINVALs) — no Linux IRQ-wake path exists (no enable_irq_wake
import, no kcec wakeup attr). Live (2026-12-17): the arm fails with
IPC `-2` on every transport while channel-1 STBC GPIO queries work,
and no vendor userspace sender for the control exists; Deck-power
wake from RAM suspend verified not working (MCU-poweroff mechanism).
Deck suspend → TV RAM suspend via directed 0x36 is verified (PA
learned from 0x84/0x82/0x9d authorizes Standby for the displayed
HDMI input). IR-power wake from Linux mem suspend untested
(stock routes it via MCU/STBC). Watchdog behavior over long
suspends still open.

UI-PERF-2026-12-17 (owner report): the default theme (last-horizon)
felt dramatically slower than other themes for keypresses and
source switching. Root cause is the intro clip, unique to
last-horizon (wp0intro.h264; other themes have no intro asset):
fade_detect restarted the intro on *every* switch back to
last-horizon, and intro_tick repainted the full UI every 66 ms for
the whole clip (4.2 s normally; up to the 25 s watchdog when the
player wedges in NDAL DRM init, probed on-TV) — saturating the host
loop ahead of key handling. Wallpaper costs are identical across
themes (1080p unscaled blits, headers verified). Fixes: no intro
replay on theme/wallpaper switch (boot intro in boot_finish only,
switching away stops a running intro), and intro_tick paints only
inside the fade-in window (last 40%) and never while an external
source is showing. check-ui-skin passes; live responsiveness
re-test needs a permitted native boot.

## What is still unknown

Cold scanout and resume ownership; complete IR behavior; independent panel/audio/
source/power/settings/services parity; remaining broadcast/CEC/apps/PQ/network
features; complete interactive UI and native OmarchyTV. See TODO for individual
acceptance tasks, not the “next experiment” paragraphs in historical reports.

SUBLAUNCHER-MENU-TREE 2026-11-16, corrected 2026-11-17: the previously open
horizontal row-origin fields are consumed by `SVGListBoxBase::getRowPosition`
@0x010bbaa8, not by an unknown transform. Its three branches and the exact
arithmetic using +0x204/+0x208/+0x210, +0x20c and +0x1f4..+0x200 were
re-decompiled and checked against ARM instructions; evidence is in
`artifacts/analysis/ui-row-origin-2026-11-16/`. In the `+0xe8 == 0` branch the
horizontal origin cancels (`-0x204` then `+p1.x`), so `p2.x` is
`(rect_x1-rect_x0) - 0x208`; the row step is y-only. The first model added the
row step there and the corrected test now rejects that (old expression exits
134). `calculateHeight` @0x010bb7ec is the writer of +0x1f4/+0x1fc/+0x200/+0x20c;
+0x1f8/+0x204/+0x208/+0x210 have no writer in this build outside constructor
zeroing. `common/row_position.c` models all three branches with an injected
query and `check-row-position` passes; it stays unwired, and no stock-UI parity
is claimed.

## Useful provenance

- Raw OSD evidence: artifacts/analysis/osd-2026-10-31; supplied function names,
  hashes and instruction addresses are in the corresponding current reports.
- Runtime evidence: artifacts/analysis/runtime-check-2026-10-31.
- Firmware/assets/recovery identities: artifacts/README.md.
- The original chronology is preserved under artifacts/archive. Its confident
  prose and old checkmarks do not override this correction map.
