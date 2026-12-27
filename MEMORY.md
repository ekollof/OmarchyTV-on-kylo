# Current project state — last verified 2026-12-22

2026-12-22 late-final: full session deployed to TV (manifest
clean; all modules/tools at HEAD builds, plat/display
file-replaced only — rename/guard-only changes take effect at
next cold boot, no hot reload). Session summary: HDMI2 pink
cast fixed (SDR common tail), acquisition churn + BACK-fight
fixed (pulse order, HPD priming, relatch narrowing, acquire
hold, HDR extra-info path0), stock sleep timer implemented,
WoL entry order made firmware-proper (one clean cycle
verified; STBC desync still open), tuner DVB-C + satellite
AV2018 + RSSI + path-3 resolver implemented. Remaining known
gaps: STBC post-wake stall root cause, DVB-C/S RF lock
acceptance (no feeds on bench), DisplayInfo scaled-lum/
softpix packing (verified-working approximation, poison risk),
DTMB/ISDB-T starts ENOTSUP, synthetic scan model.

2026-12-22 late: tuner DVB-C/RSSI/path-3 completed from firmware
(`mod_tuner 083636c0…` deployed by reload, bw bringup rc=0):
covertDVBCModulation2HalDemod resolver, DVB-C start (MXL661
cable tail + HAL_Demod_Set case 3, stock StartTune cable
params), MxL601 RSSI register sequence. No RF lock test (no
cable/FTA feed on bench); scan model still synthetic. Satellite
added same day (`mod_tuner b834589c…`): AV2018 init/program
ported from firmware (slave probe 0xc4/0xc6, PLL divider +
IF gain table), hal_start QPSK branch with UnicableIF support;
DTMB/ISDB-T starts remain ENOTSUP, no dish feed to verify lock.
Details: TUNER-VENDOR-CHANNEL addenda 2026-12-22.

2026-12-22 late: WoL/suspend entry sequence made firmware-proper
(`mod_power b05b8a8e…`, `mod_tuner e09b78fb…`,
`mod_audio_amp 989c9d6b…`; deployed by reload only): PHY
policy + MCU WoL/WoW now program in iface_standby before
module suspends (stock idtvSuspend order; entry-after-suspends
NDAL STBC call was the live stall), fb0 zero+sync in enter_ram,
tuner LNB off/on, amp mute-down. Owner WoL cycle after deploy:
clean same-boot resume (boot_id unchanged, gate 0, HDMI2
relocked rc=0, colours correct, no reselect) with the new
order in log; one clean cycle vs ~50% baseline is not proof —
STBC IPC reply-desync root cause remains open. Details:
POWER-STANDBY-CONTRACT 2026-12-22 section.

2026-12-22 late: acquisition hold + stock sleep timer deployed
(`mod_source a5c6b197…` source iface v5 set_acquire_hold +
all-ports HPD resume pulse,
`mod_ui_omarchy a9f1fe14…`): watcher acquisition defers while
the Inputs list is open; BACK out of a source view sticks
(no same-type event flip-back, no per-retry emits). Sleep
Timer (Settings row, 30-min steps 0..120, warning pill at
60 s, standby at expiry, session-only like stock DemoApp)
owner-verified cycling Off->30->60->90->120. Details:
PICTURE-UI addenda 6-7.

2026-12-22 late: source acquisition churn + Deck HDR fixed
(`mod_source 720f0dcc…` after dead-loss-bookkeeping cleanup,
`oa-viu.ko 43bb9994…` fn25; deployed
atomic+manifest, source reloads only): hotplug pulse now joins
before restore and is skipped on same-boot reloads (marker),
HPD poll baseline primed before restore, crop relatch narrowed
to real format changes (w2>0 guard); HDR extra-info now uses
main path 0 (kernel bool/mux lookup + Disconnect clearing —
viu-14 read an empty block in native boot). Owner-verified:
first-try grabs on reload/switch, Deck HDR->SDR->HDR re-engages
(status=1). Details: PICTURE-UI addendum 6.

2026-12-22 late: HDMI2 pink cast / skin tones fixed (`mod_plat
cdcce4a4…`, `mod_source 66d04722…`, `oa-viu.ko 4c2fdad5…` with
direct-call fn21 SetCSCmodeHDR + fn22-24 readbacks; all deployed
atomic+manifest, reload-only then watchdog cold reboot, gate 0):
scaler CSC was already correct (enColorSpace=1, VIDSetup
enCSCMode=1, syncinfo w2=1, captures neutral) — the SDR path
never pushed stock's common MPFW tail, leaving HDR-session
values (DC curves/colour-comp/skin) on SDR. New
`plat.pq apply_sdr_tail` runs that tail with SDR PQ_DC base-0
curves; owner-verified correct live, after cold reboot, and
after a standby+WoL cycle (resume re-lock + SDR tail,
PICTURE-UI addendum 5; PQ data /conf hashes == firmware dump).
Incident: hot reload plat failed and
the next source reload wedged the core (heartbeat lost);
manual supervise restart recovered, a second ended in watchdog
reboot to a clean cold boot — do not hot-reload plat+source
together until understood. The earlier same-day tick-80
TV-fallback removal (a940ff6a) is included in e099723e.

2026-12-22: HDMI2 spurious switch to TV source fixed (`mod_source
2a5ead73…` deployed atomic+manifest, reload-only, no reboot): the
watcher's tick-80 VIN-ready-loss branch no longer applies the tuner
fallback — stock triggers are HPD cable-unplug and CEC 0x9D
(SOURCE-LOSS-FALLBACK-2026-11-12 s7), and our own HPD pulse/crop
relatch leaves the PC dark >4 s, which fired it every cycle (log
`[825891] source -> type 18` → `[829910] signal lost … fallback`).
CEC 0x9D (`cec.inactive_fallback=1`) still covers Deck sleep; live
reload survived two drop/retry cycles on HDMI2 (retry `[366761]`,
ready `[375006]`) with no `signal lost`. HDMI2 pink cast remains
open: CSC mode must be derived from firmware (AVI/syncinfo), not
trialled; the `/tmp/oa-csc-mode` trial file was removed from the TV.

2026-12-21: WoL deployed and live (`mod_power 76cbb848…`, manifest
updated, hot-reloaded): keep-PHY ioctl alone never woke the set;
stock also programs MCU WoL via `NDAL_VideoExt_STBC_SetMcuWoLOnOff`
(libNDAL_EX) — now called at module start (entry path keeps only the
local PHY ioctl; the NDAL call in-entry stalled the shared MCU IPC).
Magic packets now wake the set every time (`ensure_awake` succeeds),
networking returns, ~50% of cycles resume same-boot and ~50% stall
in the STBC IPC path after resume (wdtfeed beats cease) until the
MCU watchdog resets to a proven cold boot (gate stays 0); one
disarmed-watchdog cycle wedged until owner power cycle. Root cause
open (TODO). Dolby investigation (same day): srv caps mapper
`_esplayersrv_audio_findcodec` recovered — `'AC3 '`/`'EAC3'` →
`audio/x-ac3`/`x-eac3`; oa-player AC3 wiring is the next step, needs
an awake-set smoke test. Details:
POWER-STANDBY-CONTRACT live section. Same day Dolby/AC-3 closed
the loop: `oa-player 34425de3…` deployed (manifest updated) with
AC-3/E-AC-3 via the srv fourcc contract; owner heard clean 880 Hz
(AC-3) and 660 Hz (E-AC-3) tones on generated test clips (removed
after). See AUDIO-AC3 report. PQ_MPFW waitqueue phase 2 also
implemented live same day: runtime cave in PLAT_PQ_Mpfw_IRQ_Init
(dead after load) + SignalHandler notify, takeover persistence
wired (first-boot verification pending); two crashed variants
(.init.text freed/reused by ntkndp_pq; init-call word9 clobber)
documented in the PQ-MPFW-WAITQUEUE report; first-boot takeover
verification passed 2026-12-22, and cec suspend gained an
in-flight drain (`b6295031…`) — three POWER cycles clean, HDR
reacquires automatically each wake (~11 s). No-signal
auto-standby implemented in ui_omarchy (`ui.autostandby_ms`,
default 10 min, countdown line in final minute; ARM `caa094f4…`
built, deploy pending TV off-limits lift). Idle-UI variant added
same day (saver/panes countdown pill, suppressed while streaming
or watching locked external; ARM `cabfb537…`, also undeployed). Wake masking now
matches stock (`mod_source 434db0af…`): plane stays hidden while
syncinfo reports HDR but extra-info is pending (STR snapshot
covers, no green/static phase); owner-confirmed dark/snapshot
then clean HDR on wake. Same session: CEC
suspend un-wedged (`mod_cec 62969300…` keep-open across RAM
suspend; close-on-suspend freed the kernel driver context and
blocked every later standby) and HDMI1 HDR reacquire fixed
(`mod_source c0d9bbcb…` bounded CSC/HDR retry in the watcher —
Deck infoframes lag the HPD pulse by seconds at resume; live
`source-signal` now reports hdr 1 after wake).

2026-12-19: full host suite green again (`make -C openaurora
TARGET=host BUILD=build-host check` rc=0, 366 ok) after fixing
stale expectations/fixtures accumulated since 2026-12-17:
plat_audio PQ/SPI stubs + OA_SVC_PLAT_PQ acceptance, quiesce
state size 3180->3232 (blob v9), longpress v9 nav-restore
navigation, CEC startup-announcement chunking marks, display v5 /
source v4 literals, fake-fb suspend-opaque vs stop-clear pixel
contract, display_lifecycle fb_clear + FBIOBLANK fixture,
source_path RX-edge refetch/HDR-on-show + WiDi no-open,
audio_source balance volume-if-changed + column-aware fake
settings, plat_drm_gate links common/spi_dev.c, qemu-vin-real
multi-fd fake + 6 s wait timeout + dual-fd assertions,
appmgr_entry busybox-timeout shim. No TV behavior changed
(display.c fb_clear semantics remain deployed 962d51ea;
source.c comment only).

2026-12-19 late: owner-authorized reboot verified all pending
boot activations. Cold boot 23:30 gate-cleared (stage full,
oa_bootfail=0, READY, intro done, HDMI2 4K60 signal). Running
core sha256 == manifest `04fd3add`; `ui.lua.control=1` active
(REPL aurora.mode()=1 vs pre-reboot ERR, oa.host() sane fields
load1/mem_total_kb/uptime_s/cpu_pct, aurora poll armed in log).
Takeover poller persistence verified first boot: pq-msleep +
batch2 state files written 23:30, every poller thread SW, zero
D-tasks, _NerveMTask_ woken by takeover (app log pid 1369) and
gone, loadavg decaying from boot burst (1-min 1.94 -> 0.67 @3m).
Bootsplash quadrant still unobserved (no eyes on this boot).

2026-12-19 late owner-present session: oa-shot still-capture key
bug fixed and deployed (mod_ui_omarchy `2cc3e2ed…`, manifest
updated, hot-reloaded): still path restored the nav snapshot
before paint_frame so key navigation never showed; now
paint-then-restore like the video path. Verified zero-key home
shot, RIGHT-key shot (pane title Settings, glide mid-flight),
panel unchanged/restored. Saver engages instantly via key 39
(no idle wait); zero-key 20-frame video grab shows motion.
IPTV end-to-end verified on panel via widget stream_play
(test pattern, audio fed sync 34 ms, BACK stops + source type
18 restored); drawer-launcher path decodes but does not
source-switch (video hidden under OSD) — widget path canonical.
Drawer path fixed same evening via /tmp/oa-stream trigger ->
stream_poll -> stream_play (mod_ui_omarchy `b0f5f781…`,
oa-iptv.sh `52e4ed44…`, manifest updated): tile click with a
playlist URL now plays visibly on the panel (BACK restores),
and an unconfigured click opens the iptv widget detail instead
of silently doing nothing.

2026-12-20: minimal Cinemarchy shipped as a fullscreen native
screen (`SCREEN_CINEMARCHY`), first own-app tile in drawer and
home dock (replaces the standalone IPTV tile). Sources: Live TV
(inputs via shared apply_source_type), IPTV (channels from the
Lua widget pane, play: actions -> stream_play), Streaming
(drawer apps), Player & tools (saver preview). Lua tie-ins:
`cinemarchy.lua` widget pane with `cine:<src>` actions, plus
`/tmp/oa-stream` trigger forms `cine` / `cine:<src>`. Lua state
caps raised (32->64 keys, 64->256 chars): shipped widgets need
~33 keys (weather alone ~27) and reload was hard-blocked at the
midnight rollover; widget fetch pending-flag stuck bug fixed in
weather/news/iptv (pcall around oa.fetch). Deployed
mod_ui_omarchy `fddd3c6a…`, mod_lua `6e7d25ed…`, oa_own_apps.map
`09a63715…` + lua files (manifest updated). Verified on panel:
dock tile, fullscreen sources, IPTV channel plays, BACK
restores; widgets list includes cinemarchy pane. Generic
on-screen keyboard shipped same night (mod_ui_omarchy
`b68ce4fd…`): modal grid+actions OSK (mirrors network KB)
wired to Cinemarchy IPTV "+ Add playlist URL…" (prefilled
from iptv.url; submit persists the file and sets live
oa.state.iptv_url via the REPL eval file) and Tools
"+ Add stream link…" (plays immediately). Verified by
scripted key typing of the full test playlist URL on the
panel: file + Lua state + widget refetch all matched. The
first ABC-grid keyboard was replaced same night with a proper
QWERTY keycap layout adapted from ekollof's omarchy-osk
(KeyboardLayout.js): proportional key widths, shifted-glyph
swap under one-shot Shift (double-tap = Caps lock), scheme
styling for function keys, symbols layer (?123/Abc), wide
Space/Enter/Del/Done/Cancel. Deployed mod_ui_omarchy
`d5a08472…`; verified visually (shift glyph flip + latched
highlight) and by scripted typing of the full playlist URL.

2026-12-20: Cinemarchy gaps imported (owner direction).
Two-pane navigation matching the reference (Sources pane
focused on open; UP/DOWN cycle sources, RIGHT/OK enters list,
LEFT/BACK unwinds; digits 1–5 jump). IPTV groups (group-title
parsed by the widget into the channel file), GREEN favourites
(`*` prefix, cine-favs.txt), YELLOW group cycle, RED queue
add/remove (cine-queue.txt, Queue source), BLUE/Tools roulette
random channel, last-channel marker (cine-last.txt). Channel
storage moved to lua-data/iptv-channels.txt (Lua sandbox io
writes are restricted to ui.lua.data): frees oa.state keys and
survives the 64-key cap. Deployed mod_ui_omarchy `258e6da2…`
+ `ecdcb0fc…` (nav rework), manifest updated. Verified on
panel: src-pane focus, digit jump, fav star, queue add/play/
remove, random play, BACK unwind + source restore.

2026-12-20: @dhh37 source shipped via host yt-dlp resolver
(`tools/yt-resolver/yt_service.py` on this PC: /list via
yt-dlp flat-playlist, /play cache-first download+merge
<=720p AVC/AAC -> TS file, served pull-based; live-pipe
variant sounded choppy from bursty delivery, cache-first
fixed sync). TV: dhh.lua widget (lua-data/dhh-channels.txt),
Cinemarchy @dhh37 source (Refresh + videos, play via
stream_play), oa.lua.pane cap 6->8, pane label cap handled.
Verified: real dhh video plays on panel with audio fed.
Go-on-TV prototype ALSO proven same night (`tools/yt-go`,
kkdai/youtube static ARMv7): list+resolve work on-set via
DoH resolver (1.1.1.1; router DNS answers break resolution
for youtube.com with 0.0.0.0 in glibc/busybox/Go default).
Phase 2 (Go MP4->TS remux on TV) is the open decision.
DECIDED same night (owner): keep host resolver as
production; Go phase 2 not built (360p ceiling, extractor
maintenance). Service autostart installed:
`oa-yt-resolver.service` (user unit, tools/yt-resolver/),
verified active + /health on LAN IP.
PQ brightness step applied immediately while patched (no
per-change log). Owner direction: replace oa-introplay abuse
with a dedicated player (TODO item added).

2026-12-20 (late): Go phase 2 shipped — self-contained @dhh37
on the TV supersedes the host resolver (owner reversed the
keep-host decision: the set should not depend on the PC).
`oa-yt serve` (tools/yt-go, static ARMv7) on 127.0.0.1:8780:
`/list` via DoH to 1.1.1.1 by IP literal (router DNS answers
break youtube.com resolution), `/play` downloads the muxed
MP4 (itag 22>18, 10 MB cap, in-memory), remuxes MP4->TS in
pure Go, caches TS (10 MB prune). Remuxer bugs found against
the ffmpeg oracle: stuffing packets must be afc=3 (afc=2
silently drops PES tails); adaptation field length 0 must
not write a flags byte (inserted a spurious 0x00 mid-PES);
PAT/PMT need pointer_field AND table_id (oa-stream's demuxer
silently rejected ours, zero frames); AUD NAL per AU + 1.4 s
timestamp base added for parity. Final TS: 0 decode errors,
1568/1568 frames pixel-identical to ffmpeg's remux, ARM
output byte-identical to host. Deployed oa-yt `9a3a640d…`,
takeover autostart (brings lo up + 127.0.0.1/8 — stock leaves
lo down — then serves; status/restore wired), takeover-full.sh
`455a0cdf…`, dhh.url=http://127.0.0.1:8780, dhh.lua default
loopback, mod_ui_omarchy `341121b8…`; manifest clean. Verified
on panel: real dhh video plays via oa-stream/introplay with
audio fed (sync lag 75 ms). BUT owner reports pauses/
hitches: introplay counters calls=387 submit=107 latedrop=8
vs ~179/201 submit for ffmpeg-TS runs — a structural TS
difference remains open (TODO).

Cobalt investigation (owner: use a specialized player;
examine the firmware YouTube app): the stock YouTube app is
the Cobalt browser (`com.nvt.cobalt/cobalt`, sha256
a4032ea9…, appmgr layer 1 = fb2 1280x720,
`--url=https://www.youtube.com/tv`). Its media stack has
MSE + a progressive demuxer + the Novatek video_decoder —
the proven smooth path. Standalone launch with run.sh's env
replicated (oa-cobalt.sh) works through page load + MP4
fetch (Range supported) and clean SIGTERM exit, but in
three attempts (fb1 env, UI-yield via panel_yield, fb2 env)
no frame ever reached scanout: fb0–fb4 checksums static.
Presenting needs the stock app-layer plane enablement
(appmgr/HAL foreground sequence), not yet recovered from
firmware — Cobalt branch shipped gated OFF
(`ui.omarchy.cobalt_player=0` default; ui_omarchy
panel_yield + spawn path + oa-cobalt.sh in tree, dormant).
Panel experiments caused torn captures/glitching during
flips; UI always recovered cleanly on repaint, no helpers
left running. Same-day follow-ups: display v6 plane
yield/reclaim implemented (drm_stop SETPLANE fb=0, GEMs
kept; present() suppressed while yielded; ui_omarchy calls
it around the gated Cobalt spawn) and deployed
(mod_display `52cb9113…`, mod_ui_omarchy `5d2581b6…`);
cold-boot autostart of oa-yt verified. Cobalt still never
presents in 5 attempts (fb1/fb2 env, yield, suspend both
orders) — no fbdev page ever changes; suspect EGL window
creation (MALI_MAU_SWITCH inherited as "0" from core env
vs the "0,0,0,0,0" our fb1 EGL needed). Reclaim after a
yielded Cobalt run flickers (Mali flips scribble fb1
pages; reclaim rebinds a dirty back page alternating
black/UI) — recovery is the proven cycle stop
ui_omarchy+ui_engine -> reload display -> start them
(also clears a `stop display` wedge at egl_stop cleanup).
Cobalt gate reverted off in TV conf after tests. Two further
Cobalt attempts (fb1-env window + yield; MALI_MAU_SWITCH=
0,0,0,0,0 + verbose log) also black — Cobalt decodes (media
thread busy) but its EGL window never surfaces in any
framebuffer; parked with gate off. OMI/Opera recon same
day: `omi_worker` is a Chromium content-main stub (only
binary linking libomi.so); standalone launches (positional
URL, --url, BROWSER_DIR/BROWSER_HOME env) exit silently —
it needs aurora's EASI spawn context, not yet recovered.
Stock sequence recovered for reference: ICE_APMRun case 6
(YouTube) mutes OSD window0 (PLAT_OSD_Plane_Enable(1,0)),
unmutes window1 (Plane_Enable(3)->window1), clears both,
then starts the process; osd_drv Plane_Enable sends
{plane,0,enable} via 0xc00c6455. Analysis in
artifacts/analysis/cobalt-plane-2026-12-20/.

2026-12-20 (late): oa-stream audio-drop fix shipped
(owner chose this over browser paths). Root causes found:
(1) demux thread blocks on video FIFO writes at introplay's
decode pace, starving audio in bursts; (2) first decoupling
cut exposed a respawn storm — any fwrite error closed the
FIFO, demux respawned decode helpers (5 per play, splitting
ES across helpers -> zero-frame counters + orphans). Fixes:
remuxer batches ~10 AAC frames/PES + aligns first audio PTS
to first video PTS (ffmpeg parity; oa-yt `22ae0eac…`);
oa-stream gains a demux->writer-thread video queue (4 MB,
PES-granular drops, never blocks demux), write-all retry
semantics (no close-on-error), bounded join with reader-kill
fallback on stop, single-spawn guard + bounded nonblocking
FIFO open with child-liveness poll (oa-stream `c0e91b40…`).
Verified on panel: clean play/stop cycles, no orphaned
helpers, no queue/ring drops logged, introplay counters
healthy on recent runs (803 calls/787 submit in prev log);
owner had not reported drops during verification plays
(final verdict pending longer viewing). Follow-up same
night: the first decoupled build (c0e91b40) silently killed
ALL stream plays — its new fcntl() calls bound
fcntl@GLIBC_2.28 (cross-glibc default version), absent on
the TV's 2.23 (the recurring glibc trap; check_module_
symbols audits modules, not standalone binaries — readelf
-V version needs on every new binary). Fixed via raw
syscall(SYS_fcntl) (733c51c9…; max symbol now GLIBC_2.17);
pre-change binary restored in between. Caps raised
10 MB -> 16 MB with evict-before-write (oa-yt 176b5fa8…):
covers ~7 min 360p videos; longer ones (e.g. 165 MB) still
502 (streaming remux shipped same night, below). Also: a failed core
suspend transaction (CEC EBUSY) can leave ui_omarchy stuck
`suspended` with a frozen panel — `resume` recovers.
Same night: HDMI inputs found stuck black (scaler plane
55 muted, signal locked 4K60) — mod_source unhide requires
2 consecutive ready ticks but the ready query flaps on
this timing (extra-info empty), resetting the streak
forever; manual oa-planemute 0 restored picture. Fixed in
mod_source (01f12590…): ready streak decays instead of
resetting, show always issues the mute ioctl (log on
transition only), one forced show on first settled tick
after start (reload desync). Same night, esplayer video leg
was implemented in oa-stream (owner direction: use the
firmware esplayer, stop leaning on introplay): contracts
recovered from libesplyrsrv.so (ghidra_espsrv project):
sinfo packed offsets (w@+3 h@+0xb fpsN@+0x13 fpsD@+0x1b
tag@+0x23 extraSize@+0x2b, data@+0xc00; 'avc1'=0x31637661),
window (x@+2 y@+6 w@+10 h@+14 darN@+18 darD@+22; DAR 1/1),
desc packed layout shared with audio; SPS parser pitfalls:
chroma/bit-depth/scaling fields exist only for high
profiles, poc type 1 needs se(v). BUT the srv video pipeline
is a dead path on this firmware: GST_DEBUG diagnostics show
it presents only the preroll frame then stalls at omx
output-port renegotiate ("Empty caps"; sink got ~1 frame/
run despite 500+ pushes; no stock binary calls
ESPLAYERSRV_Video_*). Kept opt-in only
(OA_STREAM_ESP_VIDEO=1); oa-stream default stayed FIFO/
introplay. Streaming remux also shipped same night (oa-yt
9135767c…): faststart sources over the cap stream-remux
with a DTS reorder window, no disk cache; verified
end-to-end (host + panel). Later same night oa-player
shipped as the stream_play default (ui_omarchy spawns
/buffer/openaurora/oa-player; ui.omarchy.stream_bin
overrides back): single-process demux + gstomx MFC decode
(appsrc wrapped buffers — gst_buffer_new_allocate segfaults
in-process, fault 0x5f2e; wrapped_full works) + fb0 present
worker + esplayer audio, one shared PTS anchor (audio
feeder waits for the worker's first-frame present offset).
Finds during bring-up: fb0 scale used per-pixel divisions
(~150 ms/frame, the old ~15 fps introplay hitch — now
fixed-point + convert-once-per-row); probe validity
thresholds were intro-clip tuned (retuned: chroma 40..216,
HF>20); srv audio pipeline needs GLib main-context
iteration to leave preroll (demux thread iterates, never a
dedicated thread — that deadlocked teardown); teardown
joins are bounded (worker sleeps chunked, feeder/audio
joins timed+detach) so BACK always restores fb0. Verified:
standalone realtime (1568/1568 submitted, 0 late);
real plays via Cinemarchy: video good, audio audible;
owner verdict post-reboot (50212f37): sync good, clean
stop. Introplay remains
boot intro + Miracast only. Deployed oa-player 50212f37…,
mod_ui_omarchy 8fe2f8c4… (manifest updated). Incident
2026-12-20 ~03:58: with the first ctx-thread build, BACK
after a real play hung teardown -> SIGKILL -> egl-comp
paints degraded to 2-12 s -> core OOM-killed (file-rss
273 MB) -> oa-supervise exited no-fallback (MCU watchdog
disabled at takeover, nothing fed it) -> frozen panel.
Owner-approved `wdtctl set 10` reboot recovered cleanly
(gate fail=0, cold full). Watch comp paint times on the
next play+stop cycles with the bounded build. Boot
sequence cosmetic fixed same night: the intro fade clock
started at helper spawn, so spawn->first-frame latency
ate the pre-fade window and the UI faded in the moment
the animation appeared; the clock now starts at the
first presented frame (intro_ready_ms). Owner-verified
on reboot: animation first, UI fades in at its end.
Deployed mod_ui_omarchy 5f9af4ba…. Later same
night Cinemarchy gained the reference details pane (third
pane, live selection details + key hints) and resume
positions: oa-player reports position via
/tmp/oa-player-pos.txt and seeks via OA_PLAYER_START_MS
(drop-until-IDR with PTS rebased at the seek point; the
first cut shifted the anchor instead and double-counted —
caught on panel as black-after-seek); store is pos-only
cine-resume.txt (EOS deletes, <20 s deletes). Verified
on panel end-to-end (save 42.3 s -> Resume line -> seek
replay presenting -> re-save 53.4 s). Code flattened at
owner request the same night (capture/details/feeder/
init/teardown helpers extracted; transplanted present
worker untouched). Deployed oa-player 5b06ce04…,
mod_ui_omarchy 91212852… (final kind-fix build). Same
night pc:// and Open movies demo sources shipped:
widgets/pc.lua fetches listings from the PC companion
(tools/pc-companion/pc_service.py, host user service
oa-pc on :8781 — PC-side only, the TV has no systemd);
demo = bundled ui/oa-test.ts (24 s, plays offline) +
Blender movies via companion /remux. Verified on panel:
roots + Videos listing, PC file playback, test clip
playback. Full host check rerun green 2026-12-21 on the final
tree (an earlier run was invalidated by mid-run edits;
targeted check-ui-lua passes). Suspend regression found
same night: remote POWER never suspended (cec suspend
failed -1 every attempt) — first cleanup generation timed
out at 200 ms (worker mid-CEC-receive) and suspend() never
retried the retained owner, wedging standby permanently
(stop/unload/reload also refused). Fixed in mod_cec
(suspend retries finish_owner_ptr for a retained
generation; deployed 5e56dd1e…); recovery needed a
watchdog reboot (feeder stopped via /conf/oa_wdt_stop so
the armed watchdog could fire). Owner-verified after
reboot: POWER suspends and wakes cleanly. Boot cosmetic
noted same boot: intro animation late, UI fade-in early.
Also: the second `nvt-mmplayer` vendor-test
launch coincided with a set reboot ~01:00 (native recovered,
gate fail=0; cause unproven) — avoid vendor test binaries
on the live panel. gst-launch alternative
(avdemux_mpegts -> omx_nvt_video_dec -> nvtvideosink) fails
not-negotiated despite matching I420 caps; open.

**2026-12-17: COLD TAKEOVER IS NOW THE DEFAULT.** Gate armed
(oa_boot present, oa_safe removed, counters 0, stage=full);
reboot verified: gate prepare allowed → start stage=full →
stable, oa_try cleared, oa_last_ok=ok, own stack only (no stock
aurora), intro 93/94 submits 0 drops cold. Owner direction: stop
fighting stock — every power-on boots openaurora unless the gate
exhausts (3 unproven boots → stock fallback) or Troubleshooting
failsafe is invoked. Restore path: deploy-staged-cold.sh
--restore --apply (re-latches oa_safe) or failsafe-stock verb.
Runtime takeover remains available for experiments.

2026-12-17 cold audio + SPDIF milestone: cold native boot now has
audible TV speakers and a working SPDIF optical soundbar, switched
live from Settings → Sound output (new row 12; persisted
`m_sound_output_mode`, audio-source iface v3). Fixes: speaker-0
EasySet guard removed (main gain now applies), full dec0 EasySelect
tab (dec0 start lands), direct ALSA output-connect writes in coldfull
(`audio.source.output_connect=1`), SPDIF routing per
ICE_SoundControlSetSoundOutputMode (TV mute, speaker-3 gain/unmute,
PCM datatype EasySelect 0x1b, SPDIF_OUT GPIO146). Cold boots
gate-cleared; owner ear tests: SPDIF → soundbar only, TV → TV only.
Settings → Picture page shipped same day (PICTURE-UI-2026-12-17):
mode/zoom/energy + backlight/brightness/contrast/colour/sharpness/
hue backed by picture.levels storage + plat.pq Hal application
(ndppq lazy-open; scaling now exact OSD_MAPPING
LinearConvert phy values — stock brightness curve vs raw
0-100 was the HDR-live bug, fixed same day, PICTURE-UI
addenda 5-6; live profile switch replicates full connect
order (mapped Hal -> HDRMode(4) -> quality -> tail),
standalone DisplayInfo re-pushes still poison MPFW);
zoom/energy application and HDR variants deferred. HDR EDID advertisement
restored same day by SPI patch (VSDB ST2084 bit in 0x20d00
profile via DEV ioctls 0x40185320/1f, full partition backup on
TV+host) and HDR receive in mod_source (edge-triggered
desc refetch + HDRInfo apply + full PQF/PCF tail in
mod_plat incl. DisplayInfo/HDRPara — HDRMode(4) renders
colour; saturation tuning verdict pending owner. WB
payload words are 20-25, not 0-5 (zero gains = black).
Permanent gated EDID patch (plat.edid_hdr) in plat
bringup, idempotent. Non-HDMI switches reset PQ state
so HDR cannot bleed inputs).
Deployed mod_audio_source `866bf451…` + mod_ui_omarchy `e6fdb176…`
to both bundles, manifests verify. Boot-tick recovery also verified
in log (“boot tick restored to 33ms”). Report:
AUDIO-COLD-SPDIF-2026-12-17. DD datatype selection implemented
2026-12-18 (firmware _ice_AudioSetDigitalOut: AudInfo stream-type
mask 0x007a3882 -> EasySelect 0x1b id2, else PCM id1; PCM on this
set is type 26, bit clear; new audinfo_format HAL seam) —
bitstream types unverifiable: no IEC958 passthrough source
available (host/Deck ALSA HDMI expose only S16_LE). Wireless
Display stage 1 (2026-12-18): oa-miracast RTSP/WFD sink helper
launched by the WiDi tile (vd29->decoder), handshake +
RTP/MPEG-TS ingest verified with a real phone cast (680 pkts).
Stage 2 (2026-12-18, commits 951c0996/54f4b493/0986b1a3/
2fa31327): own TS demux -> ES -> FIFO -> oa-introplay MFC/fb0.
Fixed 2026-12-18: mDNS builders wrote the DNS header at
offset 12 (ancount read as 0, streamers saw nothing — now
verified well-formed by host capture); cast teardown never
ran (SA_RESTART blocked the helper's RTSP recv through
SIGTERM, decode child orphaned owning the fb0 CRTC — now
sigaction+RCVTIMEO in the helper and a SIGTERM-flag teardown
in oa-introplay). Decode-to-panel VERIFIED 2026-12-18
(3133edb5/8606dc45): host-generated casts (RTSP+ffmpeg
rtp_mpegts) show on panel via UI helper with
`ui.omarchy.miracast_decode = 1` in coldfull (now default ON;
runtime conf is openaurora-coldfull.conf on cold boot, config
cached at boot — reload does not re-read). Key findings: the
introplay prime copy deadlocked live FIFOs (now regular files
only), mDNS responder answered its own loopback (QR check
added; LAN queries verified), fb0 opaque fill kills scaler
bars, dialog repaint on marker flip. Limits: sub-1080p casts
render inset at native size (phone 1080p fills), cast audio
not decoded (video only), GPU_SYS Cache_Invalidate EBADF log
noise during cast sessions (frames still correct). fb0 plane
lifecycle: init fills opaque (covers scaler bars during
cast), restore must pan with activate=0 or the fb0 plane
stays composited over HDMI video (black panel, OSD intact;
probe-verified, fixed e61c42e7 — full boot/cast/HDMI cycle
screenshot-verified 2026-12-18). mDNS discovery fixed
(0d64e5fc): question-copy off-by-one malformed every query
response, multicast TTL was 1 (RFC 6762 requires 255), and no
TXT records blocked avahi service-resolution completion —
avahi-browse now fully resolves TELEFUNKEN-TV.local ->
192.168.178.87:7236 from the LAN. GND (P2P-only discovery)
support added 2026-12-18 (8b5bc4fc/ef403ba9): oa-p2p.sh
brings up P2P discovery via vendor wpa_supplicant 2.6
(p2p0-primary single-iface, WFD_SUBELEM_SET device-info +
ExtCap, intent 15; GO negotiation + WPS-PBC authorization
via p2p_connect, then 192.168.42.1+udhcpd as GO) with the
WiDi source; oa-miracast P2P client mode connects OUT to
the source RTSP server (spec/GND role inversion). On-TV
GND cast picture VERIFIED 2026-12-18 (3644d522); audio only
became audible 2026-12-18 PM after three stacked fixes in
oa-miracast (spawn guard dropping every chunk after the
first; gst_buffer_map failing on fresh buffers -> use
gst_buffer_fill; appsink pull_sample timeout hanging ->
fdsink+pipe; all harness-verified). CORRECTION same evening:
the OMX decode output itself is MM-header garbage, not PCM
(440 Hz tone test: 85% zero bytes, no sine at any offset/
endian, deterministic 8,391,192 bytes in every feed config;
libavcodec has no decoders built). Firmware graph recovered
(Ghidra ghidra_esplyr/ghidra_nvtsink, evidence in
artifacts/analysis/widi-audio-2026-12-18/): esplayer builds
appsrc -> queue -> mmaudiodec -> mmaudiosink -> ALSA
compress comprC2D5 in-process. RESOLVED same evening:
oa-miracast now hosts esplayer in-process (Open +
Utils_Initial(WIDI) + Audio_Initial(Tizen branch) +
SetStrmInfo(mp4a/ASC) + Start + AddInputData kind=0 plain
ES from ADTS-reassembled raw frames, feeder-paced by TS
PES PTS on a common anchor; introplay worker presents by
buffer PTS with re-baseline past 1 s). Two prerequisites
were the actual blockers: audio_source must route the MM
input (device 11/ain 0x1200 — video_audio_device() now maps
types 29/30 there) and the feeder must send plain buffers
(kind=1 zero-header was silent). Owner-verified: clean cast
audio via selected output (SPDIF), sync holds, dropouts
improved (sampled stability check, ring depth 6,
cache-invalidate skip). Remaining smear is sender-bound:
GND ignores our 720p-only advertisement (still 1080p30 at
low bitrate) — check GND-side quality settings. Sub-1080p
sources scale-to-fill. MS-MICE LAN path (_display._tcp +
TCP 7250 Source Ready, renamed "... LAN" unmerged)
implemented and host-verified, but GND crashes on its own
MICE start upstream — P2P is the working GND route.
Troubleshooting gained a Miracast/P2P status row and a
Reset Miracast button (miracast-reset verb: exact-cmdline
kill of helper/introplay/p2p leftovers + marker cleanup).
Incident 2026-12-18 PM: supervisor heartbeat loss in a long
session + eth0 unreachable on subsequent boots -> gate
failsafed to stock (worked as designed); manual re-arm
(clear oa_safe, zero counters) + reboot -f restored native
with network healthy. Wedge root-caused same evening: with
no address on eth0, oa-dhcp's UDP sends died ENETUNREACH
and its 0.0.0.0 placeholder fallback installed no broadcast
route, so cold boots and net-reactivate looped forever
with carrier up. oa-dhcp is now raw AF_PACKET (stock
udhcpc style; src/dst-field and checksum byte-order frame
bugs found by capture probe and fixed; INIT-REBOOT ACK
verified live against FritzBox from stock), and
net-reactivate verifies lease arrival (5 s poll, honest
failure reply) instead of claiming success.
Watch out: fcntl binds GLIBC_2.28 on this toolchain (TV has
2.23) — use ioctl(FIONBIO); supplicant WFD_SUBELEM_SET
payload excludes the subelement ID (prepended by supplicant);
autonomous GO random PSK strands joiners (use negotiation);
dual-iface supplicant drops negotiation frames addressed to
the device MAC as foreign (use p2p0-primary). AV Share (vd30->viu25)
selects the internal apps source (launcher). Remaining:
HDMI ARC port enable (no ARC sink attached), analog-source SPDIF
unverified. Never zero
`netflix ease` via ALSA (kills audio until reboot). Owner-reported
default-theme sluggishness traced to the last-horizon intro clip
(replayed on every theme switch + 66 ms full repaints during
playback); intro now boot-only and paint-throttled to the fade
window (staged unarmed). Intro animations for every theme:
wp1-wp5 are the REAL official Omarchy intros (omarchy-themes-intros
package: liftoff/totoro/backwater/city-view/tree-tops, MIT),
converted in place of earlier synthesized zoompans; theme choice
persists across reboot (settings DB m_omarchy_theme + state v8
mirror). Cumulus added as 7th theme with its real upstream intros
(wp6-wp9 converted; wp6 still+dims generated). Theme stills completed 2026-12-18: only wp0/wp1/wp6 wallpapers
had shipped (generator EXPECTED covered just those; wp2-wp5
intros existed without stills, wp7-wp9 had neither). Generator
now also pulls wp2-wp5 stills from the installed omarchy themes
and extracts wp7-wp9 stills from the cumulus MP4s. Pre-dimmed
variants (wp*d1/d2, 8.3MB each) dropped: dimming is runtime
(wp_dimmed scratch cache), because /buffer (232MB) could not
hold 30 raw stills x2 bundles. The Dec-15 runtime-takeover
bundle (/buffer/oa-takeover-20261215) was deleted same day
(cold bundle is authoritative; runtime takeover relaunches
from /buffer/openaurora). Intro encoding:
GOP60/crf30 with fps=30 duplication was tried then REVERTED
2026-12-17 after drop-band forensics (WP-INTRO addenda 2-3):
production encode is now all-intra at native source fps
(mostly 24fps, totoro 30fps) — CRF36 originally (21 MB total),
raised to CRF24/slow 2026-12-18 (92 MB total; owner verdict:
better, less grainy) keeping the intra structure — GOP60 dropped ~90%
of frames on-TV vs ~35% intra (submits 12 vs 60 on wp0);
fps-duplication all-skip frames and inter-skip MB leftovers are
the mechanism. Both bundles synced. Runtime-takeover intro WAS degraded (owner-observed
2026-12-17): runtime profile had no display.renderer (CPU
present, ~900 ms scene paints vs 33 ms EGL ticks cold) so the
fade ramp got ~2 repaint steps and looked absent. Fixed same
day: display.renderer=egl in runtime conf (TV + source) —
verified on-TV: lazy egl_start, Mali window worker ready,
navigation repaints correct via capture. Kernel DRM seizure
not needed (oa-closefd releases master; EGL presents via fb1
native window, no KMS). Remaining runtime intro flaw:
garbage-frame drop clusters (inherited stock decoder buffers;
helper cache-invalidate startup failure root-caused to RTLD_NOW
dlopen of libNDAL_EX hitting libNDAL3's unresolved ALSA symbol
— fixed with RTLD_LAZY, unavailable=0 post-fix, drops ~unchanged
103 vs ~112/play) → choppy held frames + green tinge — owner-
confirmed 2026-12-17 via reload-suite replay: fade normal under
runtime EGL, frame skips remain. Deep-dive same day (WP-INTRO
addendum 2): bands are unwritten DRAM at MFC push (phys==VA
verified), bit-exact elsewhere; ruled out torn copies, drain
settle, pacing, multi-prime, chunked invalidate, queue+rr;
stock MSE chain recovered (appsrc→queue→dec(rr)→nvtvideosink)
but full replication untested (input side later replicated:
neutral). Cold-boot intro is CLEAN: 93/94 submits, 0 drops
(2026-12-17 cold-default boot) — banding is a runtime-takeover
inheritance artifact. Same-day audit:
cold-boot userspace process list contains no stock vendor daemons
(no aurora.elf/appmgr/privserver; only stock init's telnetd + console
getty remain, deliberately preserved access services). HDMI2 at cold
verified end-to-end (720p picture via oa-vidcap screen capture,
audio companion 0x802 PCM, dec0 start, owner: picture + soundbar OK);
switched back to HDMI1. Stale TODO audio entries corrected. UI
journey smoke at cold via control-socket key injection + oa-vidcap
captures: Aux→Inputs, bar navigation, About, Settings (12 rows,
Sound output cycle live to TV speakers and back), volume keys
(60→66 OSD + bar), mute toggle, Exit2→Home with live Lua panes
(system/clock/weather fetched). Cold clock fixed same day:
oa-keepalive time_sync (hwclock -s, else busybox ntpd -q pool/router,
hwclock -w) — verified date + UI bar + RTC readback after cold boot.
Same-day: cold-boot process list now fully ours — oa-telnetd replaces
stock busybox telnetd (pty-based, verified live session), getty slot
held by oa-idle via /bin copy bind-mount (never over the busybox
symlink), our oa-udhcpc.sh replaces the stock DHCP script. Brokers
are restartable without reboot via oa-service-restart.sh
(nambroker/dial/keepalive/wdtfeed; NPC client reconnects once,
audio-broker via audio_mixer reload) — all demonstrated live.
WiFi: keepalive loads mtprealloc+mt7662u_sta at cold (wlan0 was
absent otherwise); scan verified live (22 APs); Settings → Network
page added (wired status, AP list, on-screen password keyboard,
WPS-PBC and disconnect actions; cred132 layout SSID@93/pass@28
recovered from aurora converters; nambroker connect runs stock
wpa_supplicant + our DHCP). Actual association test deferred by
owner (WPS button or keyboard entry). Same-day checks: HDMI3 at
cold = correct no-signal dialog; screensaver live-verified (idle
2.5 min → OMARCHY bitgrid + clock capture, wake on key); ui_skin
host scenario now covers the Network page (fake BWL service,
cred132 layout asserted). CVBS (BACK AV, type 15) cold switch
verified: live analog decode path (garbled stripes with nothing
proper connected; no dialog for non-HDMI externals by design).
TV tuner input (type 0) selects without hang; no services/lock
without antenna scan. Standby/resume verified end-to-end
2026-12-17: sleep-cycle gate completed after adding suspend/resume
hooks to plat/audio_source/source/settings/app_launch/network/
bluetooth, audio suspend now tears down+recreates its owner,
audio_amp suspend drains completed jobs first, audio_mixer reap
bounded-polls. RAM suspend entered (`mem`), WoL woke it, all
modules restored. Known resume gaps: framebuffer garbage until
re-select; VIU input switching stuck after wake until
`reload source` (owner-suggested, verified live — no reboot
needed); amp generation reset self-heals via audio_source resume
clearing amp_init_done. Real panel/HAL reapply on plat/source
resume remains open (logged warnings) — superseded same day by
the resume re-lock/panel-reapply implementations in
SUSPEND-RESUME-2026-12-17 (host-verified; live re-test pending a
permitted boot). Idempotency audit same day: framework verbs are
state-guarded; fixed double-call hazards in ticker/ui_clock
(timer re-add), ui_engine (rebind/re-enter), ir/audio_amp
(double-start EBUSY), audio_mixer (live-child EBUSY), cec
(re-acquire when open) — check-phases now asserts repeated and
out-of-order verb calls end STARTED. CEC wake is MCU-hardware: DRV_STBC_CecAutoOn via
V4L2 ctrl 0xf170f21 on /dev/video24 (IPC 0xa6) — live-verified NOT
working from RAM suspend (IPC -2 on all transports; channel-1 STBC
queries work); wake stays remote/WoL (WoL proven in cold mode too).
CEC cold boot live-verified same evening: userspace mknod acquire,
boot announcement, Deck PA replies, and Deck suspend (directed
0x9d+0x36, Standby authorized via PA learned from 0x84/0x82/0x9d)
→ TV RAM suspend, clean resume on remote/WoL. rc.local assessed
load-bearing (PreInit insmod + UBIFS mounts), retained deliberately.
Report: CEC-COLD-BOOT-2026-12-17. Same evening UI latency fixes
(owner-reported ~1 s remote lag + stuttery boot fade): 1:1 blits and
80%-opacity panel blends no longer pay three divisions per pixel
(exact LUT/copy fast paths), EGL present uploads dirty rects instead
of full frames after the first, and tracked OK presses activate on
PRESS (vendor BLAST RELEASE arrives ~1.46 s after a tap; long-press
menu still opens on hold). Boot frame 631→183 ms, tick restores to
33 ms; launcher paints still ~170-230 ms (full-scene repaint) but
the remote feels snappy. Slow-paint WARN (>120 ms, throttled) added.
GPU compositing phase 1 live-verified later same evening (owner:
"big improvement"): `display.renderer=egl-comp` is now the cold
default — fill/blit/blend/patch record quads (transient pixels
arena-copied into a never-moving 32MiB arena; large stable images
texture-cached), the Mali worker replays them into an FBO and through
the existing transition warp. Two bugs found and fixed on the way: a
realloc-driven arena move dangled recorded pointers (SIGSEGV on first
home paint) and the FBO pass-2 UV needed the unflipped convention.
Launcher paints now stay under the 120 ms slow-paint threshold;
per-quad animation is the next lever: focus glide (180 ms
interpolated highlight rects for bar/dock/apps/sources/settings/
picture, driven by the shared anim tick; reloads warm-restore
without replaying boot/intro) plus screen-enter fade (180 ms
UNIFORM_ONLY ramp, auto-detected on screen change, 33 ms tick)
deployed and owner-visible; the fade crossfades from the previous
frame (ping-pong FBO mix in comp pass 2, prev-scene blend in CPU
warp) so the active source never flashes through mid-transition.
The GLES ping-pong must not advance comp_front on fade frames
(frozen prev until the completing frame) or the second fade frame
blends the new scene against itself — a snap; fixed 2026-12-17
with Mesa + CPU-path regression tests, deployed to both bundles
(mod_display 0441a06f) and live-reloaded. Animation cadence
measured on-TV 2026-12-17 (temporary paint logging, since
removed): glide/fade paints hold the anim tick exactly
(intervals = tick, durations 14-21 ms), so rendering is
tick-bound, not paint-bound — retained-layer compositing not
justified; tick tightened 33->30 ms to match the vendor APNG
cadence (TODO cadence item closed with this evidence).
Phase 2 implemented offline
(not yet deployed): rasterized-string LRU cache in ui_omarchy
(static launcher text rasterizes once, not per paint) plus a
two-tier hash-validated texture cache in scene_gles (small images
cached in slots 32..287 so text uploads happen once and cannot
evict the wallpaper tier). Host display/ui-skin tests and ARM
builds pass; on-TV verification pending a free set. TTF hinting:
ttf_font now rasterizes via dlopened libfreetype.so.6
(FT_LOAD_DEFAULT native hinting, CharSize matched to the stb
scale, mono cell advance probed from hinted A/M for blank glyphs)
with per-glyph stb fallback on any sanity mismatch; host
check-ttf-font passes on the FreeType path. Also not deployed.
True glyph atlas deployed later same evening: display.c packs
each glyph's coverage once into a 2048² atlas (row-packed, reset
at present boundaries), scene_gles uploads it as one texture and
draws ink-tinted sub-rect quads; ui_omarchy text_at_p takes the
display.glyphs fast path with the rasterized-string cache as
fallback. Host display/ui-skin/ttf tests pass; on-TV launcher
text verified correct by capture.
Boot→intro playbook (owner-reported home flash before intro):
oa-introplay writes a ready byte after its first presented frame;
wp_intro relays it via pipe (oa_wp_intro_ready); paint_frame holds
the transparent cover until ready/EOS (no home frame can present in
the gap; 6 s startup timeout falls back to still). Boot-time
manifest verification removed entirely (owner direction: integrity
is verified at deploy time by deploy-staged-cold.sh, pre-stage and
post-install; the boot gate counters catch failed boots). Verified by panel captures across a cold
boot: boot screen → intro directly, no intervening home frame.
WiFi association live test still deferred
by owner (WPS button / password entry are owner physical steps;
backend + UI ready and scan-verified). Operator caution: updating
only the takeover bundle without the install dir (or vice versa)
breaks boot manifest verification — always update both + manifests,
and delete old pre-staged backups (/buffer fills at 62 MB/install).

2026-12-16 cold-boot HDMI milestone (cold native booting from
`/buffer/openaurora` coldfull profile, gate cleared, eth0
192.168.178.87 real MAC, intro + UI + network up): cold HDMI now
works end-to-end with no manual helpers — mod_plat sets the panel
at init (NDAL_VideoExt_SetPanel, DE height 0→2160), mod_source
overlays recovered timing blocks in drm_connect for 4400x2250 and
runs the oa-viu mode rebuild (OpenFr2ip/FindMode/ConfigMode_HDMI/
SetVID + syncinfo-derived VidSetting crop correction) gated by
`source.cold_bringup=1` in coldfull only. HDMI1 full-frame correct
proportions owner-confirmed on panel; HDMI2 capture-verified.
HDCP matrix retest 2026-12-18 (Deck {native,flatpak} x
{HDMI1,HDMI2} x {gamescope,desktop}, all 8 cells): PASS — owner
saw fullscreen picture in every cell; TV side locked 3840x2160
on the selected input (type 17/18) throughout, no black screens
or auth loops. SDR<->HDR flip owner-verdict 2026-12-18 (HDMI1,
Deck HDR toggled): looks right — no zoom/glitch on flip, HDR
colours accepted; TV side logged HDMI HDR status=1, tail applied
(timing 11), locked 3840x2160. HDMI2 resolution-change zoom FIXED 2026-12-18:
1080p picture was corner-zoomed — fetched descriptor active
words are kernel 720x480 placeholders at every resolution
(totals live), and the cold timing overlay only forced syncinfo
active under the 4400x2250 guard. Overlay now forces active
words from live RX syncinfo at all resolutions (4K totals
forcing unchanged); 1080p and back-to-4K verified correct on
HDMI2, HDMI1 Deck 4K unaffected. See PICTURE-UI addendum 4.
Intro visible at cold boot after fb0 ACTIVATE fix (line_length
7680; was 0/black). Runtime takeover regression-checked same day
(HDMI full-frame). Deployed mod_plat/mod_source/oa-viu/oa-viuctl/
oa-introplay/coldfull to both bundles with manifest refresh (a
stale manifest makes takeover-full.sh abort to stock). Experiment
helpers/captures removed from /buffer root; experimental oa-viu
CALL ioctl (fn 0..19) is now the production bundle oa-viu.

2026-12-16 source milestone (runtime takeover still running from
`/buffer/oa-takeover-20261215/native-replacement`, cold boot not armed):
stock HDMI guard + HPD poll + boot pulse implemented in `mod_source`;
switch bars fixed by hiding plane 55 through unlock (stock
`ICE_VideoHide`/`plat_drm_set_mute` equivalent) and showing after stable
VIN ready; CSC VPLT 0x153 mode 1 now sent at connect and again at show
(connect-only regressed green). Bounded no-lock recovery: HPD retry at
~4 s, fail-open show at ~12 s latched (no permanent black / blink loop).
Verified on-TV 17↔18 both directions:
black through unlock, then balanced colour (host `[65.9,84.5,83.1]`,
Deck `[42.2,43.8,44.2]`), owner confirms normal picture. Wallpaper
intro fixed via fb0 conversion bypass (smooth, no green at boot;
garbage frames dropped). Takeover start mutes plane 55 immediately
(black cover during load); reload-suite intermittently wedges ->
watchdog stock, recover via takeover start. ARM
`mod_source.so` sha256 `dc38ec17…`, `mod_ui_omarchy.so` `7db0fc63…`;
TV manifest verifies; temp captures removed. Report:
SOURCE-EVENTS-2026-12-16. Next gate: cold-boot bundle/arm + reboot
verification.

2026-12-15 runtime takeover left running on 192.168.178.87 (cold boot
and /conf not armed). Bundle
`/buffer/oa-takeover-20261215/native-replacement`, manifest HASH_OK.
Own supervisor 11356, openaurora 11360, nambroker 11347, dial 11351,
keepalive 11353, wdtfeed 9458, ir-blast 11363, audio broker 11365.
dropbear, telnetd and udhcpc on eth0 remain; stock aurora.elf, appmgr
and privserver are absent. wlan0 is down with a zero MAC and no
wpa_supplicant in this sample. Omarchy UI is the live skin. HDMI
source types 17/18/19 select S_INPUT indexes 0/1/2 and kernel ids
12/13/14 (conn +0x20 0x0c/0x0d/0x0e, repeated for 17 and 18). Audio
companions 37/38/39. Volume key reached audio volume 52; mute key
logged speaker mute 1 then 0 then 1 and the route stayed type 17.
Panel pixels, PQ, idle-present skip on the live log, audible mute,
intro colour (rcB7 errno=2 on all 126 frames) and the HDMI1 “Steam
Deck” CEC name are not closed. oa_dummap is Loading; do not rmmod it
or load another module. Report: FULL-TAKEOVER-2026-12-15.

2026-12-15 offline full-set takeover preparation (TV-state claim
superseded by the paragraph above): added
own `oa-dial` (DIAL dd.xml/SSDP/remote keys -> control socket), `oa-bwl`
BWL service in `oa-nambroker` for the PRIVSERVER endpoint (real backend
uses WEXT/sysfs without disturbing existing WiFi; real WPA connect/WPS
returns ENOTSUP), own `oa-keepalive.sh` preserving SSH/telnet/DHCP/wifi
(DHCP renewal fixed 2026-12-18: oa-udhcpc.sh records lease expiry,
keepalive renews inside the last eighth of the lease — previously
no renewal existed and the lingering stock default.script shell
also false-matched the udhcpc-running check; verified on-TV, lease
864000 s from FritzBox; cold-boot address race also fixed same
day (stock udhcpc can bind a wrong lease before MAC repair —
FritzBox pinned .133 and NAKed .87 REQUESTs; oa-dhcp now tries
INIT-REBOOT for .87 first and declines wrong offers, keepalive
re-requests whenever the interface IP != .87, and the owner set
a FritzBox fixed lease MAC->.87; verified reclaim on-TV after
cold reboot 2026-12-18, gate full/ok). Same day the busybox udhcpc invocation was
replaced by our own oa-dhcp client (tools/boot/oa-dhcp.c, raw
AF_PACKET DISCOVER/REQUEST since 2026-12-18 PM — UDP died
ENETUNREACH with no address on eth0; busybox-compatible script
env; host protocol test check-oa-dhcp + live FritzBox ACK
verified). Remaining stock-exe
userspace: PID 1 busybox init (signed chain), busybox sh as script
interpreter, and dropbear SSH — owner disposition 2026-12-18:
KEEP as documented exception (access service launched/keyed by
our keepalive, like init it is platform infrastructure; telnet
access is already our own oa-telnetd). Reaffirmed same day after
feasibility check: the TV ships no libcrypto/libssl/libssh at
all (dropbear v2024.86 is static/self-contained), so an own SSH
server would mean hand-rolled X25519/Ed25519/cipher crypto +
full SSH protocol or externally cross-built OpenSSL/libssh2 —
disproportionate and lockout-prone; disabling SSH would break
the tvssh workflow. PID 1 busybox init likewise cannot be
replaced without patching the signed boot chain (forbidden,
same class as stock kernel drivers). Honest criterion, stated
without redefinition: every vendor product daemon/service is
ours and no stock aurora/appmgr/privserver/vendor service
remains; the only stock exes left are platform runtime (init,
busybox sh) and the dropbear access exception),
privacy blocks, `oa-supervise --no-fallback` + optional own watchdog feeder,
and full-kill/start/status/restore in `takeover-full.sh` (stock vendors killed
except explicit keep list init/dropbear/telnetd/udhcpc/wifi; NAM+BWL broker,
DIAL, keepalive and native supervisor started). Native config enables
`source.enable=1`, autoloads network/bluetooth and selects Omarchy; ui_omarchy
zaps channels through OA_SVC_SOURCE.select_type(0)+OA_SVC_TUNER(handle) and
adds Inputs/Channels screens (ProgramUp/Down, Aux, KeyChannels 0xF1) while
keeping digits 1..5 workspaces; bundle includes new files and kernel
oa-viu/oa-dummap load remains. Offline evidence: new tests oa_dial/oa_bwl/
oa_keepalive/supervise/ui_skin pass; full host `make check` rc=0; qemu harness
15/15 PASS including vendor libnpc `network_bwl` client vs ARM broker and
full-set jail takeover (stock fleet killed, own services up, BWL/DIAL probes,
restore cleanup). Acceptance/native bundle rebuild/manifest checks pass (37
modules). No TV contact; cold-boot full-fleet activation, WiFi
connect/WPS hardware, Bluetooth/TA boundaries and VIU/KMS panel acceptance
remain open. Report: FULL-TAKEOVER-2026-12-15.

2026-12-15 offline Omarchy UI intro (TV untouched): replaced the
generated wordmark placeholder with the real upstream
last-horizon Eyes Wide intro. Source MP4 is kept at
`launcher/omarchy/wallpapers/last-horizon/01-eyes-wide.mp4`
(sha256 `38f32843783205876ce303c23419d306a51c25c0ad42ec601e9ca77db587aa82`);
`tools/re/make_wallpapers.py` converts it to `ui/wp0intro.h264`
(1920x1080@30 High@L4.0 yuv420p all-intra no B-frames, 165 frames,
5.5 s, sha256
`4bd73a9a2568ec08b7f7606c827d4dc77c2a026c6659969f3c38a4ead05c360c`).
`qemu-omarchy-drive.py` now stages `oa-introplay` + `oa-mockdev` and
runs under the jail sysroot; `sim_display` publishes display v2;
`--expect-intro-done` verifies boot-skip -> intro playing
(165 DP_SOURCE, transparent UI canvas) -> EOS `status=0` -> opaque
still wallpaper. `qemu-firmware-harness.py` 12/12 PASS including the
new `omarchy UI intro (jail env)` stage (evidence
`artifacts/analysis/qemu-firmware-harness/2026-12-15/ui-intro/`);
host `check-wp-intro` + `check-boot-screen` pass. TV not contacted
for this slice.

2026-12-15 kernel modules verified on stock TV: build recipe is
documented in `openaurora/tools/boot/kernel/README.md` (stock
`struct module` layout 0x200, init@+0xe8/exit@+0x1e8; historical
headers with KALLSYMS stripped from generated autoconf.h/auto.conf,
KPROBE_EVENT/TRACING/DEBUG_SPINLOCK off). Built modules match stock
`ntkndphdmi.ko` (section 0x200, patched relocs e8/1e8, exact
vermagic, no __versions). All six built modules (`oa-peekpoke`,
`oa-scan`, `oa-trace`, `oa-drmmaster`, `oa-dummap`, `oa-viu`) load
and unload cleanly on the set (md5-verified staging in
`/buffer/oa-ktest`, safe read-only/module probes only, zero oopses,
stock PIDs and uptime unchanged, staging removed); module names in
`/proc/modules` use underscores. `oa-viu` read-only oa-viuctl
info/conn/desc probes correct; `oa-dummap` valid-handle PHYS + phys
mmap verified (details below). `oa-dummap`
valid-handle PHYS is now verified on-TV after fixing the firmware
contract: vendor `drm_gem_object_lookup` takes `drm_file*` (not
`drm_device*`), vendor `struct file` stores `private_data` at +0xb4
(`drm_open` 0x8040dea0, `drm_read` 0x8040e19c), `drm_file->filp` at
+0x54, `f_op` at +0x14, `fops->open` at +0x30 (must equal
`drm_open`). Built module md5 `7f356f0e7354144fb020cbcb49fa0872`
(0x200 layout, init@0xe8/cleanup@0x1e8): 32x32 CREATE_DUMB handle=1
resolved `PHYS` phys=2c0a0000; `/dev/oa-dummap` mmap of that phys
readback 0 mismatches; non-DRM fd -> EINVAL, bad handle -> ENOENT;
rmmod clean, zero oopses, stock PIDs/uptime unchanged, staging
removed. A full `/proc/kallsyms` scan while `oa-viu` is loaded still
oopses the grep process in module kallsyms iteration; scans after
rmmod are clean. TV currently stock (Aurora 2222/1773, priv 1666,
no oa_* modules loaded).

2026-12-15 input switching (acc29): mod_source
select verified on-TV (type 17/18 logged, kernel
SRC_MODE_ChangeInput ret=1, _VIU_CheckReconnect +
NDP_ExtSrc_ChangeInput traced, HDMI PHY VPLT steps in). Panel
mux does NOT latch to VIU under fbdev topology (DP buffer
stretched stays); DTV-code submit latches mux with garbage
timing. drm_init=1 topology shows Deck immediately but hides
skin fb1 (KMS owns panel) — mod_display DRM-present rework is
the remaining blocker. Webcam (C920 on dev host /dev/video2)
now used for panel verification. Takeover running from
/buffer/oa-acc29 (manifest regenerated in place after atomic
mod_source installs). Kernel modules staged from
/media/sda1/oastage/.

2026-12-15 intro resolution + kernel modules (acc29): intro visible
playback SOLVED — root causes: helper word0=0xffffffff EINVAL'd
every submit (now KER state 9 SwDec default), in-probe pacing
dropped burst frames (now enqueue + paced SCHED_FIFO worker +
ring backpressure; skin-flow boot intro 381/381 submits, drop=0,
oa-full.log counters; owner panel: color test clip seen
full-screen). Kernel modules load on the vendor kernel
(oa-peekpoke/oa-scan/oa-trace in tools/boot/kernel/; __this_module
reloc patch init@+0xe8/exit@+0x1e8, vermagic exact). Takeover
start kernel-wipes fb0/fb1/fb2 stale planes. TV: takeover running
from /buffer/oa-acc29 (supervisor+stack+broker up; acc28 staging
deleted). Harness 11/11 PASS (takeover stage updated to full-kill
semantics). Quadrant crop read pending owner.

2026-12-13 intro/clock slice (acc24): 1 s clock tick on-TV verified
(present: egl 1/s, ~21 ms). wp_intro subprocess player implemented
but nvtvideosink wedges in NDAL3 DRM init under takeover in both
present modes (stock standalone reaches PLAYING/EOS; libgstlibav has
zero avdec_* elements) — 25 s watchdog added, still repaint verified
after child kill (owner saw HDMI1 through transparent fb1 meanwhile).
Boot net probe async + signature-skip landed; takeover log moved to
/buffer. TV restored stock + reboot-verified (Aurora 2212/1796,
oa_safe present). Staging /buffer/oa-acc24 left manifest-clean;
its mod_ui_omarchy.so (a9e9357d…) predates the watchdog build —
re-stage current module before reuse. WP-INTRO-VIDEO-2026-12-13.
Full host suite rc=0 (417 ok groups) for this slice.
BT bluetooth-scan 0/1 rc=0 on-TV (acc24/25; count 0, no advertiser
in range). Appsink helper probed dead (32-byte dmabuf descriptors,
ring wedge). TV stock restored/reboot-verified again after the
acc24/25 window (Aurora 2177/1775). Descriptor recovery (acc26):
word0 of the 32B metadata buffer points to a per-buffer struct
with plane VAs (+56/+60 valid in-process, +64 invalid); planes
are MFC-tiled, not raster — fb1 blit gave false-color artifacts
(owner-confirmed). Ghidra projects ghidra_gstomx/ghidra_nvtsink
created. Gradient dumps prove raster stride-2048 layout; CPU
reads race MFC in-place VA reuse (MB-mixed frames) — next route
is own DRM fill-ioctl programming from descriptor addresses.
TV stock restored/reboot-verified (1956/1775). Pad-probe replay
integrated (oa-introplay helper + display v3 set_renderer toggle):
380-frame clean EOS through skin, gradient visible on panel under
CPU present; 0xb7 EFAULT under EGL-stopped state remains (kernel
handler RE next). Owner: prototype = reference only. Stock
restored again after (2215/1774).

2026-12-11 Unicable persistence: per-slot update semantics wired
(oa_unicable_apply + editable screen rows, settings persistence).
Pinned by check-antenna-dialogs; full suite rc=0. ARM
mod_ui_vendor.so 2f7ca18b… (no on-TV evidence). GELUID-DIALOG update.
No TV operation.

2026-12-11 antenna tune-apply: Direct/Unicable/Diseqc doTune
sequences recovered (validity/configure/Fransat/timer outcomes);
common/antenna_tune.c + screen plan logging. Pinned by
check-antenna-tune; full suite rc=0. ARM mod_ui_vendor.so
241bdab5… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 manual tuning widgets: widget catalogue +
stringToFrequency/sendTuneCommand recovered; common/manual_tune.c
+ freq/fine/sym rows on the manual-search screen. Pinned by
check-manual-tune; full suite rc=0. ARM mod_ui_vendor.so d40c19cb…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 PasswordDialog: verification recovered (4-digit
auto-submit, dual-path compare, WRONG_PIN); common/password.c +
SCREEN_PASSWORD gating FTI/PIN-change. Pinned by check-password;
full suite rc=0. ARM mod_ui_vendor.so 1c02bded… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-11 live signal stats: SignalInfoWindow recovered
(getSignalParameters, clamp/change-only updates, 1000 ms poll);
common/signal_stats.c + Direct-mode stat rows. Pinned by
check-signal-stats; full suite rc=0. ARM mod_ui_vendor.so
edb0697c… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 tuner-index semantics: +0x22c0 is the ctor
InstallationType (navigator passes 5), mask-indexed verbatim;
InitDialog is a type-word dispatcher. oa_ant_init_dispatch pinned
by check-antenna-dialogs; full suite rc=0. ARM mod_ui_vendor.so
53165b6f… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 manual tune-apply: sendTuneCommand + freq validation
recovered (3-band gate, analog range, cable/sat fallthrough);
oa_manual_freq_outcome + screen wiring. Pinned by check-manual-tune;
full suite rc=0. ARM mod_ui_vendor.so a6b11deb… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-11 Unicable numeric editing: entry-box parse/clamp/pad
recovered; oa_ant_numeric_* + freq-slot digit entry. Pinned by
check-antenna-dialogs; full suite rc=0. ARM mod_ui_vendor.so
f43fbb15… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 fine-tune range: slidebar −64..64 recovered (config
word +0x28); oa_manual_finetune_clamp + screen clamp. Pinned by
check-manual-tune; full suite rc=0. ARM mod_ui_vendor.so 6da90ee9…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 InstallationType values: enum roles pinned from
call/switch sites; common/installation_type.c (names + SearchType
map). Pinned by check-installation-type; full suite rc=0. ARM
unchanged (common-only). GELUID-DIALOG update. No TV operation.

2026-12-12 settings.transponder v1+v2: SatTx+OAD service published
(held-list reads; gated write_all/flush/write_oad_all EROFS).
Pinned by check-settings-transponder; full suite rc=0 serially.
ARM mod_settings.so d4b64a81… (no on-TV evidence). GELUID-DIALOG
update. No TV operation.

2026-12-12 OAD transponder ops: add/set/remove/clear + SatOADTxTable
read/write recovered (no dirty touches); oa_transponder_oad_* ops
+ shared transponder_db. Pinned by check-transponder-db/info;
full suite rc=0 serially. ARM mod_settings.so 378a10b5…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 setSelectedSatelliteLNBId: sibling composition recovered
(first-LNB modify / add delegation; unicable w4 offset corrected
to LNB+0x58); oa_lnb_set_selected_from_config in common/lnb_db.
Pinned by check-lnb-db; full suite rc=0 serially. ARM
mod_settings.so 0ae0e351… (no on-TV evidence). GELUID-DIALOG
update. No TV operation.

2026-12-12 addLNB composition: helper asm-verified (gate, band
defaults, diseqc/unicable field copies); oa_lnb_add_from_config
in common/lnb_db. Pinned by check-lnb-db; full suite rc=0
serially. ARM mod_settings.so 726a8e8a… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-12 satellite LNB config setters: defaults + diseqc/
unicable append setters recovered; common/satellite_lnb_config.
Pinned by check-satellite-lnb-config; full suite rc=0 serially.
ARM test 08a62e86… (no on-TV evidence). GELUID-DIALOG update.
No TV operation.

2026-12-12 orbital LNB pairs: setLNBWithOrbitalPosition gate +
dedup append recovered; oa_lnb_orbital_* list in common/lnb_info.
Pinned by check-lnb-info; full suite rc=0 serially. ARM
mod_settings.so d395fc62… (no on-TV evidence). GELUID-DIALOG
update. No TV operation.

2026-12-12 tune-to-reference resolution: doTuneToReferenceTransponder
LNB resolution + scan statistics recovered; oa_satellite_resolve_
tune_lnb/scan_statistics in common/satellite_db. Pinned by
check-satellite-db; full suite rc=0 serially. ARM mod_settings.so
0ac26746… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 configure completed branch: diseqc selected-slot scan
paths asm-recovered; oa_satellite_configure_completed in
common/satellite_db. Pinned by check-satellite-db; full suite
rc=0 serially. ARM mod_settings.so f52b00e8… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-12 configureAntennaSettings legs: fresh clear+add and
selected-rewrite tail recovered; oa_satellite_configure_fresh/
selected_rewrite in common/satellite_db. Pinned by check-satellite-db;
full suite rc=0 serially. ARM mod_settings.so 887e72a6…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 TSEntry update ops: six update/query ops asm-recovered and
implemented in fastscan_defaults. Pinned by check-fastscan-defaults;
full suite rc=0 serially. ARM test d973e86d… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-12 TSEntry incomplete model: entry ctors/defaults, incomplete
filter, markServiceComplete asm-recovered; implemented in
fastscan_defaults. Pinned by check-fastscan-defaults; full suite
rc=0 serially. ARM test e3ec1943… (no on-TV evidence). GELUID-DIALOG
update. No TV operation.

2026-12-12 finder client updates: completion predicates, markAll,
incomplete-services decisions, linkage rows recovered and implemented in
fastscan_defaults. Pinned by check-fastscan-defaults; full suite rc=0
serially. ARM test a9de9612… (no on-TV evidence). GELUID-DIALOG update.
No TV operation.

2026-12-12 small finder surface: TSEntry ctors, lock-event decisions,
searched-LNB/FST-version stores, asm stub set recovered and implemented
in fastscan_defaults. Pinned by check-fastscan-defaults; full suite rc=0
serially. ARM test 43f8f0fc… (no on-TV evidence). GELUID-DIALOG update.
No TV operation.

2026-12-12 finder TSEntry lookup: getTSEntry/setCurrent first-match scans
recovered and implemented in fastscan_defaults. Pinned by
check-fastscan-defaults; full suite rc=0 serially. ARM test d33c5693…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 orbital LNB lookup + HEVC predicate: pair scan with west
negation and content/ext/type decision table recovered and implemented in
fastscan_defaults. Pinned by check-fastscan-defaults; full suite rc=0
serially. ARM test 0b0f25c3… (no on-TV evidence). GELUID-DIALOG update.
No TV operation.

2026-12-12 processFransatNIT: LNB-list gate, name override, modulation
code 2 recovered and implemented in fastscan_defaults. Pinned by
check-fastscan-defaults; full suite rc=0 serially. ARM test 13c75b7c…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 Fransat PMT leg: PMT/ECN matching, gate abort, TS-word
resolution recovered and implemented in fastscan_defaults. Pinned by
check-fastscan-defaults; full suite rc=0 serially. ARM test 1ef9844c…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-13 glyph correction: bar logo now renders the upstream tile (green
#9ECE6A + black spiral, full 15x15 grid from pulse/omarchy.png) and the
screensaver draws the OMARCHY block wordmark (omarchy_logo.txt) instead of
invented nested rects. Acc11 on-panel side-by-side matches upstream.

2026-12-13 CEC monitor6: Deck awake/mirroring + SCAN START cue; LA scan
found NO unicast ACK at all (LA15 broadcast excluded), rx 0. Hook restored+
verified, stock clean (1951/1774). Owner: Deck CEC enabled but set not to
react to TV suspend. Correction (owner): Deck is on HDMI 2, the tested
input all along — active-source theory withdrawn. Monitor6 run 2 (Deck
woken at screen-light, kept awake): still no unicast ACK, rx 0. Hook
restored, stock clean (1962/1774). Owner confirmed Deck screen was on
during the window — sleep/timing eliminated. Run 3 (soundbar on throughout,
owner watching YouTube): still no unicast ACK/rx — soundbar power also
eliminated; owner clarifies soundbar is optical-only (no CEC), so it was
never the LA4 ACK peer. Stock shared-owner probe (2026-12-13): controller
found, TV LA=0, cache completely empty (no seen peers), and 83-queries to
LA1-14 all driver_accepted=0 (Nov: LA8 accepted=1) — bus peer currently
silent either way; probe staging removed, stock untouched. Owner: Deck
recently moved HDMI1->HDMI2 (Nov cache PA1000 was HDMI1); HDMI1 is the
workstation host. Cache re-dump after owner input switches still empty.
Owner correction: Deck always used the official dock (adapter theory
withdrawn); owner also confirms official cable — cable theory withdrawn.
Remaining: HDMI2 port CEC line vs Deck OS CEC change. Port swap done
(Deck->HDMI1): cache STILL empty — port fault eliminated; Deck-side CEC
inactive now (owner: TV no longer wakes with Deck either). CEC acceptance
blocked on Deck-side CEC behavior, not TV/remplacement. UPDATE same day:
CEC back — cache LA4/PA1000/Steam Deck seen again; monitor6 scan ACKed
LA4 poll+queries (tx6) but replies still rx0. Hook restored, stock clean.
Stock shared-query re-check: LA4 83/46/8f all driver_accepted=1, cache
pre-populated from Deck announcement; reply payloads uncaptured by any
method (evidence ceiling without bus hardware). HAL diagnostics acc14-16:
network BrcmInit daemon-status rejection (-EBADMSG distinct from transact
-EIO), bluetooth ops_enable rejection (-EIO distinct from load -ENODEV)
despite bsa_server/privserver daemons running since boot. Next: firmware
recovery of stock BWL/BSA init sequences (Ghidra), not blind retries.
UPDATE acc17: BT open FIXED — ops cb offset was +0x98, firmware +0x9c
(@0x7cfebc asm), plus missing BSA_MgtOpen mgmt-channel open (path /tmp/,
cb +100, x5) before OpsEnable; on-TV MgtOpen+OpsEnable now accepted,
failure moved to BSA_DiscStart -EIO. WiFi: wire format/client name match
stock exactly, no pre-sequence exists; BrcmInit rejection + failed Up
probe consistent with privserver session already owned by stock boot
init — likely cold-start-gate proof only. Dumps: analysis/wifi-bt-init-2026-12-13.
UPDATE acc18: raw BSA_DiscStart status = 200 (server reply). bsa_server
bsa_sv_disc_hdlr accepts disc word0 (duration) only 1..48; our 0/0x8c
both invalid -> 200. Module now maps both modes to stock constant 20
(COD/AI path). OWNER 2026-12-13: TV OFF-LIMITS for takeovers — HAL pass
paused, stock clean (2211/1769). Resume: acc19 on-TV DiscStart check.
Offline qemu UI harness added (tools/qemu-omarchy-drive.py, make
check-qemu-omarchy): ARM core+Omarchy under qemu-arm-static via
sim_display, emit-key driven, frames captured (home/inputs/menu verified
2026-12-13, analysis/qemu-omarchy-2026-12-13). Firmware-reference
tab_policy harness re-verified fresh (verify.cjs, 45 groups, rc=0).
Boot/start animation implemented (owner parity request): upstream
boot.js ported as common/boot_screen (pure script logic, host tests
mirror boot.test.js) + ui_omarchy painter (CRT/BIOS/systemd/typed
prompt/block wordmark/fade, scanlines, key-skip, net live probe),
Settings "Boot screen" row, saved state v6. Qemu-verified frames in
artifacts/analysis/qemu-omarchy-2026-12-13 (boot-*). Report:
OMARCHY-BOOT-SCREEN-2026-12-13. Full host suite + qemu check rc=0.
On-TV playback still gated on takeovers reopening.
TTF font engine added (owner request): common/ttf_font rasterizes
TTF/OTF (vendored stb_truetype, SFNT pre-validated) into EF41 views —
drop-in for all text consumers, 8-bit AA coverage. ui_omarchy uses
it when ui.omarchy.ttf(+_px) configured, bitmap packs otherwise.
Host tests + qemu ARM verified (analysis/qemu-omarchy-2026-12-13/ttf-*).
Report: TTF-FONT-ENGINE-2026-12-13. Follow-up: re-rasterize on
text-scale change instead of blit-scaling. ON-TV verified 2026-12-13
(acc21): TTF text + boot animation on panel; acc19/20 supervisor
fallbacks were boot-loop starvation (per-tick HAL probe + 360 blits/
frame) — fixed via probe cache, pre-rendered scanline bg, adaptive
tick, 20s cap, lazy first-paint start. Stock restored (2196/1765).
GL/EGL present implemented in mod_display behind display.renderer=egl
(default cpu): worker thread owns Mali window (firmware libmali via
EGL_PROBE_LIBS rpath), present waits completion ticket, CPU fallback
on any failure. ON-TV verified 2026-12-13 (acc22): worker ready,
partial presents 16-21ms, boot+home via GL, supervisor stable.
Transform-type presents not exercised. Stock restored (2149/1783).
Report: GL-PRESENT-INTEGRATION-2026-12-13. Preflight tooling added
(tools/tvpreflight.sh): static closure + read-only TV env checks, no
interference; first run GO with acc22 staged at /buffer/oa-preflight
(stock 2196/1765 untouched). Owner: non-interfering TV tests OK;
takeovers still halted pending explicit go.
Also: /buffer fills fast with 1920px wallpaper stagings — clean superseded
staging dirs (hit 100% during acc16). WiFi/BT HAL surface:
network-scan/bluetooth-scan control commands added (bounded polls,
host-verified ENODEV paths); acc13 bundle staged at
/buffer/oa-acc13-20261213, HAL pass awaits owner start signal.

2026-12-13 CEC monitor5 TX+RX: LA scan found no unicast ACK (only broadcast
LA15 false-positive, fixed in script); rx still 0 despite Deck sleep/wake
cues that the owner confirmed were visible (quarter-screen pre-stock).
Hook restored+verified, stock clean (2206/1813). Next attempt: Deck
awake/mirroring during scan, or verify Deck CEC settings.

2026-12-13 CEC first-opener executed x2: acquire proven again (open 1),
60s RX windows both empty (rx 0) despite owner Deck sleep/wake timing —
cause unresolved (timing vs raw-RX init). Original hook restored+verified,
stock reboot-verified (2198/1735), stagings removed. Next attempt should
pair TX announce/query (boot5-proven ACKs) with capture, not passive-only.

2026-12-13 CEC first-opener prep: fixed-window RX monitor bundle staged at
/buffer/oa-cec-first2-20261213 (tar 829ea7b0…, verified; hook NOT installed,
stock hook c3943712… unchanged). Runbook in TAKEOVER report; execution needs
owner-authorized boot window with Deck sleep/resume inside 60s capture.

2026-12-13 screensaver: idle-triggered logo+clock saver (state v5 saver_idle_idx,
menu start + key dismiss, settings cycle row; aquarium fractal mode not
implemented). Longpress test covers cycle/menu/dismiss rc=0, full suite rc=0,
ARM d1bcd134…. Bundle restaged at /buffer/oa-acc9-20261213 (a995e235…, verified,
not started).

2026-12-20 Catppuccin plasma deployed from dc085690, saver 379badd020c5….
Native loader preflight, 141/141 manifest verification and hot reload passed.
Core PID 4519 mapped the new inode and boot counters remained 0/0. Rollback
files are in /buffer/oa-saver-backup-dc085690/. TV visual acceptance remains open.

2026-12-20 Tokyo Night tunnel deployed from 4650b59b, saver 117176cdd154….
Native loader preflight, 141/141 manifest verification and hot reload passed.
Core PID 4519 persisted and boot counters remained 0/0. Rollback files are in
/buffer/oa-saver-backup-4650b59b/. TV visual acceptance remains open.

2026-12-19 screensaver review and deployment:
UI-SAVER-REVIEW-2026-12-19 corrects plate fading and mesh draw order, starts
effects at elapsed activation time and preserves exit fades under repeated keys.
Real saver DSO/UI reload/display/Mesa tests and sanitizer pass; three ARM DSOs
build, symbol audit passes, and the ARM saver DSO passes under qemu. The host
menu/key scenario passes after restoring the wallpaper picker's dropped dimming
row (13 entries in 12 slots; now WP_COUNT + 3) and correcting stale test inputs.
Owner-requested incremental deploy from 6010bf8a installed mod_saver
2dcfd6098b8e…, mod_display 30b52fd45d59… and mod_ui_omarchy 5bbdfc0a9d96…
under /buffer/openaurora/modules. Separate hash checks, native loader preflight,
atomic inode replacements and full manifest 124/124 verification passed.
stop-batch ui_omarchy/ui_engine -> reload saver/display/ui_omarchy -> start-batch
ui_engine/ui_omarchy restored the ready skin without reboot (same core 5303,
supervisor 1777, feeder 2742; native stage full, no stock Aurora, counters 0/0).
MCP captures verify theme-0 globe layering under the wordmark/clock, active saver
reload and Exit2 return to home (HDMI 1 / volume 60 labels unchanged). Staging
removed; rollback backup /buffer/oa-saver-backup-20261219-6010bf8a retained.
Evidence: artifacts/analysis/ui-saver-deploy-2026-12-19. Cadence/quality,
all other themes/stages, fade timing and these binaries' cold-boot acceptance
remain open. The initial implementation hashes below are historical.
Offline object extension: UI-SAVER-OBJECTS-2026-12-19 adds a pyramid, procedural
duck, licensed Utah teapot, torus and trefoil knot with continuous mesh morphs,
twist/explosion/tumble/squash. Real DSO, model invariants, Mesa preview,
sanitizer and ARM/qemu checks pass; isolated build is build-tv-v3/saver-objects.
Deployed saver 5d135f715216… from 842fe635. Native preflight, 124/124 manifest
checks, hot reload, pyramid capture and Exit2 dismissal passed. Core PID 5303
and counters 0/0 persisted. Rollback at /buffer/oa-saver-backup-842fe635/.

2026-12-19 screensaver: procedural realtime saver, first in
mod_ui_omarchy, then split into reloadable mod_saver (4325a19e…,
ui.saver service; ui_omarchy efc9678e… does lookup+release per paint
so saver hot-reloads between frames — verified: reload ok, animation
continues; absent module falls back to wordmark+clock). Replaces the
Blender h264 loops. Decode path measured ~12fps
with torn copies (MFC desc-VA reuse race under free-run decode; validity
sampler averaged the 2048 stride padding). An EGL dmabuf-carveout video
layer was built in mod_display (cc810969…)/scene_gles (receiver thread,
phys-mmap upload, ack backpressure, fade) and verified coherent, but the
saver no longer spawns introplay, so that path is dormant. Procedural:
per-theme canvas shapes (orbs/rings/bobbing discs/falling blocks/wave
bars/motes/clouds) + bitgrid wordmark + clock, 700ms fade-in / 550ms
fade-out, Netflix button (rc39) triggers, idle/menu unchanged. Verified
on-panel (theme0 orbs, theme1 rings, fade captures); theme restored to
last-horizon after testing. wp*saver.h264 assets remain in bundle unused
(~5MB; all-intra re-encodes). introplay REVERTED to 95ea1c47 (hash
a9a75408…, byte-identical to the previously deployed build): the
queue/sampler/invalidate changes broke the boot intro (1 frame, stall;
blocking-queue variant also failed), revert restores intro (94 frames,
93 submits verified). Dormant EGL video layer remains in display.
mod_saver initially shipped without -lm: takeover preflight failed
every cold boot (undefined sinf/sqrtf/sincosf in the bare loader
child; runtime dlopen resolved them via the core's libm), burning all
gate strikes within minutes. Fixed by linking libm; tests/
check_module_symbols.py now audits per-module DT_NEEDED closures at
bundle-build time (negative-tested: broken saver flagged), and
takeover-full/boot logs append across boots instead of truncating.
Audit is version-aware: saver tunnel used powf@GLIBC_2.27 (TV libm is
2.23) which passed name-only audit but failed TV preflight; replaced
with polynomial perspective and the audit now checks symbol versions.
Suspend/resume black-fills both fb frames (opaque alpha; FBIOBLANK is
EINVAL on ntk fbdev) so no stale/noise frame scans out across the
transition. Display updates hot-reload without reboot via:
stop-batch ui_omarchy ui_engine -> reload display -> start-batch
ui_engine ui_omarchy (single reload is refused while ui_engine holds
the display service).

2026-12-13 acc12 run: menu/saver/weather/mono all verified on-panel in one
recorded pass (artifacts/analysis/omarchy-acc12-20261213/ incl. rec.mp4);
stock reboot-verified (2184/1754), staging removed. Owner audibility
attestation recorded 2026-12-13: never noticed an audio drop except during
reboots (expected) — subjective soundbar confirmation closed at that level.

2026-12-13 acc8 run: live weather verified on-TV (5° partly cloudy, wget
fallback added to lua_skin fetch + http default endpoint; TV has no curl
and busybox TLS fails). Logo menu/Lua widgets/wallpaper all work post-fix.
Stock reboot-verified (2232/1794), staging removed; /buffer had filled to
100% from superseded stagings (cleaned). Subjective audibility attestation
still not recorded.

2026-12-13 weather widget: lua/omarchy.lua fetches Open-Meteo via oa.fetch
into a cached weather pane (temp/cond/range, TTL 3600, stale-on-error;
integer-tenths state). ui_lua fixture test rc=0 (12°/rain/min9/max16),
full suite rc=0. Acceptance bundle restaged at /buffer/oa-acc7-20261213
(tar ff81c143…, verified, not started) for on-panel capture.

2026-12-13 acc6 execution: menu/lua-widgets/wallpaper verified on-panel
after two fixes — MAX_MODULES 32->64 (37-autoload bundles truncated lua/
navigation) and 1920px wallpaper blit + 30s supervisor heartbeat (per-frame
blit_scaled cost 1.6-3.2s tripped 5s heartbeat at logo menu). Evidence in
artifacts/analysis/omarchy-acc6-20261213/. Stock reboot-verified, staging
removed. SSH wrappers now disable ControlMaster explicitly. Audibility
subjective attestation still open.

2026-12-13 mono run + logo/wallpaper slice: mono bundle ran on-panel
(mono-home capture; VOL-slot drop defect found+fixed via widened slot +
text_fit_permille). Bar logo glyph corrected to reference hollow nested
rects; logo OK opens Omarchy menu (Walker/Themes/Wallpaper/All settings/
About; widget-only entries deferred to Lua panes); wallpaper state v4 with
picker/dimming and bundle-generated OAI1 assets. Acceptance3 staged at
/buffer/oa-acceptance3-20261213 (tar 0f5e0956…, verified, not started).

2026-12-13 monospace pack: CaskaydiaMono rasterized to EF41 (tools/re/
make_mono_pack.py -> ui/mono_font.bin 957d20df…, 3 records 20/28/42px);
ui_omarchy gained ui.omarchy.font_* override (vendor fallback untouched);
acceptance conf selects it. check-font-mono rc=0 (uniform advances via real
loader), full suite rc=0. Mono acceptance bundle staged at
/buffer/oa-acceptance2-20261213 (tar 6ee9bb3d…, manifest+--check PASSED),
not started.

2026-12-13 acceptance run executed: network/bluetooth started (v6/v2
services; config-driven state, libbsa lazy — no HAL op invoked), CEC
supported=1 enabled=1 but acquire failed clean (ENOENT, open 0) as predicted,
Vol+ overlay captured on tvrec (Volume 52%, HAL-accepted; programme audio
was TV broadcast via soundbar, subjective audibility not separately
attested), Text size full cycle on camera. Restore ok except optical
(sticky, reboot-cleared); stock reboot-verified (1808/2329), staging removed.

2026-12-13 acceptance bundle staged: /buffer/oa-acceptance-20261213 (tar
625d6cf2…, 69-entry manifest + on-TV --check PASSED incl. network/bluetooth,
38 OK; not started). Blocked on owner programme-audio + start signal for the
audibility/Gate queries run.

2026-12-13 acceptance prep: openaurora-acceptance.conf (network/bluetooth
autoload, cec.enable=1 sub-gates off; takeover acquire expected to fail
cleanly per first-opener findings), network+bluetooth added to
FULL_REPLACEMENT_MODULES (37), checker accepts cec on-acceptance. Acceptance
bundle assembled host-side rc=0, not staged. Full suite rc=0.

2026-12-13 third takeover executed (recorded): tvrec caught the Volume 54%
overlay + Text size Large 115% frames and full 115/130/90/100 cycling
(logs+state); Vol+ HAL-accepted (54). Audio was playing via soundbar (owner
note: TV volume not level-relevant there); no explicit audibility
confirmation recorded. Restore ok incl. optical; stock reboot-verified
(2189/1778, fb1 1920x2160), staging removed. Evidence:
artifacts/analysis/omarchy-run3-20261213/.

2026-12-13 third staging: HEAD 90e068e5 bundle at /buffer/oa-omarchy-run3-20261213
(tar 2c9a9e94…, manifest + on-TV --check PASSED, not started). Next authorized
run: tvrec.py across Vol+ (owner audibility + programme audio) and Text size
cycling, then restore/reboot-verify. Blocked on owner go-ahead.

2026-12-13 text scale implemented: state v3 (3156-byte blob, v1/v2 migrated),
scaled-blit text at 900/1000/1150/1300 permille, Settings Text size row;
longpress test cycles all values + reload persistence rc=0, full suite rc=0,
ARM mod_ui_omarchy 623a13cd…. Blocky bitmap scaling (functional, not glyph
parity). No TV operation; takeovers predate it.

2026-12-13 second takeover executed: Settings rows verified on-TV (Hidden
apps 1 render + show/reset logs, state order 0 hidden 0; captures in
artifacts/analysis/omarchy-takeover2-20261213/). One Vol+ accepted by HAL
(cache 52; from unknown-cache 50+2 fallback) — audibility itself still
needs owner listening confirmation with programme audio. Restore ok except
optical (sticky, reboot-cleared); stock reboot-verified (Aurora 1785/2208,
fb1 1920x2160), staging removed. See TAKEOVER-STAGED-OMARCHY report.

2026-12-13 second staging + volume diagnosis: bundle at f820f14f staged at
/buffer/oa-omarchy-20261213 (tar 8e8b6aad…, manifest + on-TV --check PASSED,
not started). Volume '--' is contract-correct (get_volume = last accepted,
-1 unknown; m_volume=0 sentinel unresolved so no seeding; amp/mixer scales
differ) — audibility needs a real Vol key + owner listening in the next
authorized run. See TAKEOVER-STAGED-OMARCHY-2026-12-12 second-staging section.

2026-12-12 Omarchy settings rows: Hidden apps + Reset order added to native
Settings (snapshot sys_all), wired to state-v2 order/hidden; text scale
remains unimplemented (no scaled text path). Longpress socket test extended
rc=0, full suite rc=0, ARM mod_ui_omarchy 7d270e30…. No TV operation since
the executed takeover below.

2026-12-14 Omarchy vendor junk hidden by default + own apps: state v7
junk_seeded seeds loaded vendor launcher.db apps into hidden[] once
(nothing deleted; Settings > Hidden apps unhides); own-app tiles from
oa_own_apps.map (path programs only), app_launch own-map-first direct
spawn, vendor NAM map fallback intact. Host suite rc=0, qemu frame
verified (dock TV/Sources/Apps/Settings/About), ARM acceptance bundle
rebuilt locally with oa_own_apps.map (37 modules). Also fixed
pre-existing display-v3 test lag (version asserts/initializer/status
string) blocking the full suite.
On-TV acc27 (2026-12-14): junk seeding + mono font verified on panel
(19 hidden, Apps shows only Show hidden (19); captures in
artifacts/analysis/omarchy-acc27-20261214/). acc26 first attempt used
the native conf by mistake (proportional font, intro never started —
forced ui.omarchy.wallpaper=wallpaper broke intro asset matching);
both confs fixed. Intro on acc27: helper clean 380-frame EOS but
panel black — root-caused offline as FR2IP sub-input stale from the
omi era (decoder dmabufs bit-exact; DisplayInit-once semantics).
Reset attempts (word0=0-first, PRE14, subnext, warm-up, combos)
all failed on-panel (ghost/green/static); full-kill takeover
clears the ghost standalone but DP main-latch then falls back to
HDMI (skin first session = static). Interim: intro OFF by default
in both confs, helper defaults no-prime/native. Harness 11/11
PASS. Restore must reboot:
appmgr never respawns after SIGKILL (run.sh do_wait, no respawn loop;
aurora-fed watchdog defeats wdtctl arm); takeover-full.sh restore now
ends in reboot -f, verified (fresh stock, client rc=0).

2026-12-12 takeover executed (owner "Start it"): staged omarchy bundle ran
on the panel — skin active omarchy ready, home/menu/arrange fb1 captures
confirm native UI + long-press (tile menu log, arrange swap+cancel, SELECT
Netflix on release). Restore ok (optical/OPU), fb1/oa_fail leftovers handled
via rm + reboot -f; stock verified after reboot (Aurora 2348/1772, fb1
1920x2160, flags clean, full appmgr/browser stack; blank OSD = video plane).
Staging removed. Audibility/tuner/CEC/PVR/cold-boot still unverified.
See TAKEOVER-STAGED-OMARCHY-2026-12-12 execution section.

2026-12-12 takeover staged (not started): fresh ARM omarchy-profile bundle
(HEAD b5c31a27; core 7dda6036…, omarchy c692ae26…) staged at
/buffer/oa-omarchy-20261212/omarchy-replacement via tvscp; tarball
276da5ff… and 67-entry manifest verified on-TV in separate connections;
on-TV --check PASSED (36 modules). Staging caught a real defect: mod_settings
missed satellite_lnb_config.c + $(LIBM) (host --check FAILED was this, now
PASSED; ARM mod_settings bf529757…). Stock untouched: Aurora 1928/1763,
fb1 1920x2160, oa_safe present, oa_fail absent. Runbook in
TAKEOVER-STAGED-OMARCHY-2026-12-12. Full suite rc=0.

2026-12-12 Omarchy long-press: ui_omarchy implements the snapshot tile
menu (600 ms hold -> Move/Hide/Cancel, launch on release, arrange snapshot/
save/cancel, hidden show/show-all) with state v2 order+hidden lists
(v1 blobs migrated). New socket test check-ui-omarchy-longpress (real
settings module + dumped DB copy); full serial suite rc=0; ARM ABI3
mod_ui_omarchy c692ae26…, core 7dda6036…. No on-TV evidence.

2026-12-12 key_ex plumbing: engine forwards key kinds+timestamps via new
optional oa_ui_skin.key_ex (legacy PRESS-only preserved); ui_omarchy
forwards PRESS unchanged (superseded by the long-press entry above).
Owner flagged existing ui_omarchy details as
partly hallucinated — audit/re-derive against pinned upstream
piermark/omarchytv 556a9d95 (2.24.0) before more Omarchy feature work.
Verified: skin-selection + omarchy quiesce rc=0. No TV operation.

Owner reprioritization 2026-12-12: satellite support is secondary; the
modular UI/UX and native OmarchyTV skin are now primary, with the recreated
stock UI (`ui_vendor`) as fallback. AGENTS.md priority paragraph updated.
Skin selection already exists (`core/skin.c` vendor-fallback machine,
`skin` control command, `ui.skin` config); `ui_omarchy` is a native
5-screen shell over `ui_engine`. No TV operation for this note.

2026-12-12 bouquet name query: per-bouquet vs selected fallback ladder and
eclipse/static name resolution recovered and implemented in
fastscan_defaults. Pinned by check-fastscan-defaults; full suite rc=0
serially. ARM test 9b4174fc… (no on-TV evidence). GELUID-DIALOG update.
No TV operation.

2026-12-12 bouquet selection predicates: Fransat mode matrix + Tivibu
4K rule + update gating recovered and implemented in fastscan_defaults.
Pinned by check-fastscan-defaults; full suite rc=0 serially. ARM test
07e1b329… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 processFransatBAT flatten: ECN clear+counter reset+verbatim
append recovered and implemented in fastscan_defaults. Pinned by
check-fastscan-defaults; full suite rc=0 serially. ARM test d97565d7…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 threadMain bouquet branch: Fransat/Tivibu processed-flag
asymmetry recovered and implemented in fastscan_defaults. Pinned by
check-fastscan-defaults; full suite rc=0 serially. ARM test df24c963…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 home-frequency predicates + bouquet name: Polsat/Tivibu
tolerance scans and queryBouquetName copy semantics recovered and
implemented in fastscan_defaults. Pinned by check-fastscan-defaults;
full suite rc=0 serially. ARM test edc8f2c3… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-12 ECN accessors/searches: descriptor byte layout + collect-all
searches asm-recovered and implemented in fastscan_defaults. Pinned by
check-fastscan-defaults; full suite rc=0 serially. ARM test 6d179518…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 BAT builders/clears: Fransat/Tivibu build+clear semantics
asm-recovered and implemented in fastscan_defaults. Pinned by
check-fastscan-defaults; full suite rc=0 serially. ARM test 3e0ce646…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 finder constructor defaults: ctor scalar defaults + wiring
recovered; oa_fastscan_finder_state_init implemented. Pinned by
check-fastscan-defaults; full suite rc=0 serially. ARM test 87d9c32e…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 Fransat linkage/mark gating: mark-complete scans, linkage
append/row, initialise chain recovered and implemented in
fastscan_defaults. Pinned by check-fastscan-defaults; full suite rc=0
serially. ARM test 6b300c10… (no on-TV evidence). GELUID-DIALOG update.
No TV operation.

2026-12-12 parse variants: Polsat parse + Fransat/Tivibu row builders
asm-recovered and implemented in fastscan_defaults. Pinned by
check-fastscan-defaults; full suite rc=0 serially. ARM test 8ae3b8b2…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 parse-from-SDT/FST: entry-building transforms asm-recovered and
implemented in fastscan_defaults; initialise thread leg documented. Pinned
by check-fastscan-defaults; full suite rc=0 serially. ARM test e0be81aa…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 finder completion/FST/SDT: completion sub-legs, FST version
range + broadcast semantics, SDT branches recovered and implemented in
fastscan_defaults. Pinned by check-fastscan-defaults; full suite rc=0
serially. ARM test d7a5b586… (no on-TV evidence). GELUID-DIALOG update.
No TV operation.

2026-12-12 threadMain timeout/SDT: timeout selector + SDT version decision
asm-recovered and implemented in fastscan_defaults. Pinned by
check-fastscan-defaults; full suite rc=0 serially. ARM test 57f3996f…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 threadMain inner dispatch: msg-type/gate/acceptance/exit
decisions asm-recovered and implemented in fastscan_defaults. Pinned by
check-fastscan-defaults; full suite rc=0 serially. ARM test f50a5a85…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 finder thread lifecycle: addService append modeled; thread
legs documented (terminate msg/queue, wait thread, threadMain timeout
loop); setNITFilter/lockInProgress empty stubs. Pinned by
check-fastscan-defaults; full suite rc=0 serially. ARM test d244461f…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 finder state surface: checkSiComplete/setters/SDT predicate
asm-recovered and implemented (oa_fastscan_finder_state). Pinned by
check-fastscan-defaults; full suite rc=0 serially. ARM test 68ea6a2e…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 LCN fallback selection: attempt ladder + nordig country gate
recovered and implemented in fastscan_defaults. Pinned by
check-fastscan-defaults; full suite rc=0 serially. ARM test 8e4ccc47…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 processNIT remaining legs: polsat step, LCN apply, push
condition recovered and implemented in fastscan_defaults. Pinned by
check-fastscan-defaults; full suite rc=0 serially. ARM test 548600fa…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 processNIT/TivibuBAT decisions: LNB gate, frequency window,
modulation code, getPolsatServiceRequired, Tivibu copy recovered and
implemented in fastscan_defaults. Pinned by check-fastscan-defaults;
full suite rc=0 serially. ARM test 8e83e9a5… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-12 useDefaultFransatServiceDetails decisions: ECN getters,
TS-word resolution, Service mapping asm-recovered; implemented
oa_fransat_use_default_details. Pinned by check-fastscan-defaults;
full suite rc=0 serially. ARM test 92ad5c4b… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-12 useDefaultServiceDetails decisions: name/flags/polsat-skip
asm-recovered; common/fastscan_defaults implemented (+mapType,
isFastScanNetwork). Pinned by check-fastscan-defaults; full suite
rc=0 serially. ARM test ffa2090f… (no on-TV evidence). GELUID-DIALOG
update. No TV operation.

2026-12-12 fastscan default preferences: setDefaultFastScanSatellite-
Preferences recovered + implemented (antenna/country/language branches).
Pinned by check-satellite-info; full suite rc=0 serially. ARM
mod_settings.so 036cb9f3… (no on-TV evidence). GELUID-DIALOG update.
No TV operation.

2026-12-12 adder name-pool mechanism: resolved broken-in-build
(all pools 0x12f5cda, no relocs, plain append, live call graph);
DB/RW names stand. Docs-only correction. No TV operation.

2026-12-12 default transponder rows: 2085 rows extracted/validated
(non-GCC == saved DB except 1 TurkSat row, firmware kept);
generated common/default_transponders + installer. Pinned by
check-default-transponders incl. saved-DB probe; full suite rc=0
serially. ARM test 218fa882… (no on-TV evidence). GELUID-DIALOG
update. No TV operation.

2026-12-12 default table provider: dispatch + 71 satellite headers
recovered (28 DB-validated; GCC-only via RW table; ExpressAT/Thor
anomalies; name-pool question open); common/default_tables
implemented with caller-side adder hook. Pinned by
check-default-tables; full suite rc=0 serially. ARM test 3f218d7c…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 ApplicationServiceList satellite legs: isAny/remove
recovered (verbatim query return; reverse removal; getLNBConfigID
+0x18 quirk); common/app_service_list implemented, feeds cascade.
Pinned by check-app-service-list; full suite rc=0 serially. ARM
test 44abe520… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 lookupLNBForSatellite CA leg: conditionalAccess/
returnLNBConfigId message-post tail recovered (stock effectively
void; candidate delivered via AnyMessage only); implemented
oa_lnb_lookup_for_satellite_ca. Pinned by check-lnb-info; full
suite rc=0 serially. ARM mod_settings.so 68ec85ac… (no on-TV
evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 USALS city table: 29 entries recovered instruction-exact;
common/usals_city implemented; customLocation return-0 stub. Pinned
by check-usals-city; full suite rc=0 serially. ARM test 8d34981a…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 USALS site storage: lon/lat int tables (db_tables[28/29])
recovered; common/usals_db read/write. Pinned by check-usals-db;
full suite rc=0 serially. ARM test a50cb021… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-12 USALS angle: UsalsCalculator::calculate recovered
bit-exact; oa_usals_calculate in common/lnb_info. Pinned by
check-lnb-info; full suite rc=0 serially. ARM mod_settings.so
444e9cdc… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 makeLNBConfiguration: tuner-side 25-word field map
recovered; oa_lnb_configuration_make in common/lnb_db. Pinned by
check-lnb-db; full suite rc=0 serially. ARM mod_settings.so
3f5eb4d2… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 helper init composition: init/initLater read order +
gated fastscan blocks recovered; oa_satellite_helper_init/
fastscan_block over held lists. Pinned by check-satellite-db;
full suite rc=0 serially. ARM mod_settings.so 76485c45…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 swap reference + valid range: swap match/modify and
isInValidRange band/sym errors recovered; oa_satellite_swap_reference/
is_in_valid_range in common/satellite_db. Pinned by check-satellite-db;
full suite rc=0 serially. ARM mod_settings.so fecac8e7… (no on-TV
evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 composite satellite writes: writeSatelliteConfigurations
order/dirty semantics recovered; oa_satellite_write_configurations
in common/satellite_db. Pinned by check-satellite-db; full suite
rc=0 serially. ARM mod_settings.so 4e960b11… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-12 default satellite preferences: country-gated Turksat/
Thor slot defaults + fast-turn-on bool recovered;
oa_satellite_index_for_name/apply_default_preferences/fast_turn_on
in common/satellite_info. Pinned by check-satellite-info; full
suite rc=0 serially. ARM mod_settings.so c982a815… (no on-TV
evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 lookupLNBForSatellite core: orbital loop/candidate/
hooks asm-recovered; oa_lnb_lookup_for_satellite in lnb_info
(CA leg caller-side). Pinned by check-lnb-info; full suite rc=0
serially. ARM mod_settings.so 8f4c5082… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-12 removeSatelliteWithId cascade: asm-reconstructed
(selected/services/transponder error paths 5/9/10/0x11/0x12);
oa_satellite_helper_remove over snapshots. Pinned by check-
satellite-db; full suite rc=0 serially. ARM mod_settings.so
175a3ed1… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 selected-satellite slots: 16-slot prefs array + blob
format and remove-adjust loop recovered; oa_satellite_selected_*
pure model in common/satellite_info. Pinned by check-satellite-
info; full suite rc=0 serially. ARM mod_settings.so e2b0388c…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 transponder helper wrappers: satellite gate +
reference-removal cascade recovered; oa_transponder_helper_*
over snapshots. Pinned by check-satellite-db/info; full suite
rc=0 serially. ARM mod_settings.so af02dc28… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-12 satellite helper modify: validation leg recovered
(id-1 error5, dangling reference error4); oa_satellite_helper_
modify + find/get-with-id. Pinned by check-satellite-db/info;
full suite rc=0 serially. ARM mod_settings.so 26c2a341…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 transponder satellite collect: getTranspondersWith-
SatelliteId recovered; oa_transponder_count/collect_* in
common/transponder_info (helper cascades external, documented).
Pinned by check-transponder-info; full suite rc=0 serially. ARM
mod_settings.so 0281893e… (no on-TV evidence). GELUID-DIALOG
update. No TV operation.

2026-12-12 TransponderConfiguration ops: add/modify/remove/clear/
next-id + already-exists recovered (dead OAD scan in remove);
oa_transponder_list_* pure ops. Pinned by check-transponder-
info/check-transponder-db; full suite rc=0 serially. ARM
mod_settings.so cc76850a… (no on-TV evidence). GELUID-DIALOG
update. No TV operation.

2026-12-12 SatTxTable provider: record->info conversion and
read/write transaction semantics recovered; common/transponder_db
read/write. Pinned by check-transponder-db; full suite rc=0
serially. ARM test ddb7f4a0… (no on-TV evidence). GELUID-DIALOG
update. No TV operation.

2026-12-12 LNB defaults-for-satellite: getBand ranges + reference
transponder fetch recovered; oa_lnb_band_for_frequency +
oa_lnb_apply_defaults_for_satellite over transponder_info.
Pinned by check-lnb-info/check-transponder-info; full suite
rc=0 serially. ARM mod_ui_vendor.so 0b896517… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-12 int-keyed RF producer: cached-channel chain recovered
to ServiceList boundary (channelNumber key substitution, 0x11
default); oa_ts_channel_number in common/ts_address. Pinned by
check-ts-address; full suite rc=0 serially. ARM mod_ui_vendor.so
f3594682… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 network-type selection: getNetworkType validated set +
selectHelper masks recovered; oa_ts_network_type/select_helper_kind
in common/ts_address (concrete helpers absent from corpus).
Pinned by check-ts-address; full suite rc=0 serially. ARM
mod_ui_vendor.so f598daee… (no on-TV evidence). GELUID-DIALOG
update. No TV operation.

2026-12-12 RF inverse producer: TS->RF dispatch chain recovered
to MultiNetworkHelper; oa_ts_rf_from_address converter-inverse
producer (satellite LNB-id recovery). Pinned by check-ts-address
roundtrips; full suite rc=0 serially. ARM mod_ui_vendor.so
9030246d… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 TS dispatch consumer: getChannelConfiguration branch
order recovered; oa_ts_get_channel_configuration production
entry (terrestrial ex / satellite LNB fetch). Pinned by
check-ts-address; full suite rc=0 serially. ARM mod_ui_vendor.so
24566bc0… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 SatelliteConfiguration ops: add/modify/remove/clear/
next-id + with-id/name queries recovered (safe miss modeling);
oa_satellite_list_* ops in common/satellite_db. Pinned by
check-satellite-info/check-satellite-db; full suite rc=0 serial.
ARM mod_settings.so baeba150… (no on-TV evidence). GELUID-DIALOG
update. No TV operation.

2026-12-12 SatTable write + v2: transactional oa_satellite_db_
write_all + gated settings.satellite v2 write_all/flush (EROFS
while readonly). Pinned by check-satellite-db/check-settings-
satellite; full suite rc=0 serial. ARM mod_settings.so
7c1c28fd… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 settings.satellite v1: SatTable adapter published by
mod_settings (held-list read/at-index/id_at, error 7). Pinned by
check-settings-satellite; full suite rc=0 serial (parallel -j4
hits a plat_power_sync_stop timing race, passes standalone).
ARM mod_settings.so c4cf4cc7… (no on-TV evidence). GELUID-DIALOG
update. No TV operation.

2026-12-12 SatTable provider: NovoSatelliteInfo layout/defaults,
SatTable read and at-index error 7 recovered; common/
satellite_info + read-only satellite_db. Pinned by
check-satellite-info/check-satellite-db; full suite rc=0. ARM
tests d5fa7954… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 LNB satellite queries: satellite-id collect, tuner-
type getter and satellite-index fetch (with -1 fallback quirk)
recovered; oa_lnb_* helpers in common/lnb_info. Pinned by
check-lnb-info; full suite rc=0. ARM mod_ui_vendor.so
54f97ece… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 settings.lnb v2: gated write_all/flush published
(EROFS while settings.readonly=1; clean flush=1 no DB touch).
Pinned by check-settings-lnb; full suite rc=0. ARM
mod_settings.so 388c2eeb… (no on-TV evidence). GELUID-DIALOG
update. No TV operation.

2026-12-12 LNB write path: writeLNBTable transaction semantics
recovered; oa_lnb_db_write_all (clear+sync+insert, rollback on
error) in common/lnb_db. Pinned by check-lnb-db; full suite
rc=0. ARM mod_settings.so 66830d65… (no on-TV evidence;
settings.lnb v1 stays read-only). GELUID-DIALOG update. No TV operation.

2026-12-12 LNB table ops: ApplicationLNBConfiguration
add/modify/remove/clear/next-id/at-index recovered; oa_lnb_list_*
pure ops + dirty field in common/lnb_db. Pinned by check-lnb-db;
full suite rc=0. ARM mod_settings.so d7dc0c1a… (no on-TV evidence;
settings.lnb v1 stays read-only). GELUID-DIALOG update. No TV operation.

2026-12-12 satellite TS LNB fetch: converter @0xf0d2d0 fetch
semantics asm-verified (id=RF+0x20, w7=LNB+0x3c, miss=-1);
oa_ts_from_rf_details_lnb over a held snapshot. Pinned by
check-ts-address; full suite rc=0. ARM mod_ui_vendor.so
ecbe92f7… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-12 settings.lnb wiring: mod_settings publishes
settings.lnb v1 over common/lnb_db (held-list API, negative errno
on DB failure, vendor 0/6 lookup, no schema sync). Pinned by
check-settings-lnb; full suite rc=0. ARM mod_settings.so
70cb33bb… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 LNB SQLite provider: db_tables[25]=LNBTable binding +
read/template/lookup semantics recovered; read-only
common/lnb_db.c + error 0/6 lookup helpers. Pinned by
check-lnb-db/check-lnb-info; full suite rc=0. ARM
mod_ui_vendor.so f501a6f7… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-11 LNB helper fetch: getLNBWithId chain + 23-column map
recovered (TS word7 = m_satellite_id); column table in
common/lnb_info.c. Pinned by check-lnb-info; full suite rc=0. ARM
mod_ui_vendor.so 160cfe5e… (no on-TV evidence). GELUID-DIALOG update.
No TV operation.

2026-12-11 LNB fetch: NovoLNBInfo defaults recovered (band-type
freq words, +0x3c sentinel); common/lnb_info.c, TS word7 default
−1. Pinned by check-lnb-info; full suite rc=0. ARM mod_ui_vendor.so
1221a637… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 TS name mapping: packed designation formatting +
D/K/S/Z band/channel extraction recovered; oa_ts_from_rf_details_ex
(UK/fullband paths). Pinned by check-ts-address; full suite rc=0.
ARM mod_ui_vendor.so 45c6ea1f… (no on-TV evidence). GELUID-DIALOG
update. No TV operation.

2026-12-11 TS-address provider: fill chain recovered (EASI RF
details -> 4 converters + cable table); common/ts_address.c +
signal-screen config entries. Pinned by check-ts-address; full
suite rc=0. ARM mod_ui_vendor.so 7561d1c4… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-11 transponder delete: delete flow recovered (last-entry
refusal, confirm gate, removal paths); oa_tp_delete_action +
list Right-key arm/remove with persistence. Pinned by
check-transponder-edit; full suite rc=0. ARM mod_ui_vendor.so
3ba658b5… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 transponder edit: TransponderEditDialog recovered
(freq/pol/sym fields, save dispatch); common/transponder_edit.c +
SCREEN_TP_EDIT with settings-backed persistence. Pinned by
check-transponder-edit; full suite rc=0. ARM mod_ui_vendor.so
cd6a3678… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 satellite auto-search (subagent-integrated): progress
dialog recovered (builders, dispatch, result codes);
common/satellite_autosearch.c. Pinned by check-satellite-autosearch;
full suite rc=0. ARM mod_ui_vendor.so ba7e6615… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-11 antenna-dialog internals (subagent-integrated): Direct
timers/save, Diseqc per-port vectors, Unicable 7-slot model in
common/antenna_dialogs. Full suite rc=0. ARM mod_ui_vendor.so
b918fa40… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 antenna dialogs: Direct/Unicable/DiseqcSwitch structure
recovered (Direct mask, Diseqc port rows, Unicable labels);
common/antenna_dialogs.c + SCREEN_ANT_DIALOG. Pinned by
check-antenna-dialogs; full suite rc=0. ARM mod_ui_vendor.so
5ce548ee… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 channel-list USB: export/import flow recovered (gates,
Philips numbering, sync, reset-on-import); common/usb_channel_list.c
+ SCREEN_USB_OP (log-only destructive steps). Pinned by
check-usb-channel-list; full suite rc=0. ARM mod_ui_vendor.so
ea9794a0… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 clear service list: navmsg 0x4e flow recovered
(recording bail, two prompts, clear sequence); common/clear_services.c
+ SCREEN_CLEAR_SERVICES (log-only destructive steps). Pinned by
check-clear-services; full suite rc=0. ARM mod_ui_vendor.so
e75bf33e… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 Polsat transponders: navmsg 0x87 chain recovered
(edit-mode list, home-transponder feed); common/transponder_list.c
+ SCREEN_TRANSPONDER_LIST (config-driven). Pinned by
check-transponder-list; full suite rc=0. ARM mod_ui_vendor.so
9b529a84… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 SATCODX: navmsg 0x3f chain recovered (ready gate,
index-based upload/display dispatch); common/satcodx.c +
SCREEN_SATCODX. Pinned by check-satcodx; full suite rc=0. ARM
mod_ui_vendor.so 3711c7e9… (no on-TV evidence). GELUID-DIALOG update.
No TV operation.

2026-12-11 dual satellite cable: navmsg 0x3e chain recovered
(multi-tuner gate, SINGLE/DUAL, info texts, dispatch);
common/sat_cable.c + SCREEN_SATCABLE. Pinned by check-sat-cable;
full suite rc=0. ARM mod_ui_vendor.so 1e71d97e… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-11 antenna installation: navmsg 0x3c chain recovered
(type-word dispatch; ANTENNA_TYPE/VERSION gated rows);
common/antenna_type.c + SCREEN_ANTENNA. Pinned by
check-antenna-type; full suite rc=0. ARM mod_ui_vendor.so
95a942dc… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 satellite list: navmsg 0x3b SatelliteListDialog recovered
(columns, orbital/TP formatters); common/satellite_list.c +
SCREEN_SATELLITE_LIST (config-driven). Pinned by
check-satellite-list; full suite rc=0. ARM mod_ui_vendor.so
55ec0a79… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 satellite settings: SatelliteSettingsDialog recovered
(0xa6->0x3d chain, 4 gated rows, dispatch); common/satellite_settings.c
+ SCREEN_SATELLITE. Pinned by check-satellite-settings; full suite
rc=0. ARM mod_ui_vendor.so 0c461461… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-11 PIN change: CGV flow recovered (PIN gate results,
NEW/CONFIRM entries, atoi digit compare); common/pin_change.c +
SCREEN_PIN_CHANGE. Pinned by check-pin-change; full suite rc=0.
ARM mod_ui_vendor.so 936d6bce… (no on-TV evidence). GELUID-DIALOG
update. No TV operation.

2026-12-11 Fransat menu: FransatMenuDialog recovered (5 rows +
dispatch); common/fransat.c + SCREEN_FRANSAT. Pinned by
check-fransat; full suite rc=0. ARM mod_ui_vendor.so 2d5d5a23…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 TKGS settings: TkgsSettingsMenuDialog recovered (5 rows,
mode values, downloaded gate, dispatch); common/tkgs_settings.c +
SCREEN_TKGS. Pinned by check-tkgs-settings; full suite rc=0. ARM
mod_ui_vendor.so e7bface7… (no on-TV evidence). GELUID-DIALOG update.
No TV operation.

2026-12-11 first-time installation: FTI navigator recovered (PIN
gate, prompt variants, destructive OK); common/first_install.c +
SCREEN_FIRST_INSTALL (OK log-only). Pinned by check-first-install;
full suite rc=0. ARM mod_ui_vendor.so d3ec73d8… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-11 network search: NetworkInstallationMenuDialog recovered
(3 rows, satellite gate, dispatch 5/6/manual);
common/network_search.c + SCREEN_NETWORK_SEARCH. Pinned by
check-network-search; full suite rc=0. ARM mod_ui_vendor.so
6bc04780… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 auto search: AutoInstallationMenuDialog recovered
(4 items, ordering, SearchType dispatch); common/auto_search.c +
SCREEN_AUTO_SEARCH. Pinned by check-auto-search; full suite rc=0.
ARM mod_ui_vendor.so 6aa36b49… (no on-TV evidence). GELUID-DIALOG
update. No TV operation.

2026-12-11 installation settings: InstallationSettingsMenuDialog
recovered (standby search + dynamic channel update binary rows);
common/installation_settings.c + SCREEN_INSTALLATION_SETTINGS with
toggle+persist. Pinned by check-installation-settings; full suite
rc=0. ARM mod_ui_vendor.so 99cb526c… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-11 manual-search screen: SCREEN_MANUAL_SEARCH Box A rows
(all-present defaults); MANUAL_SEARCH / gated FINE_TUNE entries.
Frequency/slidebar/tuning deferred. Pinned by ui_settings_rows;
full suite rc=0. ARM mod_ui_vendor.so 9e256a11… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-11 fine-tune/manual catalogue: navigator gate (analog 0xff)
+ ManualInstallationDialog five boxes + initial-selection mapping
recovered; common/manual_search.c. Screen next slice. Pinned by
check-manual-search; full suite rc=0. ARM unchanged. GELUID-DIALOG
update. No TV operation.

2026-12-11 signal information: SignalInformationSelectionDialog
recovered (TS label formats, frequencyToString); common/signal_info.c
+ SCREEN_SIGNAL_INFO (placeholder TS values). WPS PIN leading-zero
flake fixed. Pinned by check-signal-info; full suite rc=0. ARM
mod_ui_vendor.so fa2ed14c…, mod_network.so a969f42e… (no on-TV
evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 paired-DB persistence: /conf/BTPairedDevicesDB.xml schema
+ COD mode predicate recovered; common/bluetooth_db.c + provider
load/save-on-pair. Pinned by check-bluetooth-db/provider; full
suite rc=0. ARM mod_bluetooth.so 525770f1… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-11 BT close ops: AvClose (0x2be retry×11) / HhClose+
SecRemoveDevice / device-remove recovered + implemented; provider
disconnect wired. Pinned by check-bluetooth-hal/provider; full
suite rc=0. ARM mod_bluetooth.so fd2ce3d3…, mod_ui_vendor.so
419c69f1… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 installation routing: DialogNavigator::
handleInstallationMenuResult recovered (navigate/navmsg/USB/busy
arms). oa_installation_menu_action() + tab-3 Select logging;
sub-dialogs deferred (no RF). Pinned by check-installation-menu;
full suite rc=0. ARM mod_ui_vendor.so d79fccbf… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-11 BT HAL: libbsa chain recovered through ICE wrappers
(DiscStart/SecBond/AvOpen/HhOpen params, discovery record + COD skip,
ops-enable). common/bluetooth_hal.c + OA_SVC_BLUETOOTH v2
(discovery/pair/connect; disconnect still -ENODEV). Pinned by
check-bluetooth-hal/provider; full suite rc=0. ARM mod_bluetooth.so
4a18da45…, mod_ui_vendor.so eb2bd942… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-11 BT select screen: OA_SVC_BLUETOOTH v1 provider
(config-driven prefs/lists, connect -ENODEV) + SCREEN_BLUETOOTH_SELECT
(Geluid BT / System DEVICE_SETTINGS entries, dynamic names). Pinned
by check-bluetooth-provider + settings tests; full suite rc=0. ARM
mod_ui_vendor.so 5414f17a…, mod_bluetooth.so 0e0b37be… (no on-TV
evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 BT select recovery: BluetoothDeviceSelectDialog mapped
(modes/prefs/paired list via EASI BT vt+0x38); EASIBluetoothInterface
vtable recorded. Screen+provider next slice. GELUID-DIALOG update.
No TV operation.

2026-12-11 cmd4 decode: CBServer cmd4 callback global has no writer
in aurora.elf/libs (dead path; acked+dropped in stock), FROST codes
recorded. Session stays local-call driven. GELUID-DIALOG update.
No TV operation.

2026-12-11 WPS session flow: type map corrected (1=PIN+generate,
2=PBC); WPS_Init 0x2c + WpsAbort 0x24; provider follows vendor order
(init -> connect) with session state. Pinned by
check-network-bwl/provider; full suite rc=0. ARM mod_network.so
1950ac4d… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 WPS connect replies: ByPb/ByPin reply CString copied to
caller buffer (Pb second string arg dropped by vendor writes);
signatures corrected behind OA_SVC_NETWORK v6. Pinned by
check-network-bwl/provider; full suite rc=0. ARM mod_network.so
9e623050… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 WPS session: BRCM_StartWPS type dispatch + PrivctrlBwl-
WpsAbort (0x24) recovered; provider session state behind
OA_SVC_NETWORK v5 (local-call driven, cmd4 decode deferred). Pinned
by check-network-bwl/provider; full suite rc=0. ARM mod_network.so
f0b4aa13… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 BWL event registration: CB server (COM.NVT.PRIVSERVER.CB)
onTransact cmds1-4 recovered; vtable slot-2 shim in common/network_bwl
behind OA_SVC_NETWORK v4 register_event, fake-libnpc dispatch pinned.
Full suite rc=0. ARM mod_network.so a4d03f7e… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-11 remaining BWL ops: link status/connected info/credential/
auth/disconnect/present/WPS/SetAp behind OA_SVC_NETWORK v3, byte-pinned
by fake-libnpc tests; full suite rc=0. ARM mod_network.so fc33725c…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 BWL client: PLAT_PRIVCTRL_BWL ops (Init/Up/Down/IsUp/Scan/
GetNum/GetResults/Connect) over libnpc in common/network_bwl;
OA_SVC_NETWORK v2 scan/connect/is_up, lazy Init+Up. Fake-libnpc byte
tests pin layouts; full suite rc=0. ARM mod_network.so f4a00237…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 WiFi HAL chain: dialog→NovoNetworkSettings→EASIWiFiInterface
→WiFiController/IceWiFiIF→ICE_WiFi*→PLAT_PRIVCTRL_BWL_*→CNPCPrivCtrl-
Client NPC transacts (BrcmInit 0x15/BwlScan 0x1c)→libnpc→stock daemon.
Next: BWL ops behind OA_SVC_NETWORK. GELUID-DIALOG update. No TV operation.

2026-12-11 WiFi HAL contract: NovoNetworkSettings vtable surface
recovered (selected-device pref, device array/count, dongle/WPS/
direct predicates); WiFiHelper daemon boundary deferred (no NDAL
wifi symbols). mod_network defaults now fall back to settingsDB
currents (selected 0, profile saved, wake-on 1). Pinned by
check-network-provider; full suite rc=0. ARM mod_network.so
e10f1a8b… (no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 EQ presets: hwprofile AudioSettings/EqualizerSettings
tables recovered (Music/Movie/Speech/Flat/Classic type-5 ints);
oa_eq_band_display returns real presets. Pinned by check-equalizer;
full suite rc=0. ARM mod_ui_vendor.so c6daf7fa… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-11 Netwerk tab + provider: catalogue (@0xe738cc, slot3 label
resolved from instructions) in common/network_dialog + resolver; new
mod_network (OA_SVC_NETWORK v1, config-driven, no HAL); ui_vendor
tab 2 completes the 0->1->2->3->4 chain. Pinned by
check-network-dialog/provider + settings tests; full suite rc=0. ARM
mod_ui_vendor.so f94a0c32…, mod_network.so bf3f7ee7… (no on-TV
evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 AI-sound modal: ids 1/7 edits gated by confirmation prompt
(latch + TV-source conditions from onRightLeftPress @0xe1b5e0);
arm/confirm/cancel implemented in ui_vendor, pinned by
ui_settings_text. ARM mod_ui_vendor.so 3490bb1c… (no on-TV evidence).
GELUID-DIALOG update. No TV operation.

2026-12-11 Equalizer + RESET: EQ catalogue (MODE + 5 bands −12..12,
USER-mode band edits) in common/equalizer_dialog; SCREEN_EQUALIZER
(mode persist, band edits; blob persist deferred); RESET runs modeled
reset. Tab 2 catalogue recorded, unimplemented (no WiFi provider).
Pinned by check-equalizer + settings tests; full suite rc=0. ARM
mod_ui_vendor.so 258917aa… (no on-TV evidence). GELUID-DIALOG update.
No TV operation.

2026-12-11 Installation tab: catalogue recovered (@0xd2a5cd, outer
predicate + 15 gated slots + appended item) in common/installation_menu
+ resolver; ui_vendor tab 3 (16-row nav, tab-4 labels). Pinned by
check-installation-menu + settings tests; full suite rc=0. ARM
mod_ui_vendor.so b6d49b0a… (no on-TV evidence). GELUID-DIALOG update.
No TV operation.

2026-12-11 System tab: showSubMenu map recovered; SettingsListMenu-
Dialog catalogue (12 buttons) in common/system_menu + resolver;
ui_vendor tab 4 (nav + 12 tab-3 labels). Tabs 2/3 clamp unbuilt.
Pinned by check-system-menu + settings tests; full suite rc=0. ARM
mod_ui_vendor.so 000b695a… (no on-TV evidence). GELUID-DIALOG update.
No TV operation.

2026-12-11 Advanced Sound sub-dialog: catalogue recovered (@0xe0ea24,
10 slots) in common/advanced_sound + resolver; SCREEN_ADVANCED_SOUND
(Select on ADVANCE_SETTINGS, structural paint, tab-2 texts, edit+
persist, lineout via audio_source v2). Pinned by check-advanced-sound
+ settings tests; full suite rc=0. ARM mod_ui_vendor.so 663783a8…
(no on-TV evidence). GELUID-DIALOG update. No TV operation.

2026-12-11 Geluid currents + editing: settings-service currents
(9 columns, validated) with centered re-render; Left/Right cycles
focused Geluid values (wrap) + persists; delay slider 0..250;
tab-bar focus sel=-2. Modal ids 1/7 + Select sub-dialogs deferred.
Pinned by ui_settings_rows/text; full suite rc=0. ARM
mod_ui_vendor.so 6bf182cd… (no on-TV evidence). GELUID-DIALOG update.
No TV operation.

2026-12-11 Geluid labels/values paint: 22 tab-filtered entries;
origins from shared row resources (values centered x=577 by shipped
font7 advance, "Uit" 48 reproduces fitted x=553); dut strings +
dated-DB currents. Pinned by ui_settings_text; full suite rc=0. ARM
mod_ui_vendor.so 1fe8abaf… (no on-TV evidence). GELUID-DIALOG update.
No TV operation.

2026-12-11 Geluid dialog: catalogue recovered (@0xe1a2f0, 14 slots) in
common/geluid_dialog + resolver; ui_vendor tab (Left/Right switch,
structural paint, 12-row nav). Labels/values deferred (no capture).
check-geluid + settings tests pass; full suite rc=0. ARM
mod_ui_vendor.so 063740fd… (no on-TV evidence). GELUID-DIALOG report.
No TV operation.

2026-12-11 lineout toggle surface: oa_audio_source_iface v2
set/get_lineout_headphone implements the ICE setter path (persist via
settings service, shortcut/teardown/mode-select/setup); CLI
audio-source-lineout[-state]. Pinned by check-audio-source +
check-control; full suite rc=0. ARM mod_audio_source.so 9753818b…,
app 6c750965… (no on-TV evidence). Geluid dialog UI remains open.
EARPHONE-EVENT17 update. No TV operation.

2026-12-11 event-17 setter runtime caller: JS nebula binding ->
NEBULA API -> Nebula facade -> NovoSoundSettings virtual -> EASI ->
ICE setter, fully recovered. Both paths end finished=1 (modeling
correct); no toggle surface in openaurora yet. ARM mod_audio_source.so
c96014cd… (no on-TV evidence; comment-only change). EARPHONE-EVENT17
update. No TV operation.

2026-12-11 event-17 plugin post-params(16): decoded (@0x78cc60..); gates
NTS/DTSVX off, DAP skipped (word18=5) on this set; wired and pinned.
Case-15 +0x48 fixed (word6). ARM mod_audio_source.so 1eb65eca…
(no on-TV evidence). Deferred: setter runtime UI caller (superseded
above: chain recovered). EARPHONE-EVENT17 update. No TV operation.

2026-12-11 event-17 flagA lifecycle: boot apply sets finished=1
(shortcut or full path); flagA-gated steps wired and pinned. ARM
mod_audio_source.so fe12ce73… (no on-TV evidence). Deferred: plugin
post-params(16), setter UI caller. EARPHONE-EVENT17 update. No TV operation.

2026-12-11 event-17 mute-arg byte: wired (main volume low byte, 0 at
defaults); setter recovered, flagA stays 0 (no caller). ARM
mod_audio_source.so 2ebb8b7c… (no on-TV evidence). EARPHONE-EVENT17 update.
No TV operation.

2026-12-11 event-17 flag globals: flagA = gb8LineOutFinished (setter
unported, stays 0); pair4 modeled (AudioStart clears it) with
plugout-else HP_Mute(0) pinned. ARM mod_audio_source.so fc2594df…
(no on-TV evidence). EARPHONE-EVENT17-2026-12-11. No TV operation.

2026-12-11 event-17 amp loops: count=1 on this set (live descriptor);
unconditional mute steps wired via audio.amp service and pinned.
Flag-gated HP steps deferred. ARM mod_audio_source.so b6b5a0c9…
(no on-TV evidence). EARPHONE-EVENT17-2026-12-11. No TV operation.

2026-12-11 event-17 post-params plugout: case-15 tweaks wired on the
captured pp block (gated pp_loaded), pinned by check-audio-source.
ARM mod_audio_source.so 0ddedf0c… (no on-TV evidence). Deferred:
plugin index 16, amp-mute loops. EARPHONE-EVENT17-2026-12-11. No TV operation.

2026-12-11 event-17 balance wired: boot order resolved (DB load wins;
defaults only on read failure), ice_vol/ice_bal modeled from config,
SetBalance step in vendor order pinned by check-audio-source. ARM
mod_audio_source.so 36d2db68… (no on-TV evidence). Deferred:
post-params, amp loops. EARPHONE-EVENT17-2026-12-11. No TV operation.

2026-12-11 MemberAccess volume mapping: m_volume -> UserPreferences+1000
(getVolume field); loader/setter show no zero substitution;
applyDefaults seeding order vs DB load unresolved. No code change.
EARPHONE-EVENT17-2026-12-11 update. No TV operation.

2026-12-11 volume loader trace: applyDefaults seeds +1000 (default 15);
getVolume returns +1000; loader shell has no zero substitution —
MemberAccess mapping unresolved. EARPHONE-EVENT17 update. No TV operation.

2026-12-11 volume apply chain: applyDefaults seeds volume field from
getStartupVolumeLevel() (hwprofile default 15); DB copies agree
(m_volume=0, hp_vol=20). DB-load substitution unresolved. No code change.
EARPHONE-EVENT17-2026-12-11 update. No TV operation.

2026-12-11 volume sentinel: startup-volume default is 15 (hwprofile
AudioSettings/VolumeLevel); ICE_AudioVolume has no zero branch, so
m_volume=0 mapping sits in the profile layer — unresolved. No code change.
EARPHONE-EVENT17-2026-12-11 update. No TV operation.

2026-12-11 AOUT volume apply: EasySet 0x42/0x45/0x4f/0x4a by devId
(main/HP/SCART/SPDIF); VolumeCorrection ±15 on table channels.
Balance wiring needs live/default confirmation. EARPHONE-EVENT17 update.
No TV operation.

2026-12-11 ICE profile defaults: settingsDB copies (volume 0, balance 0,
headphone volume 20, sound-output 1; dated, sentinel unresolved);
AOUT balance = Ctrl 0x16. Wiring needs live/default confirmation.
EARPHONE-EVENT17-2026-12-11 update. No TV operation.

2026-12-11 ICE sound-state model: balance table @0x18e9e10 is BSS
runtime state (ICE_AudioVolume-written); amp count runtime-registered.
Balance/amp wiring needs profile-default recovery or live read.
EARPHONE-EVENT17-2026-12-11 update. No TV operation.

2026-12-11 event-17 balance/amp bottoms: SetBalance reads runtime ICE
volume/balance state @0x18e9e10 (BSS, ICE_AudioVolume-written);
GetAmpCount is runtime registration count. Steps need ICE sound-control
state modeling — not static-derivable. EARPHONE-EVENT17 update. No TV operation.

2026-12-11 event-17 speaker steps: registration recovered (types
1,5,6,7,8); grounded steps wired in vendor order and pinned by
check-audio-source. ARM mod_audio_source.so 78839dcb… (no on-TV
evidence). Deferred: mute-arg byte, balance/post-params, amp loops.
EARPHONE-EVENT17-2026-12-11 update. No TV operation.

2026-12-11 PLAT_AOUT records: Init zeroes speaker records (devId=index,
outUnit 0x7fff, type 0); handler pair globals {0,1,2} after ICE_AudioInit
(6Watt paths). Speaker-step wiring needs registration recovery next.
EARPHONE-EVENT17-2026-12-11 update. No TV operation.

2026-12-11 event-17 speaker bottoms recovered: SetSpeakerMute apply ==
our speaker_mute(); HWMute = Ctrl 0x35 {devId,hw}; DataType =
EasySelect 0x1b/Ctrl 0x15 tables; SetBalance = profile lookup;
PostParams = AQ block by index. Wiring needs PLAT_AOUT_Init record
recovery first. EARPHONE-EVENT17-2026-12-11 update. No TV operation.

2026-12-11 earphone event-17 consumer: SwitchHP selection implemented in
mod_audio_source (subscribes OA_TOPIC_EARPHONE; modes 1/2/3 pinned by
check-audio-source; speaker/amp steps deferred). ARM mod_audio_source
2b9ff9f5… (no on-TV evidence). EARPHONE-EVENT17-2026-12-11. No TV operation.

2026-12-11 earphone event-17 consumer recovered (firmware): ICE_AudioInit
registers handler 0x7ddd44; plugout/plugin SwitchHP mode tables with
balance/post-params/amp loops transcribed. Implementation deferred (no
speaker-step HAL equivalents yet). EARPHONE-EVENT17-2026-12-11. No TV operation.

2026-12-05 goto physical centring: digits centre by physical width
(multi-digit included); pins "9" (114,108,24,41) and "10"
(101,108,48,41). ARM mod_ui_vendor.so 5639894b… (no on-TV evidence).
GOTO-FONT-2026-12-04 update. No TV operation.

2026-12-05 filter bold focus: focused row is font20 bold (alpha-sum
exact), not font16. Filter focus_bar/panel/rows MAE8 → 0.0871127/
0.235947/0.135136 (max deltas 5/190/10), full 4.89388. ARM
mod_ui_vendor.so 88fe356d… (no on-TV evidence). FILTER-BOLD-FOCUS-2026-12-05.
No TV operation.

2026-12-05 filter physical centring: values centre by physical width,
not advance ("Geen" adv90/physical88 discriminates). Filter
panel/rows/full MAE8 → 0.504313/0.477199/4.96985. ARM mod_ui_vendor.so
65f587cd… (no on-TV evidence). Focused-row AA remains.
FILTER-PHYSICAL-CENTER-2026-12-05. No TV operation.

2026-12-05 filter label origin: slash-only offset 16, disabled-row
labels font16 (offset 7 descenders), label origin panel+37/+39 plus
bearing, value origin-Y (rowY-4/-2). Filter panel/rows/full MAE8
4.28483/5.29590/6.03997 → 0.69321/0.717971/5.02332, focus unchanged.
ARM mod_ui_vendor.so 824d5ee4… (no on-TV evidence). Residuals: focused
AA, Geen value x+1. FILTER-LABEL-ORIGIN-2026-12-05. No TV operation.

2026-12-05 filter ALL key: correction — the first-value key is literally
"ALL" (pool word 0x015435ff), not "" (ELF/Ghidra bytes agree). Model
already used ALL; comments/docs corrected at source. No behavior change.
FILTER-ALL-KEY-2026-12-05. No TV operation.

2026-12-05 goto position resolved: the draw surface is the skin textPos
rect (copied into entry+0x320) whose centre equals the box centre; align 5
centres the cropped ink there and reproduces stock "1" x120..130 within
AA. ui_vendor blits the crop at box centre - ink/2 ("9" 113,108,24,41);
full suite rc=0, script rc=0, ARM mod_ui_vendor.so ff58ab36… (no on-TV
evidence). GOTO-FONT-2026-12-04. No TV operation.

2026-12-04 goto drawText switch: align-5 case writes style (0,0),
decoded from raw ELF bytes (the 9-byte tbb misaligns objdump); repo
bridge already maps widget 5 -> center/center. Boxed renderer reproduces
the exact 12x41 ink but needs the entry text-surface rect (single
remaining unknown for position). No source change. GOTO-FONT-2026-12-04.

2026-12-04 goto entry font resolved: the vendor default-path finder
(type 0, height>=80 across all four skins and windows 100..200px)
invariantly selects record 18; ui_vendor paints entry digits with it
(`ui.goto_font_id=18`), "9" blit (111,88,24,41) pinned, full suite rc=0,
ARM mod_ui_vendor.so 5ec22698… (no on-TV evidence yet). Digit position
(drawText TEXT_ALIGN) stays open. GOTO-FONT-2026-12-04. No TV operation.

2026-12-04 goto entry font: the live stock '1' is 12x41 px (record-18
metrics; record 15 renders 25x85, excluded), contradicting the mode-11/
font-15 shorthand. init/setEntryMode-tbh/setFont(+0x350) recovered at
instruction level; mode 11 writes no font, +0xd8/+0x350 semantics and the
textPos->screen mapping stay open, so no renderer change (rec18 swap
would be pixel-fitting). GOTO-FONT-2026-12-04. No TV operation.

2026-12-04 filter value centring: vendor centres the string origin with
round-half-up (origin = centre - ceil(advance/2)), ink at origin + left
bearing; floor-centred crop dropped the bearing ("Numeriek" 524 vs stock
527, now pixel-identical; "Geen" 564→565 vs 566, 1 px AA residual;
"Alles" unchanged). Filter full/panel/rows MAE8 6.27546/5.11674/6.35627 →
6.03997/4.28483/5.29590, focus 4.03399 unchanged. ARM mod_ui_vendor.so
abdd9fee… (no on-TV evidence yet). FILTER-VALUE-CENTER-2026-12-04.
No TV operation.

2026-12-04 filter rows: SettingType map recovered from the initialiseFields
tbh loop (nine type-2 + type-4 Reset; rows 7/8 `...iiibb` live-enabled
bools); white Reset label restored at its measured position; per-row
capture-fit label/value offsets for rows 4–9 (vendor row-position pass open;
rows 4–7 dotted bottom marks recorded, unpainted). Filter panel/focus/rows
MAE8 7.22051/4.03399/9.03776 → 5.70809/4.03399/7.11001, full 6.87096→6.44285.
FILTER-ROWS-2026-12-04. No TV operation.

2026-12-04 amp monitor vendor mode: `__DEV_AMP_ReadIIC` 0x84ff50 and
`IsAlive` 0x875458 use nonzero-success with a first-zero retry and a second
zero IIC-fail branch. Opt-in `audio_amp.monitor_vendor_returns=1` (default 0)
routes the owner's module I2C callback through the vendor convention; host
match/retry/IIC-fail/mismatch tests pass. The corrected 0-success path stays
default; no live amp read or hardware ownership. AMP-MONITOR-2026-11-11
(2026-12-04 section).

2026-12-04 filter text: normal filter labels/values use font7 and the focused
row font16 (stock ink widths match); the type-2 row case sets the
`SVGSelectionBox` font handle 0x1e at 0xd54ce4. The popup now applies capture-fit
y offsets and hides the unfocused Reset action label (the stock row9 is blank).
Host panel/focus/rows MAE8 8.57163/9.63076/10.7599 → 7.22051/4.03399/9.03776,
full 7.25341→6.87096; new capture gate (panel<7.5, focus<4.5, rows<9.5). ARM
`mod_ui_vendor.so` 8592e92f…; no TV operation, on-TV comparison deferred.
FILTER-TEXT-2026-12-04.

2026-12-04 scrollbar window: the channel listbox row slot is 75 px
(`listboxFA` record 28 `rowPos`/`mRowL`; `calculateHeight` +0x1f4,
`renderBackground` +0x1f8), not the 66 px visible row background. The scroll
window is x768..771, y195..1019 (4x825), bar 135; host scrollbar MAE8
3.93726→0.470281, panel 2.20524, full 0.89588. The new qemu ARM
`ui_vendor`/`sim_display` check (`check-qemu-channel-scrollbar`) asserts the
track and grip. ARM `mod_ui_vendor.so` 2c58502c…; no TV operation and no
on-TV comparison. CHANNEL-SCROLLBAR-WINDOW-2026-12-04.
2026-12-04 docs gate: `tools/docs/check-docs.sh` now writes a real failure
marker (it previously truncated it and always exited 0) and the report-map
generator pins LC_ALL=C; docs checks pass (365 reports).

2026-11-30 scrollbar track: stock pixels show a solid #811924 track column
x768..771 to y1018 (refuting the 2026-11-17 "no visible track" note,
corrected at source); ui_vendor fills the scroll window with the track under
the white grip (geometry unchanged). Captures: scrollbar MAE8 8.319->3.937,
panel 2.31351->2.25307. ARM module SHA256 13ef6c0c… (no on-TV evidence yet).
Track bottom (1018 vs window 1011) open pending field audit.
CHANNEL-SCROLLBAR-TRACK-2026-11-30.

2026-11-30 letters rerun (owner-reauthorized single window, stock restored):
channel/filter with the letter-list module (tar 83b4803d, module b29fc543 —
its first on-TV evidence; pan was (0,1080) so frame-1 captures compared).
All metrics identical to PARITY-GREY-RERUN. Stock: fb1 1920x2160, Aurora 1763,
0 helpers/staging, oa_safe present, oa_boot/oa_fail absent. TV access
suspended again pending fresh authorization.
PARITY-LETTERS-RERUN-2026-11-30.

2026-11-30 letter values: filter letter row corrected to the firmware-exact
27 values (ALL plus A-Z from the 0x41-0x5b loop). Wrap regressed; captures
pixel-identical. ARM module SHA256 b29fc543…; on-TV evidence now in
PARITY-LETTERS-RERUN-2026-11-30.
FILTER-LETTERS-2026-11-30.

2026-11-30 grey rerun (owner-reauthorized single window, stock restored):
channel/filter with the grey-row module (tar 7aace96e, module 3c321000 —
its first on-TV evidence). All metrics identical to the host prediction;
both grey rows confirmed visually. Stock: fb1 1920x2160, Aurora 1784,
0 helpers/staging, oa_safe present, oa_boot/oa_fail absent. TV access
suspended again pending fresh authorization.
PARITY-GREY-RERUN-2026-11-30.

2026-11-30 values rerun (owner-reauthorized single window, stock restored):
channel/filter with the quality-fixed module (tar de8e7ecf, module 79fa7b13 —
its first on-TV evidence). All metrics identical to PARITY-RERUN. Runbook
fix: capture frame selected by fb1 pan offset (other raw frame held a frozen
stock buffer). Stock: fb1 1920x2160, Aurora 1784, 0 helpers/staging, oa_safe
present, oa_boot/oa_fail absent. TV access suspended again pending fresh
authorization. PARITY-VALUES-RERUN-2026-11-30.

2026-11-30 grey rows: zoomed stock pixels show row 6 white (fringe, not
ink) and row 8 grey; row 8 disabled by default (case-8 gate). Captures
improve (full 7.29317→7.25341, panel 8.71211→8.57163, rows 10.939→10.7599).
ARM module SHA256 3c321000… (no on-TV evidence yet).
FILTER-GREY-ROWS-2026-11-30.

2026-11-30 filter values: quality row corrected to the firmware-exact list
(ALL, SD, HD, UHD; UHD panel-conditional). Compound keys removed (no firmware
basis); wrap order regressed; captures pixel-identical. ARM module SHA256
79fa7b13… (no on-TV evidence yet). FILTER-VALUES-2026-11-30.

2026-11-30 hw-ladder rerun (owner-reauthorized, stock restored): hw0..hw4 all
pass on the current tree with the 11-11 signatures (plat ready, panel 100%,
I2S MCLK 0x100, SPI device open, tuner IR21 NACK tolerated, ready receipts).
Tar 3776c270; final stock fb1 1920x2160, Aurora 1755, 0 helpers/staging,
oa_safe present, oa_boot/oa_fail absent. TV access suspended again pending
fresh authorization. HW-LADDER-RERUN-2026-11-30.

2026-11-30 parity rerun (owner-reauthorized single window, stock restored):
11-row p0/04 ATV channel metrics identical to PARITY-ATV; filter panel/focus/
rows/arrows match the host prediction exactly (panel 8.71211, focus 9.63076,
rows 10.939, arrows 0.314815/0.242284). Tar 230d58de, module 64b95c30. Stock:
fb1 1920x2160, Aurora 1778, 0 helpers/staging, oa_safe present,
oa_boot/oa_fail absent. TV access suspended again pending fresh authorization.
PARITY-RERUN-2026-11-30.

Owner constraint, 2026-11-30: TV access is suspended/off limits. Do not connect,
wake, capture, stage or run hardware tests until the owner reauthorizes it.
The last verified stock state remains fb1 1920x2160/Aurora 1769, no replacement
helpers/staging and oa_safe present/oa_boot+oa_fail absent.

2026-11-30 filter i18n: catalogue literals replaced with firmware-verified
language keys (FILTER_FAVOURITES_LABEL, PROFILE_OPTIONS, SATELLITE_LIST_TITLE,
ALL, NONE; dut strings verified identical via the documented dump tool).
UHD/HD/SD, Reset and A-Z stay literals (firmware literals, not dictionary
keys). First-value key is the literal "ALL" (FILTER-ALL-KEY-2026-12-05).
Row 7 disabled by default with UFI
#AAAAAA grey ink. Host selector crops pixel-identical; full suite rc=0; ARM
module SHA256 64b95c30…. On-TV comparison deferred while TV is off limits.
FILTER-I18N-2026-11-30.

2026-11-30 filter selector: recovered SettingType2 → SVGSelectionBox
renderBackground/updateArrows and image IDs12/13 (select_left/right.png 18x24).
rowItems460's 813 px mask on the 615 px live row client gives origins
(463,249)/(742,249); ui_vendor now uses the real assets, centres values and
suppresses arrows for one-value/action rows. Host arrow crops pass at left
MAE8 0.314815/max5 and right 0.242284/max4; full host suite rc=0; ARM module
SHA256 07fb4f7f…. On-TV comparison deferred while TV is off limits.
FILTER-SELECTOR-2026-11-30.

2026-11-30 reload correction: the ui_vendor crash was an unsafe in-place
overwrite of a mapped DSO, not a quiesce defect. Byte-identical `cat >` staging
produced wait status 0x8b (SIGSEGV) and vendor fallback; atomic temp+rename of
the same module (SHA256 0984ba58…, inode 55487→55668) returned ok, stayed
started with cleanup_pending 0 and caused no fallback. Post-reload channel/filter
parity was unchanged. `atomic-install-module.sh` is bundled and manifest-covered;
host and disposable TV-shell tests pass. Canonical ARM bundle reverified:
35 modules/67 manifest entries; ui_vendor hash unchanged. Full host suite and
docs checks pass. Instance reload remains non-transactional/no-rollback.
Stock restored: fb1 1920x2160, Aurora 1769, no
helpers/staging, oa_safe present, oa_boot/oa_fail absent. Evidence in
`artifacts/analysis/reload-mapped-dso-2026-11-30/`; RELOAD-MAPPED-DSO-2026-11-30.

2026-11-29 exact ATV parity: the 11 p0/04 rows were ingested as type=255 and
rendered with ATV markers on TV. Same-data metrics: full AE 0.382%, tabs 0.132,
list 2.543, focus 1.510, row2 2.581; header/tab concerns were data/frame
artifacts. Scrollbar art remains. A speculative filter-arrow patch worsened
metrics and was reverted. The original reload concern is superseded by the
2026-11-30 mapped-DSO A/B above. Captures in
`artifacts/analysis/parity-atv-2026-11-29/`; PARITY-ATV-2026-11-29.

2026-11-29 runtime ATV: recovered the ACTIVECHANNELLIST type chain — raw
`Service::type` (+0x6c) is emitted unchanged; analog rows are 0xff
(AnalogSerTable m_type=255, simplify→TV, TV view accepts 1/0xff).
`oa_channel_type_is_analog` maps 0xff to ATV and other values to DTV in the
runtime UI; common/channels.c is linked into mod_ui_vendor. Unit and recorder
hash regressions pass; an always-DTV temporary build fails the marker hash.
No TV contact. ACTIVECHANNELLIST-TYPE-2026-11-29.

2026-11-29 control input: fixed the 512-byte socket/stdin line buffer that
blocked large `channel-ingest` payloads; `CONTROL_INPUT_MAX=16448` now covers
the handler's 8192-byte XML hex encoding. Real IPC test sends 11 rows and
asserts row 11; an isolated old-512 build reproduces the "command too long"
failure. Transport boundary tests updated; full suite and ARM core pass. No
TV contact. CONTROL-INPUT-LIMIT-2026-11-29.

2026-11-29 parity takeover: asset-complete stock-gate profile
(`openaurora-parity.conf`, 68 OAI1 icons, vendor fonts/theme, Dutch i18n) ran
on the TV with real comparisons: channel list/focus/row MAE8
3.56/7.53/3.30 vs p0/04 (different service names), filter panel AE 3.54%,
portal title/rail AE 4.54%. Remaining: header/tab art, leading "+" tile,
selector arrows, runtime ATV mapping, 512-byte control input limit.
Captures/metrics in `artifacts/analysis/parity-takeover-2026-11-29/` and
PARITY-TAKEOVER-2026-11-29. Stock fully restored after `reboot -f`: fb1
1920x2160, appmgr 1576/Aurora 1775, baseline profiles/flags, no staging/helper.

2026-11-29 E2E takeover: full owner authorization; USB recovery verified
mounted (`/media/sdb1/kylo_usb_update.scr`). Hash-verified bundle staged under
`/buffer/oa-e2e-20261129c`; on-TV `--check` caught two link defects (ui_vendor
missing source_map.c, source missing earphone.c — fixed in the ARM Makefile
source lists) and the `oa_safe` supervisor guard (takeover-full.sh now passes
`--safe /tmp/oa-no-safe`). The replacement ran with supervisor 12135/core
12138, all modules started, real fb1 portal/tile/channel-chrome captures in
`artifacts/analysis/e2e-takeover-2026-11-29/`; no full stock parity (gates off,
no fonts/icons staged). Restored via quit + `reboot -f`: appmgr 1572/Aurora
1773, fb1 1920x2160, baseline profiles/flags, settings unchanged, no staging
or helper. Optical route restore failed (`Operation not permitted`), OPU
volume restored to 0 0 0; reboot cleared the sticky state. E2E-TAKEOVER.

2026-11-19 PVR TS source: a bounded 188-byte TS source feeds the recovered
mockable DVR sink (begin/open, pump max 64 whole packets, end flush+close);
mod_pvr uses it only with `pvr.dvr_ts=<adapter>:<index>` + `pvr.ts_path`,
exposes `pvr-ts-state`, and flush/closes on record-finish/stop/quiesce.
`check-pvr-ts-source` asserts the op order/bounds/EOF/errors; PVR IPC and
quiesce pass with the default-off gate. No DVB device or recording acceptance.
PVR-TS-SOURCE-2026-11-19.

2026-11-19 staged bundle: `build-tv-v3/full-replacement` (vendor-skin parity
stack, 35 ARM modules, core `f481e8fa…`) built and its 66-entry hash manifest
verified; `make TARGET=tv BUILD=build-tv-v3 check-staged-bundle` also checks
ARM ELF type, module count/helpers and that plat.drm_init/source/cec/audio_amp
are off. Nothing copied to the TV; takeover still needs owner authorization
and a re-verified USB recovery path. Runbook/comparisons:
STAGED-TAKEOVER-READY-2026-11-19.

2026-11-19 source table: firmware instructions show the real per-path source
state is `PLAT_VIU_NdVideoSetting`'s 7-slot table (path >6 clamps to 0) with
the selected type stored by `PLAT_VIU_ChangeInput`; `common/source_vin.c` now
models it (`oa_source_vin_paths`), `mod_source` sets path 0 on connect, and
`check-source-vin` passes. `PLAT_SRCIN_GetVinParam` is NOT a void stub — its
25-entry pointer table is all zero on this firmware, so the 13-word TDLayer
input-source copy is never called (dead code on this set). No TV contact.
SOURCE-PATH correction.

2026-11-19 filter popup + ladder: a second read-only DIAL+fb1 window captured
the stock channel filter popup — record 636 rects (60,117,666,467 #494949,
70 px/5 rows) are authored layout metadata; the shared list box paints
(142,160)..(778,1079) #3F0B13, a 75 px step, a 614x65 #FE9419 focus bar at
(152,228) and ten rows (the five extra rows are literals in the catalogue).
`check-channel-filter`/`check-ui-channels-stock` pass and stock-filter.png was
regenerated. Record 151 was re-read from BinSVG and matches the model; its
capture is EIT/RF-blocked. The host `plat_audio` test now asserts that GPIO/
IIC failures set only their own stage-error bits and do not gate later stages
or plat-ready, with the exact GPIO-before-IIC one-owner order. No TV state was
changed; the set returned to standby.

Owner constraint, 2026-11-19: no RF/antenna source is available. Tuner
RF/lock/scan acceptance and populated-EIT stock EPG/PVR captures are
environment-blocked; do not plan them expecting an antenna or signal
generator. Everything else (read-only captures, firmware recovery, offline
and host work) remains available.

Host-only cold-start correction, 2026-11-10: `mod_plat` now matches the vendor
`PLAT_DRV_INI_Init` HAL order exactly — `Hal_Audio_Protect_Init(0)`, all three
audio-prelude returns ignored/logged, `plat_common_init("DVIF")` idempotent with
a one-byte source, GPIO/IIC/VIN failures logged without aborting, then
`NDAL_VideoExt_OpenDevice(0,10)`. `check-cec-audio`, `check-plat-drm-gate`,
`check-plat-startup-wait` and `check-plat-power-sync-stop` pass on the host.
This is not cold-start acceptance: `DEV_INI_Init`'s device stages remain partly
module-owned, gated or missing (see COLD-START-SEQUENCE-2026-11-10). A
hardware-only no-UI ladder (`hw0..hw4`: plat, panel, I2S MCLK, SPI open,
NIM-DTV) and its ready receipt are host-tested. All five stages ran on the TV
on 2026-11-11 under controlled ownership: staged current ARM core/modules
(verified hashes), external `oa-wdtfeed`, appmgr paused and stock Aurora
stopped. Each stage wrote the ready receipt, quit cleanly, and a reboot
restored stock. `hw0`: `plat ready 1 errors 0x0` (DRM fb 103/crtc 26,
`NDAL_VideoExt_OpenDevice(0,10)`, i2c-6/7 logged only). `hw1`: `panel percent
100` (611 ms, `/dev/ntkled` fallback). `hw2`: `audio enabled 1 volume -1`,
`i2s mclk -> 0x100 (0)`. `hw3`: `spi: device backend, 0 bytes` (`/dev/ntkspi`;
`/conf/spi.bin` absent). `hw4`: all five modules started, but
`tuner hw: rc=0 failed_step=5` = IR21 (IIC code 0x15) with `ir_write=0
errno=1`; the failing call is the **read**, the kernel logs
`ki2c: [i2c-0] Dev NACK`, and this is the vendor-tolerated NIM-DTV finish
branch, not a clean NIM IR/EEPROM pass. A rerun with `errno=0` before each IR
call produced the same NACK/errno 1. `tuner-scan 1` advanced the fixture scan
(progress 25→50, services 3→6) with `lock 0/strength 0/quality 0`; there was
no RF source, so real lock acceptance still needs an antenna or signal
generator. No cold boot, display/scanout, audible audio or visible brightness
confirmation. The panel off path now sets the stock PTF PWM level
1000 before LVDS off, matching `DEV_PANEL_PowerSequence`; the old PWM-0 claim
is corrected. The
device-gap disposition in COLD-START-SEQUENCE closes PCB layout, DEV GPIO/IIC
description state, NIM factories, SPI semaphore and MTD for the HAL-only path;
`DEV_AMP_ID`, the GPIO earphone detector (implemented/tested; event-17 audio
routing open) and non-layout-14 panel/TCON branches
remain open. The `DEV_SRC_HDMIHotPlug` one-shot pulse and its runtime
`DEV_GPIO_GetDescription` provider are now implemented in
`common/src_hotplug.c`, `common/dev_gpio.c` and `dev_gpio_vendor.c`, and wired
in `mod_source` behind default-off `source.hotplug_pulse=1`. A read-only live
query shows `HDMI_HOTPLUG_1..4` at pins 274..277, output/normal-low/active-low;
`MHL_CDSENSE`/`HDMI_HOTPLUG_5` are absent (errno 524). The pulse was run on
the TV on 2026-11-11: the pass-through trace showed STBC channels 74..77 with
values 2 then 3, and the connected Deck re-ran HDCP22 init/auth; the gate
remains default 0 (HOTPLUG-HW-2026-11-11). The
`plat_vin_slot_set_auto_color_system(2)` VIN(0) ioctl `0x40085618` with
`{0x00ff40ff,0}` is implemented behind default-off
`source.auto_color_system` and was traced on the TV on 2026-11-11
(AUTO-COLOR-SYSTEM-2026-11-11). The `DEV_GPIO_Init` earphone detector is
implemented in `common/earphone.c` (GPIO 117, 100 ms, board-17 swap, event 17)
with `check-earphone`; the live read-only descriptor is pin 117, input,
normal-high, active-low. Event-17 audio routing remains open. Raw CEC acquire
retest 2026-11-11:
the authority mirror map and `mod_cec` start pass, but `CEC_OPEN` still
returns EPERM (`kcec: CEC Try lock fail`) with no `/proc/*/fd` holder after
stock Aurora stop; the same orphaned `DRV_CEC_CALLBAC` lock as 2026-11-07
survives stock exit. A first-opener boot/handoff is required. `cec.enable` remains 0.
First-opener boots 2026-11-12: the raw module opened `/tmp/ntkcec`
(`cec raw transport open (/tmp/ntkcec)`, `open 1`, no lock failure). Boot 1
sends returned `EBUSY` because the single owner slot was busy with the 100 ms
receive poll; the queue fix (`b9269fc`) now queues. Boot 3 queued `0883` but the
driver returned -512 (`0xfffffe00`): its TX branch retries five completion
waits and `KER_CEC_InterrutHandler` reports INT bit 2 failure, so this is a
NACK, not an errno. Boot 4: LA8 NACK, LA4 and broadcast ACK. Boot 5: TV
announcement `0f84000000`, poll `04`, and `0483`/`0446`/`048f` to LA4 all ACKed
(`tx 1..5`) but zero RX frames; no `84` reply. The old "Deck at LA8" was a cache
slot index, not a proved wire LA; LA4 is the active peer, identity unconfirmed.
The repeated `No data in SW RX Buffer`/`please fix nvt_err error` is the
driver's normal empty-RX logging, not a separate fault. A SIGKILLed raw owner
leaves the kernel CEC context; reboot restores stock. Stock restored after boot
5: original hook `c3943712…`, no staging, stock `aurora.elf` 1773 and
`DRV_CEC_CALLBAC` 2855. Boot 6 armed a raw-RX monitor, but the pre-stock
eth0/DHCP failed (`Network is down`), so SSH was unavailable and the
`/tmp/cec-go` trigger was never created; USB recovery restored stock (original
hook, `aurora.elf` 1752, `DRV_CEC_CALLBAC` 2863). No frame was sent. Do not
leave a long pre-stock wait that depends on SSH; use a short fixed window.
CEC-FIRST-OPENER-2026-11-12. Owner suspend/resume
test 2026-11-12: Deck sleep left the TV on and switched it to a tuner input;
Deck resume switched to HDMI1. Instruction check of `handleCECMessage` @
`0x0102fce0`: 0x82 calls `selectSource`; the 0x9D controller path returns
unless the TV is in the standby transition. The separate
`SvgAppCECEventsListener::notifyCECDataMessageReceived` @ `0xd9766c` handles
0x9D by posting `UIKeyPressMessage(597)`, which selects DTV/tuner. The sleep
fallback is CEC 0x9D/key 597, not the external-interface disconnect policy.
SOURCE-LOSS-FALLBACK identifies the external-interface disconnect policy as
the **cable-unplug** fallback: navigator callback @ `0xfb32f0` →
`InputManager::handleExternalSourceDisconnected` @ `0xfb1fbc` → saved tuner
service `this+0x90` or previous external source `this+0x94`. The **Deck-sleep**
tuner switch is CEC `0x9D Inactive Source`: `SvgAppCECEventsListener` posts
`UIKeyPressMessage(597)`, and the UI selects DTV/tuner
(`ICE_VideoSelectSource` source 8 → `TunerManager::selectServiceForDisplay(1)`).
The VIU `LOST SIGNAL`/`ICE_VideoHide` lines follow the source change. A pure
policy helper `common/source_loss.c` is host-tested (`check-source-loss`) but
not wired; the tuner service/decoder contract remains.
Provider trace: `AitHub::initialise` @ `0x1169f80` registers
`ExternalInterfaceStatusCallback` via
`NEBULA_RegisterExternalInterfaceStatusCallback` @ `0x116f9b0`; the exported
`NEBULA_HandleExternalInterfaceStatusChange` @ `0x116fa38` →
`NebulaExternalAVSourceNavigator` @ `0x118e73c` → Novo navigator → InputManager.
Kernel carrier `ndp_SRC_ConnectInfo` (0x74 bytes) in `ntkdriver_nondovi`;
`NDP_ExtSrc_Get/SetConnectInfo` @ `0x61bb6c`/`0x61bb8c`;
`_VIU_CheckReconnect` @ `0x61d868`. V4L2 event `0xc000001` on `/dev/video21` is
a scaler update: source type `[0..3]`, `UpdateSCLR arg==6` at `[4]`,
`VidSetting+0x0c` at `[5]`, `VidSetting+0x86` at `[6..7]`; one live event was
captured, and `common/source_hdmi_event.c` + `check-source-hdmi-event` and the
injectable adapter + `check-source-hdmi-event-io` pass. It is not the source-loss
provider. Stock cable plug/unplug is HPD polling: HDMI1=pin203/bulk byte0,
HDMI2=200/2, HDMI3=201/3, HDMI4=202/1; level1=connected;
`common/source_hpd.c` + `check-source-hpd` pass and `oa-hpd-status` confirmed
HDMI1=1. HPD stayed high through Deck suspend. `Hal_Vin_GetHdmiStatus` GET
`0xa00967` works on video21 when the kernel `error_idx` count sentinel is
ignored (video20/24/28 reject); it captured `w0=1` active, `w0=0/5` during
suspend and back to `1`. The sleep trigger is CEC `0x9D`:
`SvgAppCECEventsListener` → `UIKeyPressMessage(597)` → DTV/tuner; the key
emitter is recovered. `TunerManager::requestServiceSelectForDisplay` resolves
view position→handle via `(TunerManager+0x1c)->vtable+0x54` then selects via
`+0xd4`; `common/tuner_view.c` + `check-tuner-view` cover the position→handle
mapping. The source service exposes gated `inactive_source(position)` v3
(`source.inactive_fallback`): it resolves `OA_SVC_CHANNELS`, falling back to the
stored `OA_SVC_SERVICE_LIST` rows, connects DTV and calls
`OA_SVC_TUNER.select(handle)`; `source_path` fake-service tests cover the
runtime/stored order/gates. `mod_cec` routes broadcast 0x9D behind
`cec.inactive_fallback`; it requires a displayed external source, maps the
selected tuner handle back to its active-list or stored-list position and calls
the worker; `cec_inactive.cjs` covers both paths and the disabled/TV gates.
2026-11-16: the full `requestServiceSelectForDisplayInternal` @ `0xf771e0`
mute/decoder/hide/show/authorization contract is recovered and modeled as a
pure injected-effects helper `common/tuner_select.c` (`check-tuner-select`).
A pure replacement EASI effect backend `common/easi_effects.c` consumes it
(17 firmware-ordered effects, tracked mute/decoder/hide/show state) and is
wired into `mod_source` as `OA_SVC_TUNER_SELECT` behind default-off
`source.tuner_select_effects` (`check-easi-effects` and fake-service
`source_path` pass, TV `mod_source.so` builds). A real consumer
`common/easi_sink.c` now dispatches the emitted effects behind default-off
`source.tuner_select_sink` (`check-easi-sink`, fake-service `source_path`,
TV `mod_source.so` builds): mute drives the HAL-backed speaker mute service;
other effects are counted unsupported, not faked. Mute mapping is a
replacement policy (not proved firmware equivalence) and conflicts with
mod_audio's CEC-SAM policy if both are enabled. 2026-11-16: a real video
hide/show backend `common/video_mute.c` models the recovered
`plat_drm_set_mute` @ `0x92cec8` chain (libNDAL3 Hal_Video_* calls, DRM ioctl
`0xc00c6455`, main path 0); the vendor adapter binds libNDAL3 on ARM,
`mod_source` publishes `OA_SVC_VIDEO_MUTE` behind default-off
`source.video_mute` and the sink applies HIDE/SHOW (`check-video-mute`,
fake-service `source_path`, TV `mod_source.so` builds). It is a real DRM ioctl,
not scanout proof. `common/effect_worker.c` now moves mute and DRM mute calls
off the loop (bounded FIFO, loop-side service resolution, queued-not-applied
status, collected completions; `check-effect-worker`, fake-service
`source_path`, TV `mod_source.so` builds); copied set_mute pointer and worker
pointer still needs TV acceptance; `check-tuner-select-ipc` proves host
reload/stop/unload and queued/completed effects over the control socket.
Decoder-select is a state setter (`EASIControlTask::selectVideoDecoder` @
`0x98d37c`), not a HAL effect. 2026-11-16 on-TV: owner-authorized window
executed; staged core started with DRM init, first gated display-select queued
four real effects, then SIGSEGV (`SIGNR:11`) before any completion (last log
`mute -> 1`; no core/fault address). REGRESSION, no parity. Offline root cause:
the documented 48-byte `Hal_Video_Get_DrmPlaneInfo` write overflowed a 16-byte
buffer; fixed with a 16-word buffer/static assert, plane-index guard,
int-returning wrapper and raw `audio.effect` setter (no host API off-loop). Host
suites pass, ARM modules build. Second authorized on-TV run with the fixed
artifacts passed: 4 effects queued and completed rc=0, `video.mute state` showed
two real DRM plane-mute ioctls (fd 13, plane 55), no coredump and the core alive
— SIGSEGV regression CLOSED. Audible/visible parity and the other 12 effects
remain unclaimed. Stock restored by `reboot -f` and verified (final appmgr
1571/run_aurora 1704/aurora 1777, no staging/helper, /conf unchanged, fb and
device ownership stock); logs in `/buffer/oa-tv-accept2-20261116`. Decoder/scart/SPDIF/headphone/teletext/
subtitles backends and on-TV acceptance remain open. Any
`SetConnectInfo` caller outside the analyzed paths remains open. The status-4/HPD path is the
cable-unplug policy; `source.video_status` is a no-signal detector, not the
sleep trigger. `source.video_status()` v2 is now
host-tested behind `source.vin_status` (`check-source-vin` and the fake-module
`source_path` test); it exposes ready/lost and does not select a tuner.
`mod_cec` routes 0x82 Active Source by PA behind `cec.active_source`
(HDMI1..4; `cec_active.cjs`); 0x36 Standby is gated by `cec.standby`, accepted
only from the tracked active source and calls `OA_SVC_POWER.standby()`
(`cec_standby.cjs`). Identity queries are gated by `cec.identity`: 0x83 ->
broadcast 0x84 PA 0x0000/type TV, 0x85 -> 0x82 0x0000 while the tuner is
displayed, 0x84 logged (`cec_identity.cjs`). Power-status queries are gated
by `cec.power_status`: 0x8F -> directed 0x90 "on", 0x90 reports logged
(`cec_power_status.cjs`). 0x80 Routing Change is followed only when the old PA
is the tracked active PA, then selects the new PA's HDMI input behind
`cec.active_source` (`cec_routing.cjs`). OSD names are behind
`cec.identity`: 0x46 -> directed 0x47 with `cec.osd_name` (default "TV"),
incoming 0x47 logged (`cec_osd_name.cjs`). One-touch 0x04/0x0D selects the
0x84 device PA's HDMI input behind `cec.active_source`
(`cec_image_view.cjs`). Source switches emit `source/state`; `ui_vendor` maps
the type to the Bronlijst row, writes `m_current_source`, syncs picture cards
and repaints, and `ui_omarchy` repaints (`source_map`/`check-source-map`;
`source_path` event assertion). Active-source 0x44 0x41..0x43 volume/mute is
gated by `cec.rcp` and uses `OA_SVC_AUDIO`; navigation 0x00..0x04/0x0D maps
to RC ids 53/20/19/21/22/10; 0x45 releases are logged (`cec_rcp.cjs`,
`cec_rcp_keys.cjs`). `DEV_AMP_ID`
profile/reset114/mute208
effects are covered by `audio_amp_profile`/`amp_board`; the vendor
factory/monitor task is not reproduced (entry `0x84e110`, IsAlive `0x875458`:
regs 03..05 vs retained image, then Init/Mute; subwoofer IsAlive is literal
`return 1`; the check state machine is implemented/tested in
`common/amp_monitor.c` and, since 2026-11-16, wired into `mod_audio_amp` behind
default-off `audio_amp.monitor` (15 s/2.5 s host timer, owner-worker I2C read,
retained-image compare, Init/Mute(0) on mismatch). No amp hardware access; the
vendor double-read/0-1 quirk and a live owner read remain open). The full `make check` passes on the host
(rc=0) after the UI settle-repaint fixtures and the 128-entry registry capacity
test were corrected; `check-dev-gpio` and the corrected `check-src-hotplug`
pass. QEMU device
simulation 2026-11-10/11: the real ARM `mod_display` passes over the modeled fb1
(var/fix/mmap/region/MAU/pan/snapshot), the real ARM `mod_plat`+`mod_panel`
pass over a permissive logged NDAL device boundary (PWM channel0/30000 Hz/duty
1000; GPIO 110=1, 111=0), the real ARM `mod_source` passes the VIN/DP-source
boundary for types 17/19 (`/dev/video28`+`/dev/video21`, `/dev/video66`), and
the new real hotplug check passes with STBC channels 74..77 values 2 then 3.
These are qemu/host simulation, not hardware effects.
TV was not contacted and remains stock.

Boot-hook cold attempt and recovery, 2026-11-09: the installed `/conf` hook
(`/conf/remote.txt` -> `run_aurora.sh` -> `/conf/remotelf/aurora.elf`, sha256
`c3943712...`, gated by `oa_boot`/`oa_safe`) was used to boot the 34-module
cold bundle on the real boot path after staging it at `/buffer/openaurora`.
The second attempt hung the set (no ARP/SSH/telnet; WoL ineffective); the
tested recovery-stability USB pair (`apdat0_full.ubifs` `994da7ff...` +
`kylo_usb_update.scr` `de15912...`) restored `/conf`. Stock is back: appmgr
1554, aurora 1756, fb1 1920x2160, `oa_safe` present, `oa_boot` absent, Oct-31
hook/config restored, dropbear :22 and telnetd :2323 running, watchdog armed.
The 34-module staging was removed and the prior 12-module payload restored to
`/buffer/openaurora`. The native path stays disabled; see
BOOT-HOOK-COLD-ATTEMPT-2026-11-09 for the boot chain, evidence and retry
requirements. The retry safety is implemented and host-tested
(STAGED-COLD-BOOT-DESIGN-2026-11-09): external MCU watchdog feeder
(`oa-wdtfeed`), boot-attempt gate (`oa-boot-gate.sh`, 3 unproven boots
auto-disable), `oa-supervise --wdt-keep --gate`, the stage0..5 hardware ladder
and a fail-closed appmgr entry. The hook template and a dry-run
deploy/restore script (`deploy-staged-cold.sh`) plus the exact runbook are in
the repo. Three armed attempts were made the same day: A and B fell back to
stock safely (gate-argument bug; tuner init + NULL-ctx cleanup, both fixed);
C reached our UI on a true boot but rendered only its top-left quadrant with
icons missing. The set was alive (not a kernel hang); only `.87` was probed,
so the network miss was misread and the USB recovery was used unnecessarily.
The revised stage 0 (`plat.drm_init=0`, `display.osd_reinit=0`, UI base) was
validated as a stopped-stock takeover: full-screen 1920x1080 portal with all
tile icons, owner-confirmed, HDMI1 source behind it. A later cold boot reached
the **full-screen portal** as well; the surviving log shows the destination
fix (`region: src 1920x1080 dst 3840x2160 was dst 1920x1080`). Cold gaps:
leftmost card icons/fonts missing at first paint (settle repaint at 2.5/5 s
added) and no network because `eth0` did not exist when the hook ran (60 s
background watcher added). Sources list empty and settings limited at stage 0.
Boot and app logs live on `/buffer` (`tvhack-boot.log`,
`openaurora-app.log`, `oa-boot-history.log`) and survive the apdat0 recovery.
The TV is stock (`oa_safe` present, no `oa_boot`); `/buffer/openaurora` is the
prior 12-module payload and all staged bundles/backups were removed.

Replacement system, 2026-11-07: `make replacement-bundle` produces a
reproducible takeover UI (`plat_stub` + display/panel/ir/settings/service_db/
image_decode/ui_engine/ui_vendor/ticker/ui_clock/ui_anim + oa-client + menus).
On the TV it painted the portal, accepted physical BLAST navigation
(`band/rail/card` changes), opened the picture-settings screen, and survived
`reload ui_vendor`. With `display.mirror=0`, `ui.fps=0`, paint is 46–51 ms
scene + 6–12 ms pan with no idle repaints. The settings panel now clears
transparent per firmware (780×1080 panel over the video plane); rail_hl01..11
(11×30 ms vendor APNG) and settings assets are installed under
`/buffer/openaurora/ui`. The real `plat` DRM/KMS run left the vendor-enabled
OSD black, so the UI composition uses `plat_stub`; real-plat unification
requires cold OSD allocation/enable. `reload-suite` exits the core with 75 and
`oa-supervise` relaunches the suite with the watchdog still disabled; a stable
suite resets the reload streak, and stock fallback only follows a real failure
or quit. Host tests cover the exit and relaunch event order; not yet exercised
on the TV. Boot persistence/boot hooks remain a separate gate. TV restored
stock (appmgr 1577, aurora 1769 after a forced reboot). REPLACEMENT-SYSTEM,
HW-ACCEPT-2, TAKEOVER-ACCEPT.
Takeover audio regression, 2026-11-07/08: the first 32-module real-platform run
produced a visible vendor portal and native UI, and `reload-suite` relaunched
the core; but the process-only restore left the soundbar silent. The soundbar is
fed by optical S/PDIF and the TV speakers are intentionally muted. Killing and
restarting stock Aurora did not recover it; `reboot -f` did (owner confirmed
optical soundbar audio back). ALSA-CONTROL-2026-11-07 now records two separate
states: `nvt opu hw volume 0 12000 12000` is one verified cause, and writing
`0 0 0` restored audio without a reboot; a later takeover also left sticky route
controls (`spdif region area=1`, `hp/line out nvt enable=1`,
`hp/line out hp gain enable=0`) whose ALSA writes return success but do not
change, so a reboot remains required for that state. `oa-alsactl` (save/get/set/
setv/restore), the filtered critical-control restore and the OPU defensive
restore are integrated in the full bundle. Preventing the sticky writer or
recovering a safe driver reset remains open. This is not TV-speaker,
amplifier-mute or CEC-audio acceptance. `display.cold_init` did
not fire because fb1 was already a valid 1280x720; post-reboot stock fb1 is
1920x2160.
Full system candidate, 2026-11-07: `full-replacement-bundle` builds 32 modules
with the real platform and `plat.drm_init=0` (skip only Hal_Video_DrmInit to
preserve the vendor OSD), plus oa-audio-broker and fixed asset configs. The
bundle preflights on the TV; a CPU-only run started audio_curve/audio_mixer/
audio_amp_profile/ui_theme/ui_profile/ui_menu (including the broker and 1
dialog). The vendor-portal composition remains available; the native sibling
below is the 2026-11-08 default. Cold OSD enable remains open.
REPLACEMENT-SYSTEM.
Native replacement default, 2026-11-08: `native-replacement-bundle` copies
`tools/boot/openaurora-native.conf`, autoloading 26 modules with `ui_omarchy`
over ui.engine and excluding the vendor portal stack. TV takeover:
`ui_omarchy` painted 1920x1080 (scene 40-44 ms, pan 4-8 ms, first present
acknowledged), `ui_vendor` absent; tar sha256
`a0174cba3f0c72e8b1bbb841782baf368f00e7a9537c0d8ef6735a31cfd7c726`.
Stock restore returned aurora 4468; the hidden audio DSP state still required a
reboot (post-reboot appmgr 1580/aurora 1781). The 2026-11-08b bundle adds
`mod_app_launch` (27 autoloaded, 33 bundle modules), `oa-app-launch` and
`oa_apps.map`; the consumer is host-tested but `app_launch.enable=0`. Two
owner-approved runtime retail-appmgr attempts failed: the first could not
create the SaWMan manager; the second (`run.sh` paused, watchdog disabled)
created SaWMan but never the NAM manager socket, so `oa-app-launch`
registration was refused. The helper also needed libpthread for libnpc's
`sem_init` (now linked; sha256
`c6a99a451fd525ade4f5e8f61f311404b2d805f2bc93d27eef8a91e29323a070`). Stock
restored after reboot: appmgr 1578 / aurora 1780, `/conf/oa_safe`, controls
healthy. The native shell handles volume up/down/mute (codes 16/17/13) with a
1.5 s OSD. TV test: volume up/down OSD + soundbar volume accepted; mute key
reaches the UI and `audio.set_mute` returns -1, but stock
`DemoApp::toggleAndDisplayMuteState` skips the mute/dialog path for external
output types 1/2 and the settingsDB has `m_sound_output_mode=1`,
`m_digital_audio_out=1`, `m_spdif_out_on=1`; the optical mute is likely stock
no-op, so do not force volume 0. Source OK is blocked by the incomplete source
path; up/down was reversed and Exit2 unhandled. Firmware
IR-KEYMAP/SETTINGS-INPUT/TAB-LEAF confirm RC 20=Up/ICE 0x20a, 19=Down/0x20b,
37=KeyExit2/0x25b menu/back; the shell now maps these (`check-ui-skin` passes).
Source/mute firmware recovery is in progress before enabling. App-launch TV
acceptance needs a boot-time app list/profile gate; full UI parity, cold boot
and hardware gates remain. NATIVE-REPLACEMENT.
Native OmarchyUI, 2026-11-08: `ui_omarchy` is now a native workspace shell
modelled on the OmarchyTV reference (<https://gitlab.com/piermark/omarchytv>,
pinned `8489a19`): 52 px five-workspace bar and clock, six-slot TV/app dock,
four-column inputs, seven-column apps, theme/CEC/about screens, six reference
palettes, OAI1 wallpaper import with a gradient fallback, and `ui.lua` v2
`oa.pane` widgets (3 panes × 8 lines) with the editable `lua/omarchy.lua`
default. Host tests `check-ui-skin`, `check-ui-lua`,
`check-ui-omarchy-quiesce` and `check-ui-skin-socket` pass; 1920x1080 captures
with the EF41 pack were checked. No TV acceptance yet; the EF41 font is not the
reference's JetBrains/Caskaydia Mono, and app icons, focus animation,
screensaver, plugins and persistence remain open. Production UI is native
`ui_engine` only, never a browser/webview. NATIVE-OMARCHY-UI.
Platform parity priority, 2026-11-08: the owner wants hardware/platform and
stock-UI parity before the native shell. PLATFORM-PARITY-GAP records the
cold-start map: `DEV_INI_Init` is best-effort and normally returns 0 via
`DEV_MTD_Init`; `ICE_HardwareInit` ignores it. `DEV_GPIO_Init` (opens
`/dev/ntgpio`, 0x1fec state, semaphores) and `DEV_IIC_Init` (opens
`/dev/ntkiic0`) are device-layer inits, not the `Hal_Gpio_Init`/`Hal_Iic_Init`
calls in `plat`; `dev_src_init` creates the `DEV_SRC_HDMIHotPlug` task and sets
auto color system2; `DEV_PANEL_Init` returns the PWM channel index;
`DEV_AMP_Init` returns1 after the `0x3a/0x100` I2S MCLK request and
`DEV_AMP_ID` task. Grok's device-stage report adds: panel copies GPIO110/111, the timing block,
PWM108 and the 40/60/80/100 curve (init does not light the panel); NIM creates
the ATV/DTV factories; amp sends 0x3a/0x100 and creates the DEV_AMP_ID task;
SPI opens `/dev/ntkspi` when `/conf/spi.bin` is absent (stock holds fd27);
NIM-DTV models0..3/default take the demod HAL and model4 skips; MTD returns0.
Panel power: `mod_panel` already has the `panel_power_on/off` order behind
`panel.standby`; it now has `panel.power_on_start` (default0) to run the
power-on sequence at start for a cold boot. Stock values confirmed read-only:
panel-extra 30/580/220/30/100 ms, +0x4a=0; GPIO110 on=1, GPIO111 on=0,
PWM108 channel0, high period1000; TCON gate0. `check-panel-curve` and
`check-panel-quiesce` pass; visible panel-on/off and cold boot remain
unaccepted. A separate cold candidate profile (`openaurora-cold.conf`) now
sets real DRM init, no snapshot restore, panel power-on, I2S MCLK and SPI
before tuner, with the stock `ui_vendor` stack and `display.osd_reinit=1`
(forced kernel SetPar: BGRA/transp alpha/32-byte stride, region, pan, resume
reinit); `cold-replacement-bundle` (34 modules) and `check-cold-config` pass.
`check-display` covers the forced reinit on a valid var and resume. No ARM module has an undefined vendor
`DEV_*` symbol, so the cold path is HAL-only; `source.enable`/`cec.enable`
remain 0. Cold-profile gate 2026-11-09: started with stock stopped using
`plat.drm_init=1`/`display.osd_reinit=1`/`panel.power_on_start=1`; DRM
13/fb98/crtc26, panel 100%, fb1 1920x2160/pan 0,1080, `ui_vendor` painted the
portal and the fb1 frame capture was non-blank; 32 of 34 bundled modules
autoloaded, stock restored and force-rebooted. Still not a power-on cold boot
or persistent replacement; owner visual scanout and boot-hook persistence
remain. A real boot-path attempt the same day hung the set and required the
USB `/conf` recovery (BOOT-HOOK-COLD-ATTEMPT-2026-11-09); the cold flags have
not been validated on a power-on boot and must be brought up in stages.
Read-only TV: fb0..fb4 are OSD_NORMAL1/2/3 and OSD_CURSOR1/2; stock holds
fb0-2/card0/ntkgpu. The stock-UI map (portal/settings/source/apps/EPG/PVR)
is in the same report.
Takeover settings restore, 2026-11-08: new `settings-get`/`settings-set`
control commands (host-tested) let `takeover-full.sh` snapshot
`m_volume`/`m_current_source`/`m_cec_enabled` and restore them before `quit`;
it also copies settingsDB for manual recovery. Not TV-validated; the hidden
DSP/route state may still need a reboot. No further TV tests until validated.
Source path, 2026-11-09: the connect half is implemented behind
`source.enable=0` with an injectable HAL seam: type gates, per-type
Open(0/1/3+2/4), VPLT `0x4c4`, V4L2Info/FdCommon, DRM dpsource, NDAL
VideoExt and Hal_Audio_EasySelect, plus the disconnect path (DRM code0xe/plane
id, VIN VPLT25/V4L2 reset/fd words, type2/3 VDEC close, audio-off refcount).
`check-source-path` and `check-source-fake-ipc` pass; the ARM/cold bundle
builds. Live controlled takeover 2026-11-09: `source-select 17` and `0`
returned ok with dual/single VIN fds and the modelled V4L2Info/FdCommon words;
fb1 reinit painted the apps grid; `source-probe` showed DRM dev=-1 with
`plat.drm_init=0` and dev=10 with `drm_init=1`, so a source switch requires
`plat.drm_init=1`. The module now fails fast before opening VIN/VPLT when the
DRM id is -1. Stock restored, staging removed, settings DB unchanged.
Remaining: independent HDMI-picture/panel acceptance, NdVideoSetting/VinParam/
UpdateTDLayer and HDMI PHY. Audio source, 2026-11-09: `mod_audio_source`
implements the `ICE_AudioStart` external branch behind `audio.source_enable=0`
(56-entry source table, Ctrl 0x2a, adec/audio EasySelect, speaker/output
mutes). `check-audio-source` asserts the 13-call HDMI sequence, ATV, source-10
skip, cache and gates; ARM links the five HAL symbols. Not TV-accepted. The
ExternalAVSourceManager table `0x175de8c` (13x0x38) gives video/audio device
pairs; Bronlijst types 15..20/22 are the video-device values (15→0x23,
16/20→0x29, 17→0x25, 18→0x26, 19→0x27, 22→0x28). HP policy: sound output1 /
EP-off → SwitchHP mode3 (stock 0x198128c records; 18 Ctrl 0x2c/0x2d + 2 Ctrl
0x2b). Foreground/scart/main-gain and owner audition remain; the mixer state
is verified (main out select/connect 2:HDMI ES after `audio-source-video 17`,
main out mute 0, no ALSA errors) and the `oa-alsactl` enum/boolean diagnostics
are fixed. A known-playing HDMI1 run (codec PCM) stayed at HDMI ES/mute 0 for
90 s, then stock was restored and rebooted; owner audition is still pending.
The missing AIN init (`Ctrl 0x11/0x40/0x1e`, handle 0x12345678) and
`MuxInput {source,port}` path config are now included; the final run reached
stock's exact mixer state (HDMI ES, mute 0, speaker mute 0, codec PCM).
VAUD init (`Ctrl 0x37/0x1e`, `DualCmd 0x4a`) is also included, as is the
101-entry AQ volume table (`Ctrl 0x2e/0x3e`); the AQuality post-param send is
supported via opt-in `audio.source.pp_blob` (stock-captured 0x18a0 block), full
derivation unported. The HP switch branch is corrected (map 0!=1:
0x2b{1}->0x15{0}->SpeakerConnect->gains) and the speaker mix gain
(Ctrl 0x3c/0x3d, 0x8000) is included.
The recovered MM-path `SetSoftMute(0,1)` release is opt-in
(`audio.source.unmute=1`), and the host config cap is now 128 with an overflow
warning (the 48-entry cap silently dropped that key).
No userspace PCM stream was open in our process, so a silent result means the
next gap is the ICE audio playback/DSP path. The earlier `source.enable=1` test
wrote `m_current_source` but did not change the displayed source; the gate is
reverted and stays 0. The test left stock `m_current_source=5`/`m_volume=0` and the
owner force-rebooted to restore audio; add stock-settings restore before more
TV tests. NATIVE-REPLACEMENT.
TV/audio state, 2026-11-08: the bundle-e key/source test confirmed up/down,
Exit and volume-OSD fixes; source did not change and the test left stock
settings `m_current_source=5`/`m_volume=0`. The owner force-rebooted to restore
audio; the TV is stock/audio back. The takeover restore does not restore stock
volume/source, so no further TV tests until that is fixed. The native UI target
is the browser OmarchyTV app reproduced natively; source/mute recovery remains.
`check-plat-drm-gate` covers drm_init 0/1; `takeover-full.sh` (start/status/
reload-suite/restore) is bundled for the next authorized takeover, with restore
returning to stock for process/UI only; audio requires a reboot after takeover
(TAKEOVER-ACCEPT). The unified display path is now hardware-validated visible;
audio restore, cold boot and hardware gates remain open. `display.cold_init=1` now repairs a registered-but-unconfigured
fb1 via `FBIOPUT_VSCREENINFO` (vendor gstOSDfbOps check_var/set_par);
`check-display` covers zero-var repair and first pan, but cold scanout is
still unaccepted. COLD-DISPLAY-REPAIR.
Vendor inventory, 2026-11-07: **389 ELF files** in the extracted `/vendor` tree
(249,616,804 bytes, ARM ELF32) plus 72 outside it (461 total, 15 platform kernel
modules; 41 .ko total) are hashed and dumped for SONAME/NEEDED,
sections, symbol tables, dynamic symbols and strings under
`artifacts/analysis/vendor-inventory-2026-11-07/`. Ghidra read-only inventories
cover aurora (89,220 functions, 485,969 resolved call edges) plus 15
library/kernel projects. Recovered the GPIO name table for IDs 0..207
(`au8GPIOFuncName` 0x175f350), VPLTIO 45/45 call sites (39 unique) and 58 immediate audio call sites
(37 unique opcodes), with call-site maps for GPIO/IIC/DRM/NDAL/PWM/panel. Static only; see
VENDOR-INVENTORY-2026-11-07 and PANEL-BACKLIGHT.
Vendor `libappmgr.so` is unstripped: the full US keyboard layout was recovered
at `keyboard_layout` 0x52f50 (127 slots × 48 bytes, 119 keys, Linux keycode +
modifier flags + up to two label/codepoint subrecords, including DirectFB
nav/F-key codes) and extracted to `keyboard-layout-us.tsv`. HID/IR entry points
(`HID_CommandIrInput` 0x30f74, `COM_SendKey` 0x3678c, `HID_NamKeyToDfbKey`
0x32c14, `HID_HandleWindowEvent` 0x313c0, `MGR_SendCommand` 0x2a550) are
recorded; static only, table not executed. The shipped app configs are parsed:
the stock appmgr uses `nvt.app.debug.ini`, which disables dial/Netflix/Amazon/
YouTube and launches `run_aurora.sh`; retail `nvt.app.ini` enables them.
Hotkeys f1=idtv/f2=netflix/f3=demo1 and YouTube repeat 19000us x4 are recorded.
APP-MANAGER-KEYBOARD, APP-MANAGER-CONFIG. The appmgr idtv entry wrapper
(`tools/boot/run-aurora.sh`) is host-tested (dry-run, missing bundle, complete
supervisor argv, manifest failure) and bundled, but NOT installed; boot
integration still needs owner authorization. APP-MANAGER-ENTRY.
Native `ui_omarchy` is now a functional shell (home Sources/Apps/Settings/About,
2D focus, source picker, launcher.db app list, CEC/settings panel, clock,
optional EF41 text) and is included in the 32-module bundle but not autoloaded;
`check-ui-skin`/`check-ui-omarchy-quiesce` pass; fake services cover SOURCE
and SELECT actions, BACK, CEC toggle and launcher reload. No in-process app
launcher exists: OA_TOPIC_ACTION is the seam. Actual process launch, hardware
input and scanout remain open. NATIVE-UI.

Hardware acceptance, 2026-11-07 (owner: "ok, use the TV, full access"):
temporary six-module bundle (`plat,panel,audio_amp,ir,tuner,cec`) ran with
stock stopped. **Amp:** the default-PCM 440 Hz tone was audible, but the
focused A/B heard it while Init left mute 1, so the Init/mute state does not
gate that path; audible-amp acceptance is retracted (mute gating/readback/
volume/standby open). **Physical IR:** real BLAST press/release records for
Right/Down/Up/Left (0x3056/0x3853/0x3054/0x3855) via `oa-ir-blast`; held keys
arrived as `aux=01 flag=00` and are emitted as PRESS; `OA_KEY_REPEAT` is
unimplemented; no OK press. **Panel negative:** `panel 50` and `panel 0`
returned ok and updated state but the owner saw no dimming. The later
instruction check found a units bug, not a wrong path: the module sent 12-bit
duty to a HAL that `plat_set_dimming` feeds in its 0..1000 domain, so 50%/100%
saturated. The module now converts at the HAL boundary (`check-panel-curve`
asserts 1000/600/200); visible dimming is still unaccepted. The recovered
standby power/LVDS/PWM/backlight order is implemented behind `panel.standby=1`
(default 0) with `check-panel-standby`; it has not been run on the TV.
**CEC:** created
`/tmp/ntkcec`
(229:0); acquire finished errno 1, no TX/RX. **Tuner:** HAL-backend scan
attempt with synthetic +25 progress and lock1/strength0; no RF source. DVR,
cold startup and UI parity not tested. The IR helper's child fd sweep uses
`ioctl(FIOCLEX)` (no GLIBC_2.28 `fcntl`). Restored by `wdtctl set 10`:
appmgr 1565/aurora 1767 after the first run and 1566/1770 after the amp A/B;
staging/`/tmp/ntkcec` absent, hwprofile unchanged, fb1 1920x2160.
HW-ACCEPT-2026-11-07, AGENT-REVIEW-2-2026-11-07.

# Previous verified state — 2026-11-06

View-only wake, 2026-11-06: stock Aurora PIDs 2204 and 1781, appmgr 1579,
no openaurora. fb1 virtual 1920×2160, pan 0,1080. Frame 0 is the stock
"Geen signaal" banner. `/conf/oa_safe` and `/conf/coredumpnoreset` are
present; `/conf/oa_boot` and `/conf/oa_fail` are absent. `/buffer/openaurora`
remains and `/buffer/oa-takeover` does not. Not a takeover.

# Previous verified state — 2026-11-05

Full portal takeover with the physical remote, 2026-11-05: staged ABI 3
`plat_stub/display_fb/ui_engine/settings/service_db/image_decode/ir/ui_vendor`
under `/buffer`, stopped stock and painted the vendor Startpagina portal on
fb1. The real remote produced 29 BLAST presses (Right22/Left21/Down19/Up20)
and moved card/rail focus. TV-side `reload ir` closed/reopened `/dev/video28`
without hang; `reload ui_vendor` restored state, republished `ui.portal`,
repainted and kept decoding keys. Display stop needed the known retry; quit
was clean and fb1 returned blank. Staging removed and watchdog reboot restored
stock (aurora 1769, appmgr 1569, pan0,0, source5 unchanged). **Open defect:
median portal repaint 617 ms**, so the 11-frame/30 ms rail highlight takes
~6.8 s; performance work is pending. TAKEOVER-FULL-2026-11-05.

GPU scene probe, 2026-11-05: first production graphics/scene_display run on
real fb1 with oa-scene-broker + scene-renderer.so and the 5-rail/12-card
portal. Physical remote produced 14 BLAST presses; non-reload paint intervals
median260 ms, min129 ms, 11/23 <=200 ms, versus 617 ms for display_fb.
scene_display now uses the vendor mipmap sampler. The dual-open `reload ir`
stalled the host loop ~64 s; the run was killed, fb1 restored from a full
snapshot, staging removed and watchdog reboot returned stock (1777/1572,
pan0,0). GPU path is materially faster but still above the 30 ms widget
cadence and not gracefully torn down. GPU-SCENE-PROBE-2026-11-05.

Firmware-shaped partial rail animation, 2026-11-05: added `display.patch` v1
replacement RGBA fill, dirty-rect conversion/page-rounded sync in display_fb,
and a `paint_rail_hl` path that patches the portal rail strip `0,211 209x670`
and redraws only the five rail slots/highlight. Host patch/rail tests pass. On
the TV, 10 highlight frames measured scene3-5 ms/pan5-8 ms at ~50 ms cadence
(~450 ms total) versus 617 ms per full repaint; a key full paint was
scene52 ms/pan11 ms. Full-paint pixels are unchanged; GPU partial upload and
exact 30 ms cadence remain open. RAIL-PARTIAL-2026-11-05.

Partial GPU scene uploads, 2026-11-06: OGS1 FRAME now carries `x,y,w,h`,
sealed images may be `w*h*4`, renderer ABI 2 uploads a rectangle, `display.gpu`
v2 exposes `frame_rect`, and `scene_display` tracks dirty rects. Host
broker/patch/UI tests pass. TV: initial full upload 73 ms; ten rail frames
uploaded only `0,211 209x670`, ~20 ms request-to-done and ~50 ms cadence.
Not the exact 30 ms vendor cadence; CPU canvas, graceful teardown and cold
startup remain. GPU-PARTIAL-2026-11-06.

Animation bootstrap, 2026-11-06: the unrecovered caller is closed.
`DemoApp::checkUIDesign` (0xcc5e64) constructs `SVGDesignChecker` and passes
`checkAnimation()` to `UIFramework::setAnimationEnable`. `checkUsabilityStyle`
sets that flag when resource79 `DesignStyle.svg` contains a rectangle named
`animation`; this TV's record contains `animation -480 -270 1920 1080`, so the
vendor controller is enabled. `ui_vendor` now derives enablement from
`ui.theme` DesignStyle plus the explicit `ui.anim_enable` override; synthetic
with/without-marker tests pass. The 300 ms SVGButton/sub-launcher rendering and
sub-launcher grid/transform origin remain unported. ANIM-BOOTSTRAP.

Sub-launcher grid/animation decode, 2026-11-06: `SVGGrid::renderBackground`
counts are `rows=(area_h-y_off-(h-row_pitch))/row_pitch` and
`cols=(area_w-x_off-(w-col_pitch))/col_pitch`; +0x1e4/+0x1e8 are pitches,
+0x1f4/+0x1fc offsets, +0x1f8/+0x200 button-minus-pitch. `SVGButton::
animRectDecode` uses elapsed_ms/(duration*1000), linear scale/glyph from→to,
and a **top-left window** anchor with the named #scalerect width/height.
Added pure `launcher_anim` helpers and tests for sublauncher 240x140/1→1.35
and glyph 0→-42/-24. Screen integration and a real vendor transition capture
remain open. SUBLAUNCHER-GRID-ANIM.

Sub-launcher menu tree, 2026-11-06: `LauncherDialog::showSubLauncher` opens
`SubLauncherDialog` after the 750 ms `setSubLauncherOpenTimer` or on Down.
`SubLauncherDialog::initialiseFields` dispatches on launcher type: 2 picture
(MODE, ENERGY_SAVING, PICTURE_ZOOM), 3 sound (EQUALIZER, CEC_SPEAKERS,
Dolby/Mode, SOUND_OUTPUT, AVL, AVL), 7 system (sleep timer, auto TV off,
SUBTITLE, AUDIO_LANG), 0 channel list, 61 AI; 52 FVP, recommendations and
advertising are excluded. `DialogSubLauncher.svg` listBox 189,255 1774x222;
items 240x140; `sublauncheritemFA` 300 ms scale 1→1.35 and glyph 0→−42/−24;
`SettingSubLauncherListBoxFA` selectionIndicator y 0→100. Runtime model is
`openaurora/menus/sub_launcher.json`; bounded JSON loader, action strings,
and reloadable `ui.menu` v1 service; host tree/action/service tests pass.
`oa_portal_iface` v2 appends `menu_action`; the vendor skin maps
`open:portal|sources|settings|settings_list|apps|channels` to its screens
(v1 consumers keep the prefix; v3 is refused). ARM GLIBC 2.4. `ui_vendor`
still does not render the tree. The row-origin fields +0x204/+0x208/+0x210
are built in `renderBackground` from `rowPos` (standard name 43) and the
mRowM mask; the exact reduced screen coordinate is not yet checked.
SUBLAUNCHER-MENU-TREE.

QEMU UI oracle, 2026-11-06 (TV off limits): `tools/display/sim-display.c`
publishes display/display.alpha and writes 1920x1080 RGBA frames; ARM build is
GLIBC 2.4. `tools/qemu-ui-layout.sh` runs the real
`build-tv-v3/openaurora` + `ui_engine`/`ui_menu`/`ui_vendor` under
`qemu-arm-static -L artifacts/workbench/rootfs/root`. The p0/03
`SCREEN_SETTINGS` band matches `settings_top.rgba` **AE=0, 0/345,600**.
`ui_vendor` now has `SCREEN_SUBLAUNCHER` (`ui.screen=sub_launcher`,
`open:sub_launcher`): the JSON picture branch maps MODE/ENERGY_SAVING/
PICTURE_ZOOM to captured card assets at the checked layout (cards
201/451/701,276 235x130, pitch 250, item cell 199,274 240x140). The unfocused
row is AE=0 vs the oracle; the 300 ms lab samples (`ui.sub_sel`,
`ui.sub_progress`) give card2 701,276 235x130 → 317x175 at p=0/0.5/1.
`tools/qemu-sub-launcher-check.sh` repeats this. Module internals are now
hidden; only `oa_module_entry` is exported, so `ui_menu`/`ui_vendor` do not
interpose `oa_menu_*` symbols. Focused-card vendor capture, live card text,
runtime key/timer and scanout remain. QEMU-UI-LAYOUT.

Live sub-launcher text/i18n/animation, 2026-11-06 (TV off limits): the card
label font is **3** and value font **12** (ink boxes match p0/03). Clean card
backgrounds + live label/value text put Dutch within4 px of the capture
(most≤2 px); `qemu-sub-live-check.sh` enforces 4 px and accepts `OA_QEMU_LANG`. `mod_i18n` decodes the
EFSL langprofile Dictionary, all **41 locales**, with the proven
`Dictionary::translate` fallback current→`eng`→key (Dutch `ZOOM_MODE_16_9`
empty → English `16:9`). U+200E/F, U+202A..E and U+2066..9 are stripped because
they are not glyphs. The row box is the vendor `text1` **240x54** at
`runtime_item_x`199; `SettingItemsListBoxRow::renderItems` sets the label
`SVGTextBox` to `setElipses(false)` (clip) and the value `SVGButton` to
`setElipses(true)` (elide), with no shrink-to-fit; the fit toggle is a
diagnostic key chord only. The41-locale audit has0 missing glyphs, max value183
px; at240 px only bul ENERGY_SAVING253 and ukr PICTURE_ZOOM264 clip (lit239
fits). Profile Hebrew is stored **visual** (`MODE`='בצמ'); Dictionary converts
it to logical for the vendor RTL engine, so the LTR renderer must use the
stored order and must not reverse it. QEMU heb renders `מצב`/`חסכון בחשמל`/
`קירוב והרחקה של תמונה`/`טבעי`/`מקסימום`/`16:9`. The runtime path uses
Up/Down, `ui.clock` and a10 ms timer for300 ms; QEMU `key 20` through the
real IR parser (plat no-vendor stub, ir no UART) moves card0 bottom405→450.
`mod_i18n` now has the ABI3 async quiesce gate (unpublish, detach/free5 MB
profile on a worker; reload fails fast and retries); `ir` and `i18n` are the
async modules. Arabic/Persian are stored logical+pre-shaped; `common/rtl_order.c`
now reverses run order for the LTR renderer (Arabic RTL, Latin/digits LTR,
neutral runs take RTL; no Arabic → unchanged). QEMU ara renders
وضع/توفير الطاقة/تكبير تصغير الصورة/طبيعي/حد أقصى/16:9 and per renders
حالت/صرفه جویی در مصرف انرژی/ابعاد تصویر/طبیعی/حداکثر. Bracket mirroring,
the live PQ/UserPreferences object, other async modules and scanout remain.
LIVE-SUBLAUNCHER-I18N.

Sub-launcher values/picture store, 2026-11-06: `DemoApp+0x318` is
`NovoPictureSettings*` (createApplicationModules0xcd5a98, initialise0xf28268);
vptr=`_ZTV19NovoPictureSettings`+8 (slots9c/a4/b0/b4/d0/e8/194/198/19c =
picture-mode/apply/zoom/index/energy). UserPreferences keeps the per-source
0x240 picture config at+0x43f0: mode+0x04, zoom +0x08 normally (format 0
full-mode false), +0x0c when full mode applies (format 2 or full-mode true),
energy+0x44+mode*0x70+device3d*0x38. The fields store the vendor SettingValue
ids, not JSON positions: MODE0..4; energy OFF0/MIN1/MED2/MAX3/AUTO4/CUSTOM5/
SCREEN_OFF6; zoom AUTO1/16:9=5/SUBTITLE6/14:9=3/14:9zoom4/4:3=2/21:9=11/
CINEMA8/FULL9. `m_last_zoom_mode=5`. Dump source1 is NATURAL/AUTO/MAXIMUM;
configs3/4/14 (zoom5) match p0/03. PictureModeNameProvider's initializer
at0x6eee50 fills0x178d64c with0 DYNAMIC/1 NATURAL/2 CINEMA/3 GAME/4 SPORT,
now explicit in the JSON with the value ids. `SVGSelectionBox` is cyclic;
Up/Down move focus, Left/Right change values. mod_settings publishes
`picture.settings` v1 (get/set mode, zoom, energy; whole-blob UPDATE; EROFS
read-only; `picture.full_mode`). ui_vendor stores/reads ids and derives the
index from `m_current_source` (setCurrentExtSrc writes index+1, 0=Tuner); the
ui.state_file shadow is removed. QEMU: source3 gives NATURAL/MAXIMUM/16:9
(132/129/54); 16:9→Ondertitels155, DB zoom id6, survives restart; setting
focus450; Down,Down,Right AUTO176/energy4; set:MODE=CINEMA writes mode2 and
applies energy0 (Cinema105/Uit36); m_current_source5 gives DYNAMIC/OFF151/36.
Host test checks IDs, reload and the full-mode +0x08/+0x0c rule. The offline
PICTURE-OBJECT harness executes the shipped UserPreferences accessors under
qemu-arm-static against the blob: 20 config copies/80 zoom formats/200 energy
cases/242 setters match common/picture_config.c; get/set config(index0),
mode, energy(non-HDR), default zoom and getZoomMode formats0/1/2 are executed.
mod_settings has the ABI3 async quiesce gate; ir/i18n/settings are async.
The Bronlijst rows map to ICE descriptor indices2/4/5/6/8/9/11/12 (CVBS,
HDMI1-3, YPbPr, PC, WiDi, APM), so m_current_source = 0,3,5,6,7,9,10,12,13.
Source-screen Select now calls source.select_type with the descriptor video
device (CVBS15, HDMI1/2/3 17/18/19, YPbPr20, VGA16, TV0; WiDi/APM no VIN slot)
first; only on success it writes m_current_source and resyncs the cards
(QEMU HDMI1 row2 logs VIN id3, writes5, shows DYNAMIC/OFF151/36 in-process).
Host fake-VIN IPC asserts exact ids and source.enable. Limits: serialized DB
blob; the accessors are executed offline (PICTURE-OBJECT) but not in a running
vendor process; real /dev/ntkdvif/TV hardware select is a separate unaccepted
gate; HDR energy variants, the twin-source setter and setZoomMode need the
live EASI graph; TV DB write needs settings.readonly=0. SUBLAUNCHER-VALUES,
PICTURE-OBJECT, SETTINGS-QUIESCE and SOURCE-VIN.

ui_vendor async quiesce, 2026-11-06: the highest-state skin now has the ABI3
gate. Teardown cancels every timer/slide/dialog, unsubscribes module/service
events, releases all providers, unpublishes ui.portal and unregisters the
ui.engine skin synchronously; the font pack and settings/sub-launcher text
caches are detached and freed on a worker with
`ui_vendor.cleanup_delay_ms`. A second gate call with an empty cleanup object
returns0 without another delay, which reload/unload requires. Restore now
accepts screen7 (sub-launcher) instead of rejecting it >SCREEN_CHANNELS.
Control test: reload fails fast, status responsive, retry reloads, ui-state
portal7, stop/retry/unload clean. QEMU text/value/static checks pass; full
suite passes. ir/i18n/settings/ui_vendor are the async modules; the rest still
stop synchronously. UI-VENDOR-QUIESCE.

ui_engine async quiesce, 2026-11-06: extended the old draining-only gate.
m_quiesce refuses while a skin dispatch is on the stack, otherwise unpublishes
ui.skin/ui.engine, drops display/alpha/async holds, unsubscribes module/svc/key
events, deletes fps/rebind timers and clears skin/events, then detaches the
OAI1 icon cache and frees it on a worker (`ui_engine.cleanup_delay_ms`); a
second call with an empty cache returns0. New control `ui-icon <name>` loads a
real asset (settings_top 1920x180). Control test: reload fails fast, status
responsive, retry reloads, asset reloads, stop/retry/unload clean. Full suite
and QEMU pass. ir/i18n/settings/ui_vendor/ui_engine are the async modules.
UI-ENGINE-QUIESCE.

display async gate, 2026-11-06: the existing restore/close worker now has
`display.cleanup_delay_ms`, explicit first-reload fail-fast/status/retry proof
in tests/fake_fb_socket.cjs, and control `display-info`. `m_quiesce` sets
closing (draw/present/info return-1), the worker restores the snapshot and
closes the layer, m_stop unpublishes after join; retry is throttled on error.
Fake fb1 memfd1920x1080 32bpp2 frames; existing suspend/resume/stop/reload/reuse
snapshot equality still passes. Full suite/QEMU pass. This is not a real
driver/GPU/scanout teardown. DISPLAY-QUIESCE.

mod_source async gate, 2026-11-06: unpublish `source` and detach the VIN fd
synchronously (stale iface sees fd<0/unavailable), then `Hal_Vin_Close` on a
worker after `source.cleanup_delay_ms`; tryjoin/idempotent for stop+unload,
m_stop/m_destroy join and close leftovers. Fake-VIN control test: reload fails
fast, source-state already ENODEV, status responsive, retry reopens VIN with
the worker close before the new open; stop gate closes the second fd;
source.enable=0 still refuses. ARM mod_source links libpthread+vendor libs.
Full suite/QEMU pass. The fixture close is log-only; the real Hal_Vin_Close
path is exercised by VIN-DEVICE-SIM below. Real kernel-driver/V4L2/HDMI and
HAL thread safety unproven. ir/i18n/settings/ui_vendor/ui_engine/display/
source are the async modules. SOURCE-QUIESCE.

ui_menu async gate, 2026-11-06: clear publication and unpublish ui.menu
(document/dialog/branch return NULL), detach the parsed JSON doc, then
oa_menu_free on a worker after ui_menu.cleanup_delay_ms; tryjoin/idempotent,
m_stop/m_destroy join. New control menu-state <dialog> returns
`menu sub_launcher dialogs 1 branches 5`. Test: reload fails fast,
menu-state ENODEV during the pending free, status responsive, retry
republishes the same tree; stop uses the gate. ARM module links libpthread.
Full/QEMU pass. Free-on-worker only; live display-consumer teardown and the
running vendor UI unproven. ir/i18n/settings/ui_vendor/ui_engine/display/
source/ui_menu are the async modules. UI-MENU-QUIESCE.

mod_audio async gate, 2026-11-06: unpublish audio and release plat
synchronously, then detach oa_audio_owner and quiesce/poll-join/destroy it on
a worker after audio.cleanup_delay_ms; m_stop/m_destroy join, m_start refuses
if live, settled is suppressed while quiescing. New control audio-state and
audio-volume. Stub-HAL test: volume42 set, reload fails fast, audio-state
ENODEV, retry republishes with volume42 restored/reapplied, stop gate.
Existing audio/cec tests pass; ARM links vendor libs+libpthread. Full/QEMU
pass. No audible/hardware acceptance; a blocked owner RPC can keep cleanup
pending. ir/i18n/settings/ui_vendor/ui_engine/display/source/ui_menu/audio
are the async modules. AUDIO-QUIESCE.

mod_cec async gate, 2026-11-06: unpublish cec.owner/cec.audio synchronously,
detach oa_cec_owner, then quiesce/poll/join/destroy on a worker after
cec.cleanup_delay_ms. A failed hardware close retains the owner (-EAGAIN) for
a new generation; normal stop waits, force unload with a retained owner is
outside the safe contract. m_start refuses if live, settled suppressed while
quiescing. New cec-state probe. Test: reload fails fast, both services ENODEV,
status responsive, retry republishes cec owner1/audio1/supported0/local1;
stop gate. Existing retained-close/owner tests pass; ARM links libpthread.
Full/QEMU pass. No real CEC device/bus. ir/i18n/settings/ui_vendor/ui_engine/
display/source/ui_menu/audio/cec are the async modules. CEC-QUIESCE.

audio_mixer async gate, 2026-11-06: stop/reload unpublishes audio.mixer
synchronously, removes the watch and detaches the broker socketpair, then
closes it on a worker after audio_mixer.cleanup_delay_ms; the50 ms reap timer
stays active to retire the child. Suspend keeps the service/holds and timer;
stop joins/deletes the timer; start refuses if live. Echo-broker control test:
query/collect left123/right456, reload fails fast, mixer-query ENODEV, status
responsive, retry republishes with a fresh broker, child reaped before quit,
stop gate. Existing watch/timer/suspend/reload tests pass; ARM links
libpthread. Full/QEMU pass. Test broker only; no real mixer/ALSA.
ir/i18n/settings/ui_vendor/ui_engine/display/source/ui_menu/audio/cec/
audio_mixer are the async modules. AUDIO-MIXER-QUIESCE.

mod_tuner async gate, 2026-11-06: stop an active scan and unpublish tuner
synchronously, then close the TS replay FILE* synchronously or on a worker
after tuner.cleanup_delay_ms. The ts_open flag stops the stop+unload
double-quiesce from spawning another worker after the close. m_stop/m_destroy
join and close leftovers; m_start refuses if published or a worker is live.
Control-socket test with the generated EIT TS fixture: reload fails fast,
tuner-state ENODEV, status responsive, the old /proc/<pid>/fd TS entry
disappears, the reload reopens it, scan still works, stop closes the second
fd. Existing stub/TS tuner IPC tests pass; ARM links libpthread. Full/QEMU
pass. No NIM/frontend/demux or PVR hardware. ir/i18n/settings/ui_vendor/
ui_engine/display/source/ui_menu/audio/cec/audio_mixer/tuner are the async
modules. TUNER-QUIESCE.

mod_epg async gate, 2026-11-06: clear publication and unpublish
epg.ingest/epg synchronously, detach the oa_eit_cache, then persist (when
epg.path is set) and destroy it on a worker after epg.cleanup_delay_ms.
m_stop/m_destroy join/free leftovers; m_start refuses if live and recreates
the cache for a stop/start cycle. Control test: ingest two EIT events, reload
fails fast, epg-count ENODEV, status responsive, worker writes the two-record
OAEPG1 file, retry completes and reloads both events; clear/stop use the gate.
Existing EPG persistence and tuner handoff tests pass; ARM links libpthread.
Full/QEMU pass. Project cache only, not vendor EIT/SQLite.
ir/i18n/settings/ui_vendor/ui_engine/display/source/ui_menu/audio/cec/
audio_mixer/tuner/epg are the async modules. EPG-QUIESCE.

mod_pvr async gate, 2026-11-06: clear publication and unpublish pvr
synchronously, then close the file-backed backend synchronously or on a worker
after pvr.cleanup_delay_ms. The opened flag prevents the stop+unload double
quiesce from spawning a second worker. m_stop/m_destroy join/close leftovers;
m_start refuses if published, a worker is live or the backend is still open.
Control test: add two reservations, reload fails fast, pvr-list ENODEV, status
responsive, the two-record OAPVR1 file is present, retry completes and lists
both, a new add continues the persisted id sequence, record/stop still work,
stop gate. Existing PVR reload/cross-process test passes; ARM links libpthread.
Full/QEMU pass. Stub close is only an in-memory flag, not a slow storage
close. ir/i18n/settings/ui_vendor/ui_engine/display/source/ui_menu/audio/cec/
audio_mixer/tuner/epg/pvr are the async modules. PVR-QUIESCE.

mod_channels async gate, 2026-11-06: the runtime active list moved from
process-global arrays to a heap-owned oa_channel_list per module instance
(the shared oa_channel_runtime_iface stays for direct tests). Quiesce clears
publication, unpublishes channels synchronously, detaches the list, then
destroys it synchronously or on a worker after channels.cleanup_delay_ms. A
stale iface fails closed; m_stop/m_destroy join/free; m_start refuses if live
and starts empty. Control test: ingest two rows, reload fails fast, channel-state
ENODEV, status responsive, retry starts empty and ingests again, stop gate.
Direct/IPC/UI channel tests pass; ARM links libpthread. Full/QEMU pass.
Project ACTIVECHANNELLIST model, not vendor EASI; no LCN/visibility.
ir/i18n/settings/ui_vendor/ui_engine/display/source/ui_menu/audio/cec/
audio_mixer/tuner/epg/pvr/channels are the async modules.

service_db async gate, 2026-11-06: clear publication and unpublish
service.list synchronously, detach the heap oa_service_list row array, then
free it synchronously or on a worker after service_db.cleanup_delay_ms.
m_stop/m_destroy join/free; m_start refuses if live. Control test with the
525-row dump: reload fails fast, service-list ENODEV, status responsive, retry
re-reads 525 rows, sorted/name/channel probes work, stop gate. DB unit/module/
IPC tests pass; ARM links libsqlite3+libpthread. Full/QEMU pass. Project
read-only dump inventory, not a live vendor settingsDB writer or runtime EASI
filter; start-time open/read is still synchronous.
ir/i18n/settings/ui_vendor/ui_engine/display/source/ui_menu/audio/cec/
audio_mixer/tuner/epg/pvr/channels/service_db are the async modules.

image_decode async gate, 2026-11-06: clear publication and unpublish
image.decode synchronously, detach the libpng/zlib/TurboJPEG handles and clear
TurboJPEG pointers, then dlclose synchronously or on a worker after
image_decode.cleanup_delay_ms. m_stop/m_destroy join/close; m_start refuses if
live and reopens. Control test: decode PNG, reload fails fast, image-decode
ENODEV, status responsive, retry reopens and decodes the same bytes, stop
gate. Existing PNG/JPEG unit+IPC tests pass; ARM links libdl+libpthread.
Full/QEMU pass. Host codecs, not TV libraries; decode stays synchronous.
ir/i18n/settings/ui_vendor/ui_engine/display/source/ui_menu/audio/cec/
audio_mixer/tuner/epg/pvr/channels/service_db/image_decode are the async
modules. IMAGE-DECODE-QUIESCE.

ui_theme async gate, 2026-11-06: module inventory found 14 remaining modules
without a quiesce hook (audio_amp_profile/audio_curve/panel/plat/power/ticker/
ui_anim/ui_clock/ui_console/ui_diag/ui_list/ui_navigation/ui_omarchy/
ui_profile). Gate ui_theme: clear publication and unpublish ui.theme
synchronously, detach the parsed oa_svg_pack, then free synchronously or on a
worker after ui_theme.cleanup_delay_ms. m_stop/m_destroy join/free; m_start
refuses if published/worker/pack live. New theme-state count probe. Control
test: count 1, reload fails fast, theme-state ENODEV, status responsive, fixture
changed to 2 records while pending, retry reports count 2; stop gate. Existing
702-record corpus/skin/hold/suspended-reload/fixture-IPC/ui-anim bootstrap
tests pass; ARM links libpthread. Full/QEMU pass. Synthetic pack only for the
delayed gate; borrowed views still require the host hold.
ir/i18n/settings/ui_vendor/ui_engine/display/source/ui_menu/audio/cec/
audio_mixer/tuner/epg/pvr/channels/service_db/image_decode/ui_theme are the
async modules. UI-THEME-QUIESCE.

ui_list async gate, 2026-11-06: owned state moved to heap. Quiesce clears
publication, unpublishes ui.list synchronously, snapshots the OAL1 handoff
blob, detaches state, then frees synchronously or on a worker after
ui_list.cleanup_delay_ms. Retry save() uses the snapshot after detach;
restore() allocates fresh state on a stopped instance after validating the
blob. m_stop/m_destroy join/free; m_start refuses if live. Control test: key
selection, reload fails fast, list-state ENODEV, status responsive, retry
preserves selected/animation state and still routes keys; stop gate. Direct/
IPC list tests pass; ARM links libpthread. Full/QEMU pass. Fixture list state,
not vendor SVGScrollList. 22/35 descriptors now have quiesce; 13 remain:
audio_amp_profile/audio_curve/panel/plat/power/ticker/ui_anim/ui_clock/
ui_console/ui_diag/ui_navigation/ui_omarchy/ui_profile.
ir/i18n/settings/ui_vendor/ui_engine/display/source/ui_menu/audio/cec/
audio_mixer/tuner/epg/pvr/channels/service_db/image_decode/ui_theme/ui_list
are the async modules. UI-LIST-QUIESCE.

ui_navigation async gate, 2026-11-06: selection/queue state moved to heap.
Quiesce clears publication, unpublishes ui.navigation synchronously, snapshots
the OAN2 handoff blob, detaches state, then frees synchronously or on a worker
after ui_navigation.cleanup_delay_ms. Retry save() uses the snapshot after
detach; a failed start/resume that triggers quiesce restores from the snapshot
on the next start. m_stop/m_destroy join/free; m_start refuses if live. Control
test: queue 2 requests, reload fails fast, nav-state ENODEV, status responsive,
retry preserves selection/queue and still delivers a request; stop gate.
Existing unit/IPC/matrix tests pass, including 1792 OAN roundtrips and
failed-resume retry; ARM links libpthread. Full/QEMU pass. Project navigation
model, not vendor DemoApp/EASI. 23/35 descriptors now have quiesce; 12 remain:
audio_amp_profile/audio_curve/panel/plat/power/ticker/ui_anim/ui_clock/
ui_console/ui_diag/ui_omarchy/ui_profile.
ir/i18n/settings/ui_vendor/ui_engine/display/source/ui_menu/audio/cec/
audio_mixer/tuner/epg/pvr/channels/service_db/image_decode/ui_theme/ui_list/
ui_navigation are the async modules. UI-NAVIGATION-QUIESCE.

ui_profile async gate, 2026-11-06: copied profile moved to heap. Quiesce
clears publication, unpublishes ui.profile synchronously, detaches the
profile, then frees synchronously or on a worker after
ui_profile.cleanup_delay_ms. New profile-state probe. Control test:
connectivity1/hotel0, reload fails fast, profile-state ENODEV, status
responsive, fixture changed to connectivity2/hotel1, retry reports new facts;
stop gate. Also audited ui_list failed-start: start rebuilds from the OAL1
snapshot after a publish-collision quiesce, and fresh-state restore
reinitializes fixture handles; new suspend/reload/peer/resume regression in
tests/ui_list.c. Unit/fixture tests pass; ARM links libpthread. Full/QEMU pass.
Project EFSL profile, not vendor UserPreferences/PQ. 24/35 descriptors now
have quiesce; 11 remain: audio_amp_profile/audio_curve/panel/plat/power/
ticker/ui_anim/ui_clock/ui_console/ui_diag/ui_omarchy.
ir/i18n/settings/ui_vendor/ui_engine/display/source/ui_menu/audio/cec/
audio_mixer/tuner/epg/pvr/channels/service_db/image_decode/ui_theme/ui_list/
ui_navigation/ui_profile are the async modules. UI-PROFILE-QUIESCE.

audio_curve async gate, 2026-11-06: decoded101-point table moved to heap.
Quiesce clears ready/published, unpublishes audio.curve synchronously,
detaches the table, then frees synchronously or on a worker after
audio_curve.cleanup_delay_ms. m_stop/m_destroy join/free; m_start refuses if
live and rereads the AQ file/profile, so no handoff snapshot is needed.
Control test: base100 curve110, reload fails fast, audio-curve ENODEV, status
responsive, AQ changed to base200, retry curve210; stop gate. Direct/module/
fixture tests pass; ARM links libpthread. Full/QEMU pass. DSP table entries,
not hardware gain; profile selection still explicit. 25/35 descriptors now
have quiesce; 10 remain: audio_amp_profile/panel/plat/power/ticker/ui_anim/
ui_clock/ui_console/ui_diag/ui_omarchy.
ir/i18n/settings/ui_vendor/ui_engine/display/source/ui_menu/audio/cec/
audio_mixer/tuner/epg/pvr/channels/service_db/image_decode/ui_theme/ui_list/
ui_navigation/ui_profile/audio_curve are the async modules.
AUDIO-CURVE-QUIESCE.

audio_amp_profile async gate, 2026-11-06: profile+32-byte power moved into
one heap profile_data. Quiesce clears published, unpublishes
audio.amp_profile synchronously, detaches the data, then frees synchronously
or on a worker after audio_amp_profile.cleanup_delay_ms. m_stop/m_destroy
join/free; m_start refuses if live and rereads the hwprofile, so no handoff
snapshot is needed. Control test: prescale17, reload fails fast, amp-profile
ENODEV, status responsive, hwprofile changed to31, retry reports31; stop gate.
Existing provider/module/IPC/fixture tests pass; ARM links libpthread.
Full/QEMU pass. Immutable profile data only, not amp hardware. 26/35
descriptors now have quiesce; 9 remain: panel/plat/power/ticker/ui_anim/
ui_clock/ui_console/ui_diag/ui_omarchy.
ir/i18n/settings/ui_vendor/ui_engine/display/source/ui_menu/audio/cec/
audio_mixer/tuner/epg/pvr/channels/service_db/image_decode/ui_theme/ui_list/
ui_navigation/ui_profile/audio_curve/audio_amp_profile are the async modules.
AUDIO-AMP-PROFILE-QUIESCE.

panel async gate, 2026-11-06: unpublish panel synchronously; one
needs_cleanup arm per start cycle; vendor Hal_Pwm_Close runs on a worker after
panel.cleanup_delay_ms (host stubs still honor the diagnostic delay). New
panel-state probe. Control test: percent40, reload fails fast, panel-state
ENODEV, status responsive, retry republishes40; stop gate. needs_cleanup fixes
the stop+unload double-quiesce that armed a second worker. Existing
plat-consumer IPC passes; ARM links vendor libs+libpthread. Full/QEMU pass. No
PWM/backlight hardware run; real close unaccepted. 27/35 descriptors now have
quiesce; 8 remain: plat/power/ticker/ui_anim/ui_clock/ui_console/ui_diag/
ui_omarchy.
ir/i18n/settings/ui_vendor/ui_engine/display/source/ui_menu/audio/cec/
audio_mixer/tuner/epg/pvr/channels/service_db/image_decode/ui_theme/ui_list/
ui_navigation/ui_profile/audio_curve/audio_amp_profile/panel are the async
modules. PANEL-QUIESCE.

host sched first module use, 2026-11-06: ui_theme delayed pack free moved from
a pthread to one nonblocking sched slice (cleanup_task), preserving synchronous
unpublish, fail-fast EAGAIN while pending, delay0 sync free, cancel/free on
stop. ARM ui_theme no longer links libpthread. Existing 400ms gate/fixture/
skin/ui-anim tests pass; full suite ends all tests passed; QEMU pass. Only
pure-free cleanup migrated; blocking close/join paths stay workers. TV not
used. SCHED-UI-THEME.

host sched second use, 2026-11-06: channels delayed list destroy moved from a
pthread to one nonblocking sched slice (cleanup_task), preserving synchronous
unpublish, fail-fast EAGAIN while pending, delay0 sync destroy, and cancel/free
on stop. ARM channels no longer links libpthread. 400ms gate, XML/IPC tests,
full suite all tests passed, QEMU pass. Pure-free cleanup only; blocking paths
stay workers. TV not used. SCHED-CHANNELS.

ui_diag async gate, 2026-11-06: synchronously set suspended, unsubscribe,
unregister the diag skin/release ui.engine, detach font pack/pixels, then free
them from one sched slice after ui_diag.cleanup_delay_ms. cancel/free on stop;
m_start refuses while pending. Engine skin query shows active - while the task
is pending and active diag after reload. 400ms control test with nav_display/
engine and extracted font pack; diag/skin-socket tests, full suite all tests
passed, QEMU pass. ARM links libm/libc only. Recorder fixture, not scanout; no
TV run. 28/35 descriptors now have quiesce; 7 remain: plat/power/ticker/
ui_anim/ui_clock/ui_console/ui_omarchy. UI-DIAG-QUIESCE.

ui_anim async gate, 2026-11-06: unpublish ui.anim, remove cadence timer,
unbind callbacks and release ui.clock synchronously, detach heap controller,
then destroy from one sched slice after ui_anim.cleanup_delay_ms. Stale calls
fail closed; start recreates controller; stop/destroy cancel/free. New
anim-state probe. Control test: reload fails fast, anim-state ENODEV, status
responsive, retry republishes; stop gate. Animation review/bootstrap tests,
full suite all tests passed, QEMU pass. ARM links libm/libc only. No live
animation across reload; no TV run. 29/35 descriptors now have quiesce; 6
remain: plat/power/ticker/ui_clock/ui_console/ui_omarchy. UI-ANIM-QUIESCE.

ui_clock async gate, 2026-11-06: unpublish ui.clock, remove timer and release
raw clock synchronously, snapshot/detach FROST time state, then free from one
sched slice after ui_clock.cleanup_delay_ms. Retry save uses snapshot;
failed-activation start restores it; stop/destroy cancel/free. New clock-state
probe. Control test: reload fails fast, clock-state ENODEV, status responsive,
retry republishes; stop gate. Clock unit tests, full suite all tests passed,
QEMU pass. ARM links libc only. No live continuity across reload; no TV run.
30/35 descriptors now have quiesce; 5 remain: plat/power/ticker/ui_console/
ui_omarchy. UI-CLOCK-QUIESCE.

ticker async gate, 2026-11-06: remove timer and unpublish clock synchronously,
snapshot/detach tick counter, then free from one sched slice after
ticker.cleanup_delay_ms. Retry save uses snapshot; start restores counter;
stop/destroy cancel/free. New ticker-state probe (published clock + saved
ticks). Control test waits1.1s for tick1, reload fails fast, ticker-state
ENODEV, status responsive, retry preserves tick1; stop gate. Clock/animation
dependencies, full suite all tests passed, QEMU pass. ARM links libc only.
Project diagnostic probe; on-TV follow-up below. 31/35 descriptors now have
quiesce; 4 remain: plat/power/ui_console/ui_omarchy. TICKER-QUIESCE.

ticker/clock/anim on-TV CPU-only check, 2026-11-06: staged under
/buffer/oa-sched-verify with hash-verified ARM host+mod_ticker/mod_ui_clock/
mod_ui_anim. ticker ticks0 then1 after1.5s; stop ui_anim/clock and reload
ticker each failed fast with ENODEV then completed after0.7s; tick2 restored;
unload clean. Staging removed, no helper left, stock Aurora PID1781 unchanged.
Only DSOs/socket/stdin opened; no fb/DVB/alsa/GPIO paths. CPU-only run, not
display/HAL/scanout/audio/tuner acceptance. /tmp staging removed separately.

ui_console async gate, 2026-11-06: clear active and unsubscribe KEY/TICK
synchronously, snapshot/detach the heap selection, then free from one sched
slice after ui_console.cleanup_delay_ms. Save uses the snapshot; start refuses
while pending and restores the selection; stop/destroy cancel/free. New
console-state and diagnostic emit-key probes. 400ms control test: selection
0->1, reload fails fast, status responsive, key during gate ignored, retry
preserves1 and a new key gives2, stop uses the gate. Focused ASan/UBSan clean,
full suite all tests passed, QEMU pass. ARM links libc only. On-TV CPU-only
/buffer/oa-console-verify run with hash-verified host+module reproduced the
sequence (restored1 byte), staging removed, stock Aurora PID1781 unchanged; no
fb/DVB/alsa/GPIO paths. Text UI only; 32/35 descriptors now have quiesce; 3
remain: plat/power/ui_omarchy. UI-CONSOLE-QUIESCE.

ui_omarchy async gate, 2026-11-06: clear active, remove the rebind timer and
subscriptions, unregister the engine skin and release engine/Lua synchronously,
snapshot/detach the cached colors/layout/screen state, then free from one sched
slice after ui_omarchy.cleanup_delay_ms. save uses the snapshot; a72-byte
magic/versioned blob restores it; start refuses while pending. New
omarchy-state probe. 400ms control test (nav_display+lua+ui_engine): script
theme9/8/7+6/5/4, layout0,0,40,100, screen1920x1080; reload fails fast, engine
reports active -, status responsive, retry restores72B and re-registers, stop
gate. Focused ASan/UBSan clean, skin/Lua suites pass, full suite all tests
passed, QEMU pass. ARM base glibc only. On-TV CPU-only
/buffer/oa-omarchy-verify run with hash-verified host+modules reproduced it,
staging removed, stock Aurora PID1781 unchanged; no fb/DVB/alsa/GPIO paths.
Recorder display only; 33/35 descriptors now have quiesce; 2 remain:
plat/power. UI-OMARCHY-QUIESCE.

plat/power quiescence decision, 2026-11-06: neither owns a worker, queued
callback, heap cleanup or reversible device close, so no fake async hook was
added. plat stop unpublishes plat; the vendor HAL bring-up is process-global
with no recovered de-init and NDAL_VideoExt_OpenDevice(0,10) installs a global
fd, so real-HAL reload is not a reset and remains unaccepted. power stop
unpublishes power and drops the host.sleep hold; its sysfs fd exists only inside
the final entry callback. New check-plat-power-sync-stop drives the real host
modules (OA_NO_VENDOR plat, power.enable=0): reload1ms/stop0ms, services
unpublished; focused ASan/UBSan clean; full suite all tests passed; QEMU pass.
No HAL/standby hardware, no TV run. 33/35 deferred/scheduler gates +2 audited
synchronous stops = all35 decided. PLAT-POWER-QUIESCE.

plat cold-start wait, 2026-11-06: firmware ICE_HardwareInit@0x7551a0 polls
access("/tmp/ntkdriver_completed",R_OK) every50ms (0x755498..0x7554ae, literal
0x755540->0x12930c5), logs elapsed and only then calls
PLAT_DRV_INI_Init@0x89b6e4 (0x75564c). mod_plat now waits before the audio
prelude: plat.driver_wait (unset auto via /dev/ntkled), driver_marker,
driver_timeout_ms60s (0=forever); timeout sets STAGE_DRIVER and refuses HAL,
retry works. New check-plat-startup-wait: pre-existing1ms, arriving151ms,
timeout401ms then retry; focused ASan/UBSan clean, full suite all tests passed,
QEMU pass. Cold config opts in. View-only TV: marker readable1, ntkled present,
/proc/fb five OSD planes, fb1 OSD_NORMAL2 1920x2160 stride7680, stock PIDs
1711/1781 unchanged. No cold boot/HAL/open-write; not scanout acceptance.
PLAT-STARTUP-WAIT.

display resume frame, 2026-11-06: vendor idtvResume@0x752b88 re-enables the OSD
plane and restores the STR bootlogo (0x752ca6/aa/b0, repeated0x752cfc/d00/d06);
kernel PM replays OSD state and first-pan shows plane/region. mod_display now
keeps the last RGBA scene across suspend, reuses it on reopen, saves the resume
snapshot before re-applying the region and recommits the scene via
FBIOPAN_DISPLAY ("resume: first frame committed"); failure restores/closes but
keeps the scene for retry; suspended quiesce frees only heap synchronously so
reload stays immediate. New fake-driver test clears its map on open and proves
re-render/region/commit/retry; display/lifecycle/fake-fb suites pass, ASan clean,
full suite all tests passed, QEMU pass. On-TV under stock: magenta first frame
read back at start and on4 consecutive samples across resume in the panned frame
(yoffset1080); stock repaints over it, so no panel scanout/cold acceptance.
Staging removed, stock PIDs1711/1781 unchanged. DISPLAY-RESUME-FRAME.

display scanout state check, 2026-11-06: opt-in display.verify_scanout re-reads
FBIOGET_VSCREENINFO yoffset, OSD region size/origin and MAU after start/resume
first frames, rejects a mismatch and restores/closes for retry. Fake test uses a
one-shot wrong yoffset after a successful pan to prove rejection/retry; display/
lifecycle/fake-fb suites, ASan, full suite and QEMU pass. On-TV
/buffer/oa-display-verify (mod_display_fb fc4780db...) logged scanout verified at
start and resume: yoffset0, region1920x1080 at0,0, mau0, stock PIDs1711/1781.
Driver-state evidence only; stable panel scanout and cold-ownership acceptance
still need authorized controlled ownership plus independent observation.

cold-start stage audit, 2026-11-06: firmware ICE_HardwareInit calls
PLAT_DRV_INI_Init then DEV_INI_Init@0x853a58 (0x75564c/50, 11 stages: PCB
layout, GPIO, source, panel, NIM, IIC, amp, SPI init/open, NIM-DTV, MTD). Each
maps to a modular owner; plat must not call it wholesale (duplicate ownership,
unrecovered device code under stock). SPI/MTD/NIM-DTV and amp/panel power stages
remain unimplemented. New plat-state probe reports ready and stage-error mask;
check-plat-startup-wait asserts ready/0x0 after start and ENODEV after stop; full
suite all tests passed. Offline host stubs only; no cold boot/hardware
acceptance. COLD-START-STAGE-AUDIT.

spi/mtd/nim stages, 2026-11-06: DEV_MTD_Init@0x85419c only registers a debug
menu, so no cold-start MTD owner is needed. DEV_SPI_Open@0x858d0c prefers
/conf/spi.bin (rb+/rb) and else /dev/ntkspi O_RDWR; read uses fseek/fread or
ioctl0x8018531e with {offset,size,buf,0,0,0}, returning1/0. Added
common/spi_dev + opt-in read-only mod_spi service (spi.enable=0, not
autoloaded); fake file/device tests wrap open/close/ioctl and cover
bounds/failure/zero-length. ASan clean, full suite all tests passed, QEMU pass,
ARM ELF32 libc-only. DEV_NIM_DTV_Init@0x861678 creates a DTV task and remains
hardware/tuner work; SPI writes/control and real /dev/ntkspi untested.
33/36 descriptors have deferred/scheduler gates; plat/power/spi are audited
synchronous (spi close is fclose/close, no worker). SPI-MTD-NIM-STAGE.

audio i2s mclk, 2026-11-06: DEV_AMP_Init@0x84f4ac zeroes a56-byte block, sets
params[0]=0x100 and calls Hal_Audio_Ctrl(0x3a) before creating the amp monitor
task (return ignored). mod_audio now optionally sends 0x3a/0x100 before
volume/mute (audio.i2s_mclk=1, default off; logs failure, continues). Fake-HAL
test asserts one call, zeroed remaining params and following0x33/50; focused
ASan/UBSan clean, full suite all tests passed, QEMU pass. No vendor HAL/I2S/
amp task/audible acceptance; default off. AUDIO-I2S-MCLK.

rtl bracket mirroring, 2026-11-06: Arabic/Persian visual-order helper now
applies UAX#9 L4 mirrored glyphs to RTL-resolved paired punctuation
(()[]{}/<>/guillemets/fraction/super-sub/<=/<= variants); LTR and no-Arabic
fallbacks unchanged, stored-visual Hebrew untouched. New cases
(ب)->(ب), ABC (ب)->(ب) ABC, [(ب)], (abc), plus the41-locale corpus; focused
ASan/UBSan clean, full suite all tests passed, QEMU live ara/per pass. Standard
BiDi rule, not instruction-level vendor text recovery; mixed Hebrew/Latin BiDi
and visible capture remain open. RTL-BRACKET-MIRROR.

controlled-ownership scanout, 2026-11-06: owner "you have full access to the TV";
AGENTS updated. Watchdog disable sent, stock aurora1781 stopped, staged
hash-verified display_fb (core025d1fb0/moduleb7ab1747) started on
vendor-initialized fb1 with snapshot+self-test+verify. Log: yoffset0
region1920x1080 at0,0 mau0. Three captures2s apart and three raw active-frame
reads1s apart byte-identical (raw656b0caf...); magenta band in active frame,
no stock repaint. Stop restored fb1 (band gone; region/pan/MAU same; manual
pre-snapshot differs only3 stock bytes from the later start state), staging
removed, wdtctl set10 rebooted. Stock returned: appmgr1582, aurora1784/zombie
1962, fb1 1920x2160 stride7680, no openaurora, oa_boot/oa_fail absent,
oa_safe/coredumpnoreset present, post-boot capture nonblank. Stable
controlled framebuffer/scanout-path evidence; no independent owner/HDMI panel
confirmation, not cold startup/MCU authority. Captures under
artifacts/analysis/controlled-scanout-2026-11-06. CONTROLLED-SCANOUT.

controlled scanout confirmation, 2026-11-06: second run with display.test=2
(8 full-screen bars, module5422a86c) under the same temporary ownership;
start log scanout verified yoffset0 region1920x1080 at0,0 mau0. Two captures5s
apart identical (a29ccecc...), sampled white/yellow/cyan/green/magenta/red/
blue/black across y540. Owner answered "Yes, I see the bars." Stop restored
fb1 (row10 zero), staging removed, wdtctl set10 rebooted. Stock returned:
uptime27.7s, appmgr1574, aurora1774/zombie1945, fb1 1920x2160 stride7680, no
openaurora, oa_boot/oa_fail absent, oa_safe/coredumpnoreset present,
post-boot capture nonblank. This confirms controlled panel scanout and
full-screen geometry; not cold startup, vendor UI pixel parity or MCU/standby
authority. Captures under artifacts/analysis/controlled-scanout-2026-11-06.

panel curve/nim dtv, 2026-11-06: DEV_PANEL_Init uses breakpoints40/60/80/100 and
scale1000; SetPWMBacklightLimit writes M=(1000*pct+50)/100 at
gstBacklightPara+4; SetPWMBacklightLv maps M+(level*(1000-M)+500)/1000 through
the midpoint table with vendor integer rounding. Added common/panel_curve +
opt-in panel.curve/min_percent/duty_max (default linear/4095 path unchanged);
fake-HAL tests cover identity/min20/p4=50 bend/percent-duty(4095 and1000
calibration)/bounds/degenerate. DEV_NIM_DTV_Init idempotent guard,
model0..3/type4 active1/else3, mutex and CreateTask(entry0x8601ad,
stack0x1000, priority14), Term0xff. Ghidra decompile of the raw Thumb task
entry: modulebuf9, NIM init, conditional HAL demod+connect, then
DEV_IIC_Read/Write(0,0,0x80,1,code,1,&byte): 0x15 clears bit3, 0x11 sets bit3,
0x40 sets bit1 (write result unchecked); active0xff/signal/unlock. Implemented
as an ordered fakeable state machine with read/write callbacks and failure
tests; HAL adapter packs {0,0x80}/code/1 byte and inverts Hal_Iic 0=success to
DEV 1=success, end-to-end fake-Hal test passes. PLAT_DRV_GetModuleBufInfo is
a literal return0 stub and is reproduced/tested; HAL_Demod_User_Initialize
pulls in the SAL tuner/LNB subsystem: HAL_TUNER_Init resolves four IIC bus IDs
via DEV_IIC_GetDescription, SAL_DEMOD_TUN_Initialize builds SI2151/MxL661 +
AV2018, tuner type comes from profile TunerTypes/TunerType (EFSL decoded in
EFSL-TUNER-IDENTITY: hwprofile value Si2157, vendor compares only Si2151, so
SAL 0xd/NdNim 0xc on layout14), and
SAL_LNB_Initialize calls RT5047. mod_tuner is intentionally not wired rather
than faking tuner init or touching IIC early. ASan/UBSan clean, full suite all
tests passed, ARM mod_panel builds. No panel/tuner hardware; curve default off.
PANEL-CURVE-NIM-DTV.

EFSL tuner identity, 2026-11-06: ROMProfile container decoded (EFSL header,
root/entry tables, 20-byte hashed entries; getUniqueID seed0xf1d3b597 and
shift remainders from __aeabi_uidivmod). mb230_hwprofile/swprofile MD5s match
TV /conf (1b063b2c.../a1d9e5e8...). hwprofile TunerTypes/TunerType="Si2157";
FUN_0084abb8 compares only "Si2151" and DEV_INI_Init sets layout14, so the
firmware selects SAL0xd/NdNim0xc (not Si2151=8). common/efsl_profile.c +
common/tuner_identity.c reproduce that with bounds checks; host, MD5-pinned
corpus, ASan/UBSan, full suite and ARM/qemu pass. mod_tuner still unwired;
MxLWare601 init/HAL tuner/LNB backend open. EFSL-TUNER-IDENTITY.

MxL661 tuner init backend, 2026-11-06: recovered SAL type0xd: MxLWare command
buffer, Ctrl_Write/ReadRegister via DEV_IIC type4 addr0xc0 (0xfb pointer,
0x20000000 read), MxL_OverwriteDefaults 26x3 {reg,mask,value}, default config
11 words, and the exact 41-write/5-read order (reset, defaults+RMW31, xtal,
IF-out incl. stale cfg[3] reg6/7 branch, AGC RMW8/9/5e, power-up0b). Added
common/mxl661.c + common/tuner_hal.c (bus IDs from desc+0x19, Hal ctx
{bus,reg,0,0,400,0}, clz success); host, focused ASan/UBSan, full suite and
ARM/qemu pass. mod_tuner still unwired: AV2018/dvif/LNB + NIM chain remain.
TUNER-MXL661.

Tuner bring-up/ownership, 2026-11-06: read-only TV fds show stock aurora
PID1774 owns /dev/i2c-0..5, /dev/ntkiic0, /dev/ntgpio, /dev/ntkdvif,
frontend0; appmgr owns /dev/ntkgpu. AV2018 constructor data-only and
GetTunerResponse=return1; HAL_Demod_Init(0) opens/caches dvif, 0 normal/1
error; HAL_dvif_open returns cached handle; SetTunerType ioctl0xc0044485 maps
0xc->0xc,5/7->5,6->6,default8; RT5047=LNB_EN (GPIO index5) SetLevel, left
unbound (/dev/ntgpio owned). Corrected Hal IIC ctx to 24 bytes
{bus,addr,subaddr_len,0,timeout,0} (100 type0/400 type4), added MxL661 DEV
adapter (0xfb pointer), sequence layer and default-off tuner.hw_init gate
(host -ENOTSUP; TV builds mod_tuner.so sha256 8cd06b7b... linking libNDAL3).
Host/ASan/full/ARM-qemu pass. NIM state/Connect2HAL equivalents and RT5047
LNB_EN descriptor+Hal_Gpio adapter are wired behind the gate; the NIM tuning
subset (path map, open/close, lock/strength/quality) is wired into the
module table. MxL661 DVB-T/DVB-C case 9/0xd/0xb RF/IF and the typed
SetChannel/GetChannelStatus mapping are implemented (common/mxl661_rf.c,
common/nim_tune.c); a real tuner.backend=hal NIM backend (common/nim_hal.c,
requires tuner.hw_init=1, terrestrial only) wires the ops into mod_tuner;
the raw 0x5c channel record and the verified 0x180 lock/strength/quality
fields are parsed/tests; the 0x180 tbb dispatch/case targets are recovered and every
output map is implemented (types 1/2/3/6/7/8; types 4/5 return 0 with no output). The
earlier type 6/8 frame claim was corrected; vendor-stack output slots are zeroed
deterministically and type 2/7 out[14] is preserved. The analog NTSC/PAL/SECAM
case 9/0xd/0xb tails are implemented too (common/mxl661_atv.c); the vendor
tables are loaded at runtime from the TV's own aurora.elf, CRC32-checked, never
embedded or distributed. The analog tuning path is wired into the NIM HAL backend
(oa_nim_hal_set_atv -> program_atv -> oa_mxl661_tune_analog; module
config tuner.analog=1 with standard/if/xtal), and analog monitor/
signal use the recovered SAL_TUNER_MxL661_GetATVStatus 0x2b/0x2c
lock decode (strength/quality are not in that contract). Analog scan
stepping is wired (analog_scan/start/stop/step/dwell, host stub test);
the case-9 per-address calibration remains. First tuner takeover 2026-11-06:
libNDAL3 Hal_Iic_Init is required in a replacement process and was added;
MxL661 init, demod/tuner/AV2018/dvif/SetTunerType/LNB and HAL connect all
passed, but the NIM task saw a NIM-DTV IIC code-21 NACK (failed_step=5). The
module's own failed-step start gate was later corrected: the vendor's task
tolerates every IIC failure and still signals init-complete at 0x00860252, and
WaitInitComplete only waits on DAT_01936fb0. The helpers are
_dev_nim_dtv_IIC_Read/Write over DEV_IIC i2c-0/slave 0x80; +0x48 is the
HAL_Demod_User_PowerControl power-down path, not a power-up prerequisite.
Second run 2026-11-07 with mod_tuner sha256 cf361243...: service started
(status started, services tuner:v1), kernel logged ki2c [i2c-0] Dev NACK,
tuner-scan 1 (DVB-T) and tuner-scan 4 (analog) returned ok and tuner-state
advanced. No RF source: progress/services are the synthetic scan state
machine and lock 1 is not independent acceptance. Vendor-channel path
2026-11-07: HAL_Demod_User_Initialize/SetChannel are Aurora-only, so their
DVB-T body was reproduced with the recovered 0x5c record, MxL661 program and
libNDAL3 HAL_Demod_Set behind tuner.vendor_channel=1; host tests and a no-RF
TV run pass (tuner-scan 1 ok/25-50-75; analog retry ok after the DVB-T scan
reached DONE; the first analog request correctly returned -EBUSY). Restored
by wdtctl set 10; latest stock appmgr 1562/aurora 1765, staging/socket absent,
profile unchanged. TUNER-TAKEOVER/TUNER-VENDOR-CHANNEL. SI2151 is the full
Silicon Labs patch/property driver, not this profile's path.

Panel backlight 2026-11-07: read the stock process read-only for calibration:
GPIO descriptor 0x6c -> pin108 -> PWM channel0 via astPwmBasePin (0x175f320);
gu32PanelFreqInHz=30000, genPwmdimMode=0, gstBacklightPara level1000. Corrected
mod_panel defaults (30000 Hz, panel.mode0; open mode1) and tests. A first stage
mistakenly contained the real mod_plat (stale stub) and ran the full plat HAL;
it was restored by reboot and is not panel acceptance. Rebuilt the actual
plat_stub (37f8f320...; later named plat 97ef7656... for the VIN harness) and ran cleanly at 50%: panel loaded, /dev/ntkled fd6
open, panel-state50. Brightness is not measured/owner-confirmed; panel
power/resume remain open. Restored by wdtctl set10: latest stock appmgr1577/
aurora1774, level1000, freq/mode30000/0, profile/fb unchanged. PANEL-BACKLIGHT.

Audio/CEC read-only group 2026-11-07: stock pre-state captured (snd controlC0/
C2/C3, i2c-3, video28, CEC major229 no node; mixer values0; amp regs1b/05/05;
profile/AQ/fb/backlight). Staged d8d2006a... with plat stub + audio_amp_profile
+ audio_curve + audio + cec; all started. amp-profile 12Watt/27/5/5/128,
audio-curve50 8137, audio-state enabled0 volume-1, cec-state owner1 audio1
supported0 local1. No audio/CEC device fds and no volume/mute/amp/CEC bus
operations; read-only probes unchanged. Fixed config key amp_profile.hwprofile
(not audio_amp_profile.hwprofile); the typo caused EINVAL. Restored by wdtctl set10:
latest stock appmgr1564/aurora1764, same fds, probes0 and1b/05/05, profile/AQ/
fb/backlight unchanged. Not audible/CEC acceptance; native backends open.
AUDIO-CEC-TAKEOVER.

CEC native backend 2026-11-07: added cec_authority_mem (read-only /dev/mem page
0xfc040000+0x200; bit1 was set, mirror 0x000001ab), cec.enable/device/poll
config, async owner acquire/receive/send with policy reply queue, and
cec-open/cec-close/cec-send/cec-state. Host tests pass; ARM core 88bb2906...,
mod_cec 10ef4b50.... Hardware attempt stopped stock but the kernel thread
DRV_CEC_CALLBAC (pid2929) kept the exclusive KER_CEC lock; raw open returned
EPERM (CEC Try lock fail), so no frame TX/RX. Reboot restored stock aurora1740
with its own callback thread2937; no node/stage/socket. Close-path follow-up:
ICE_CECClose is a stub, PLAT_CEC_Close has no internal caller, and a new
process's NDAL_VideoExt_CEC_Init(NULL) (with or without open) reports success
but leaves the orphaned thread; no tested userspace stock-close trigger was
found. Raw takeover needs an early boot-order start or shared stock-owned
monitoring. CEC-RAW-BACKEND.

Amp transport 2026-11-07 (offline): recovered DEV_GPIO_SetLevel/SetDirection.
Pin<200 -> linkable Hal_Gpio_Write/Config (0 success; issue the mutating 670a
claim); pin>=200 -> (pin+0x38)&0xff with level0->STBC cmd3, level1->cmd2.
NDAL_VideoExt_STBC_SetStbcGpio returns the ndcommon ioctl boolean (1 success/0
failure) and needs the global fd from NDAL_VideoExt_OpenDevice(0,index).
common/amp_board.c + common/amp_vendor.c compose both with the I2C session into
oa_amp_init_io; check-amp-board/check-amp-vendor pass; ARM references only the
three exported vendor symbols. No module consumer, hardware run, paired
shutdown or audible acceptance. AMP-TRANSPORT.

Amp module 2026-11-07 (offline): audio_amp v0.1 publishes audio.amp:v1;
amp-init submits one Init to amp_owner, amp-state polls completion/caches.
audio_amp.enable=0 default; enable=1 needs plat ready, loads the profile, opens
/dev/i2c-3 and seeds the owner from the recovered aurora.elf cold-boot image
(vaddr 0x17640e8, FNV 0xab635b86). Quiesce unpublishes then joins/closes on a
worker. Host disabled/fail-closed lifecycle test, ARM build and TV `--check`
pass. First hardware runs 2026-11-07: a stale core run submitted nothing; with
the rebuilt core, real mod_plat + audio_amp ran, amp-init completed (`result 1`,
`reset 0`, `mute 1`), the init-muted amp NACKed the read-only probe, and the
new `amp-mute 0` restored I2C and readback `1b/05/05`. Stock runtime image
matched the embedded baseline plus configure patches. Audible/owner-listening
confirmation and paired shutdown remain. Restored by wdtctl set10: latest stock
appmgr1575/aurora1777, source5, profile/fb/backlight unchanged, no stage/
helper. AMP-MODULE. Amp shutdown 2026-11-07: the AD82587 vtable leaves Term
(+0x54), PowerDown (+0x68) and GetPowerDownStatus (+0x6c) NULL and Close is
empty, so this board has no vendor paired shutdown; DEV_AMP_Term/PowerDown are
no-ops. The module closes I2C on quiesce and does not invent a mute/reset on
stop; standby/amp-rail policy is a separate MCU/panel/power concern. Audible
confirmation remains. AMP-SHUTDOWN.
Amp balance 2026-11-07: recovered AMP_AD82587_SetBalance (regs4/5, 127/50
formula, 0/50/100 boundaries) and added amp-balance/set_balance with host
formula/CLI tests. AMP-JOBS moved mute/balance to typed owner worker jobs
(gpio(1) level mapping, reg4 then reg5) with typed completions; later results
never overwrite the Init result and failures leave caches unchanged.
check-amp-owner-jobs and check-audio-amp-jobs pass; ARM mod_audio_amp
67d34652.... SetVolume is reg3 prescale+readback, SoftMute reg2 0x0e, HP_Mute
GPIO0xc3; unwired. 2026-11-16: SetVolume/GetVolume (reg3 write+readback) and
SoftMute (reg2 OR 0x0e / AND 0xf1) are wired via `common/amp_controls.c`,
general `oa_amp_i2c_read_regs`, typed owner jobs and `audio.amp` v3 behind
default-off `audio_amp.extended_controls` (`check-amp-controls`,
`check-audio-amp-jobs`, full suite rc=0, ARM `mod_audio_amp.so` `5cfe5825…`);
no hardware/audible run. 2026-11-17: HP_Mute wired from the embedded-DTB
descriptor (func_pin_tbl HP_MUTE id 0xc3 pin 207 output normal high active
low; EARPHONE/HDMI entries match live queries) through
`oa_ad82587_hp_mute`, board `hp_mute={207,1,0}`, a typed owner job and
`audio.amp` v3 (`amp-hp-mute`); board STBC dispatch corrected to pin>=200.
`check-amp-controls`/owner/audio_amp tests pass, full suite rc=0, ARM
`mod_audio_amp.so` `728feca7…`; no TV GPIO write. AMP-BALANCE, AMP-JOBS.
Agent review 2026-11-07 (Grok): fixed CRITICAL MAP_FAILED authority mapping
(commit f323673, regression test), the HIGH authority lifetime across a
timed-out quiesce (keep the mapping until join succeeds; check-cec-authority-
lifetime), the HIGH CEC suspend/resume state/worker join (clear session,
cleanup worker, resume reopens/re-acquires; check-cec-suspend-resume), and the
HIGH IR helper framing/record/CLOEXEC/reap defects (bounded read, 8-byte
static assert, child CLOEXEC sweep, WNOHANG-only bounded reap; check-ir-helper,
IR-HELPER), and the HIGH amp mute/balance on-the-loop defect (typed
INIT/MUTE/BALANCE owner jobs, ordered single slot, typed completions;
check-amp-owner-jobs/check-audio-amp-jobs, AMP-JOBS); mod_cec c8f4138c...,
mod_ir 87d2f16b..., oa-ir-blast 36ef3665..., mod_audio_amp 67d34652....
All review HIGH items are fixed, and the tuner p4 MEDIUM is fixed (demod[4]
keeps 0..2; check-tuner-backend, TUNER-P4; mod_tuner 1896d578...). Panel HAL
errors are fixed too (Open/Set 0 fails, failed open retries, last applied
percent reported; check-panel-curve, PANEL-HAL-ERRORS; mod_panel 46a3c3ff...).
The CEC reply queue is fixed (failed record dropped, no reply after close,
release clears; check-cec-reply-queue, CEC-REPLY-QUEUE; mod_cec 5083aee9...).
The last MEDIUM, amp Init retry/suspend, is fixed too (failed Init can retry,
success stays final; suspend tears down owner/I2C, resume restarts;
check-audio-amp-jobs, AMP-RETRY-SUSPEND; mod_audio_amp 1c9553a3...). Only LOW
items remain. AGENT-REVIEW.

Input/PVR group 2026-11-07: live settingsDB source5/previous4/volume0;
stock owns video28 BLAST, ntkdvif, video20/21/24, demux0 and DVB nodes.
Preflight found mod_ir missing -ldl on TV (fixed; libdl NEEDED). Two BLAST
runs hung the single host thread in blast_io_get_key; a poll-readiness gate
did not help, so both were killed and stock rebooted. Clean run with
ir.blast=0: plat/source/ir/pvr started; source-select 17 (vin3) then 0 (vin1);
PVR add id1/list/cancel state3; source stayed5. BLAST_RX now runs in the
killable oa-ir-blast helper, which owns /dev/video28 and writes fixed 6-byte
records to a pipe2 stdout; mod_ir emits on the loop and kills/reaps the child.
Host fake-blocking test passes. Hardware ir.blast=1: host main
poll_schedule_timeout, child oa-ir-blast blast_io_get_key; source/PVR commands
responsive; quit clean, no helper; reload changed helper 6277->6300 and quit
clean. Packaging verified: all/core/stage build and manifest oa-ir-blast,
install puts it in BINDIR, config `ir.blast_helper=oa-ir-blast` resolves via
/proc/self/exe. Physical remote press is still unverified. Final restore by
wdtctl set10: appmgr1562/aurora1766, source5, fds/profile/fb/backlight
unchanged. PVR is the offline stub, not DVR hardware. INPUT-PVR-TAKEOVER /
IR-BLAST-HELPER.

audio_amp_profile on-TV ARM check, 2026-11-06: TV /conf/mb230_hwprofile.bin
md5 1b063b2cc7faa8b92c0f843921e561c7/24514B matches the local artifact. Staged
build-tv-v3 openaurora (sha256 c03a68a1...) + mod_audio_amp_profile.so
(cce8e2da...) in /tmp/oa-amp-verify, hash-verified, ran with only that module
and the real profile with cleanup_delay_ms400. amp-profile prescale27; first
reload failed with cleanup pending, amp-profile ENODEV; retry after0.7s ok and
prescale27; stop gate failed then completed after0.7s; unload/quit ok. Staging
removed, no openaurora left, stock Aurora still PID1781 (TV was woken from
standby). Proves ARM/glibc module + gate + real profile data, not amp writes or
audible output.
SERVICE-DB-QUIESCE.
CHANNELS-QUIESCE.

Real VIN HAL device simulation, 2026-11-06: the shipped ARM libNDAL3.so
Hal_Vin wrappers and the real ARM mod_source.so run under qemu against an
LD_PRELOAD fake /dev/video20. Hal_Vin_Open(0) opens /dev/video20 (not
/dev/ntkdvif), SelectInput is ioctl0xc0045627 (id3 HDMI1, id66 HDMI3),
SetStreamStart is ioctl0x40045612 (on1), Close is close. The real module's
reload/stop async gate closes on the worker before reopening. libNDAL_EX.so
supplies gs32Ndp_PQ_fd; ALSA/V4L2/nteec/mhash libs are staged. check-vin-real.
Not the kernel driver, V4L2/HDMI routing or TV acceptance. VIN-DEVICE-SIM.

Stock Apps-grid pulse capture, 2026-11-06: read-only fb1 sampler over the
Markt/Netflix cells (700x280, effective ~37ms) captured 10 stable pre frames,
one redraw at t=53ms (bbox 33,30 620x230, 45,745 px), then 16 identical post
frames through 621ms. The full-screen Apps grid focus change is an instant
redraw, not a 300ms scale/glyph pulse; do not apply the sublauncher records
there. Initial BGRA-as-RGBA PNGs were blue-shifted and were corrected; the
hash analysis is unaffected. SubLauncherDialog capture remains. APPS-PULSE.

Control client, 2026-11-05: `oa-client` now defaults to a 5 s bounded timeout
and supports `--no-wait`; the silent-server test covers 1.02 s timeout and
0.00 s no-wait. `mod_ir` keeps `/dev/ttyS2` closed when BLAST succeeds unless
`ir.device` is explicit, removing the common dual-open reload stall. `mod_ir`
now has the ABI 3 worker cleanup gate: `m_quiesce` transfers UART/BLAST fds and
libdl handles, returns EAGAIN while closing, and a later retry completes. The
pty + 400 ms-delay test shows fail-fast reload, responsive status and successful
retry; host/ARM builds pass. Later gates: i18n, settings, ui_vendor,
ui_engine, display, source. OA-CLIENT-ASYNC-2026-11-05. The host now also has
additive `load-batch`/`start-batch`/`stop-batch`/`unload-batch`/
`reload-batch`: one lifecycle operation per loop turn, an immediate `queued N`
reply (64-entry FIFO, `dropped M` on overflow), and `poll_once` skips its wait
while entries remain. Teardown/reload order is consumers first because a
loaded consumer keeps its provider hold. Fixture and real-socket tests pass;
the scheduler is not used because its contract forbids lifecycle calls.
Limit: one slow lifecycle call still blocks that turn.

Temporary takeover, 2026-11-05: openaurora owned fb1 while `aurora.elf` was
stopped. Vendor Startpagina was the live skin. Right through the shipped IR
parser focused Netflix after the Lua script was unloaded. `skin absent` fell
back to vendor (`fallback 1`, error 5). Suspend and resume repainted the
portal. A direct relaunch of `aurora.elf` missed the appmgr environment, left
fb1 at 1280×1440, and the remote did not work. The owner had the watchdog
reboot the set. Stock boot is back (aurora PIDs 2328 and 1775, fb1
1920×2160, pan 0,0). The owner confirmed it is in control. `/buffer/oa-takeover`
removed. `/conf/oa_boot` still absent. Not cold startup. TAKEOVER-2026-11-05.

BACK AV IR follow-up, 2026-11-05: owner set BACK AV and confirmed the physical
remote works there under stock Aurora. A first takeover with real `mod_plat`
showed `/dev/ttyS2` `rx:0` and no BLAST keys; repeated protocol changes hit the
kernel BLAST open limit. That was not an MCU-only path: reading the live stock
process showed the BLAST common fd **222 = `/dev/video28`** and RC type **1**
(protocol 4). `NDAL_VideoExt_BLAST_RX` returns **0 when a key is present**
(nonzero is the no-key path) and needs a `v4l2_open` fd. With a clean takeover
and `plat_stub` + `mod_ir`, the physical Right/Down/Up/Left keys decoded as
profile RC **22/19/20/21**; `0x800` is the RC5 toggle and `flag` is
0=press/1=release. `mod_ir` now defaults to `ir.blast=1`,
`ir.blast_video=/dev/video28`, protocol 4 and emits the RC code directly; ttyS2
stays a fallback. `wdtctl set 10` restored stock (PIDs 2186/1782, appmgr 1580,
BACK AV `m_current_source=1`); staging removed. The later full portal run
accepted the physical-remote path and both reloads; see TAKEOVER-FULL.
TAKEOVER-IR-2026-11-05.

IR-IPC-2026-11-05 (host, no TV): `tests/ir_ipc.cjs` drives the real
`openaurora` Unix socket with plat/recorder/ui_engine/ui_vendor fixtures and
`ir.device=`/`ir.blast=0`. It covers `input:v1`, `key 22` navigation, stop
→ENODEV, start, `reload ir`, live `reload ui_vendor`, ui_vendor stop/start,
unload/load ir and clean exit. `make -j24 check-ir-ipc`,
`check-ui-vendor-ipc` and `check-ui-nav` pass. The BLAST/v4l2 backend and
physical IR remain TV-only; no HAL device was opened.

SETTINGS-QUICK-CAPTURE-2026-11-05 (host, no TV): added
`tests/ui_settings_quick.c` and `make capture-settings-quick-real`. The
shipped `paint_settings` path paints the workbench `settings_rail/top/cat`
assets at 0,180/0,240/0,440 over (13,14,14); the recorder snapshot is
byte-identical to the on-TV fb1 quick-settings capture (`capture_compare.py`
AE=0, max=0, 0/2,073,600 changed). Full `settings_list` panel, live
text/focus, Mesa/transformed frames and scanout remain open.

SETTINGS-PANEL-CAPTURE-2026-11-05 (host, no TV): `tests/ui_settings_panel.c`
now accepts `OA_SETTINGS_REAL=1` and uses the real workbench UI dir;
`make capture-settings-panel-real` clears transparent, blits the 780x1080
OAI1 panel at 0,0 with no focus row, and compares the recorder crop to
`settings_panel.rgba` via `tools/panel-source-compare.py`: AE=0, max=0,
0/842,400 changed. Setting `OA_SETTINGS_SEL=0` and running
`make capture-settings-focus-real` captures the focused panel and compares
the 20,186 750x66 row region to `settings_focus_0.rgba`: AE=0, max=0,
0/49,500 changed. `OA_SETTINGS_TEXT=1` plus
`make capture-settings-text-real` enables the live labels/values/fonts and
matches the full vendor `settings_panel.rgba`: AE=0, max=0, 0/842,400 changed.
Panel -> quick tiles -> panel -> portal navigation still passes. Settings
acquisition/editing, other focused rows, animation, Mesa/transformed frames
and scanout remain open.

PORTAL-CAPTURE-2026-11-05 (host, no TV): added `tests/ui_portal_quick.c` and
`make capture-portal-real`. The shipped portal path paints the workbench
`title`/`rail1..5`/`card_*` assets with focus rail2 and the default nine-card
row. The recorder snapshot, composited over black with
`rawrgba-to-png.py --over-black`, is byte-identical to the on-TV fb1 portal
capture (`capture_compare.py` AE=0, max=0, 0/2,073,600 changed).
`capture-portal-card-real` sends two Right keys and matches the on-TV Prime
Video focused-card capture at the accent fill 394,473 with AE=0. Live extra
cards, rail-highlight/title-slide animation and GPU/scanout remain open.

SOURCES-CAPTURE-2026-11-05 (host, no TV): `tests/ui_sources_quick.c` and
`make capture-sources-real` paint the Bronlijst 780x1080 `#BE1E2D` panel,
focused row 0 at 18,152 and the workbench `src_*` assets. The composited
recorder frame is byte-identical to the on-TV `ui-sources.png` (AE=0, max=0,
0/2,073,600 changed). Row 0 only; other rows, animation/interaction and
GPU/scanout remain open.

Lua screen flash, 2026-11-05: staged `/buffer/oa-lua-screen` (hashes matched
before exec) started `display_fb`, `ui_engine`, `lua` and `ui_omarchy` with
`ui.omarchy.lua=1`. Skin status was `active omarchy`, fallback 0. The owner
saw one green flash, the script theme 20,180,40. The following fb1 frame was
stock "Geen signaal" and contained no green samples. `stop display_fb` stayed
cleanup-pending; quit exited before that restore finished. Staging removed;
no `openaurora` left; stock PIDs 1967/1785. Not cold startup or owned scanout.

LIVE-TV-ACCEPTANCE-2026-11-05 (on TV, temporary `/buffer` staging): owner
authorized full control. Current ABI 3 core/modules (38 staged files, hashes
matched) ran from `/buffer`; epg/tuner/pvr/lua loaded/started/reloaded, PVR
add/list survived reload, Lua lifecycle passed. `display_fb` bound the
vendor-initialized fb1, saved a 16,588,800-byte snapshot, painted the magenta
self-test band, and restored the blank pre-test frame after async stop retry.
The full display_fb/ui_engine/settings/service_db/image_decode/ui_vendor stack
then painted the "Startpagina" portal (5 rail items, 12 cards), survived a
`reload ui_vendor` with state restore/repaint, and restored fb1 on shutdown.
The new `key` command fed real NEC frames through mod_ir (UART empty), moving
card focus, opening the Bronlijst source list and, with the full asset set, the
Beeld settings screen; Exit returned home. NDAL `tuner-scan` returned EBUSY against the stock-owned frontend0; the direct
Linux DVB EIT filter opened but saw 0 sections with frequency=0. Found/fixed
GLIBC_2.27 libm linkage in display modules (now ≤2.17). Staging removed; stock
PIDs 1967/1785 and vendor aurora.elf intact. LIVE-TV-ACCEPTANCE. Limits:
temporary vendor-initialized fb1, blank stock UI, no cold startup/native
scanout/live EIT/DVR recording.

Optional ui.lua, offline, 2026-11-05: shared Lua 5.4.9 service (`mod_lua.so`,
not a skin) for every UI skin. Host `check-ui-lua` and `check-ui-skin` pass;
full host `make check` is 434 ok and `verify.cjs` 45 groups. Leak-enabled
ASan/UBSan `check-ui-lua` passes. ARM/qemu `tests/ui_lua` passes
on glibc 2.23; `oa.fetch` success is host-only because qemu-user cannot exec
host python or curl. The glibc hard-float link uses the TV libm (math symbols
stay at GLIBC_2.4) and the curl pipe is `pipe2`, so the module does not
reference `fcntl@GLIBC_2.28`. `oa.aurora` adds an opt-in, gated
`ui.lua.control` bridge (read-only queries or deferred socket/CLI commands;
no raw shell/device access, no MCP listener). Not television startup or
scanout. See openaurora/docs/LUA.md.

Current review: AGENT-REVIEW-2026-11-05 audits8ebacd2..40f2f66 and its changed
TODO checks. The actual production decoder DSO now runs on every vendor-class
comparison input under ARM/qemu; external library oracles alone did not establish
that before. All maintained variants and the two durable foxxum JPEGs match.
CLI image-decode now rejects provider dimensions beyond the documented axes/
byte limits before hashing, including ARM32 overflow cases; buffer/service
cleanup under hold is tested. Grid firmware was independently decompiled;
the zero-mask result stands, with the supporting right-edge subtraction fixed.
Fresh10ca8ac instructions also expose a missing second left inset in the actual
button right edge; helper and nonzero-inset tests are corrected. Portal zero-
inset geometry is unchanged; no native-getter execution/visual parity claimed.
See the review report for current test/TV evidence and remaining acceptance.
Fresh strict host make check, focused leak-enabled ASan/UBSan and ARM/qemu
decoder/control checks pass. On TV the9 PNG/2 DMR image unit passes lifecycle/
error cases; two foxxum results match qemu SHA256 exactly. Verified15-file/
659563-byte staging removed/no helper; boot71f7eb63-727f-4b9a-a9c7-2b04dc3f9197,
vendor pair1967(zombie)/1785(live) and no-reset marker unchanged. tvssh sent
WoL initially. No framebuffer/device operation or persistent deployment change.

STOCK-APPS-GRID-PARITY-2026-11-05 (host/offline + read-only fb1): captured
the real stock full-screen Apps page via DIAL virtual-remote navigation and a
read-only fb1 shot (artifacts/protocol/stock-apps-grid.png). Added a stock
layout mode to paint_apps using background_fullscreen, solid #481730 top strip,
Apps title, 294x165 tiles at cell+7,+7 on 310/230 pitch, focus painting only the
orange cell backdrop, Markt label and white-on-#811924 scrollbar.
stage-apps-grid.py and apps_grid_stock produce a fixed firmware-dump offline
candidate. The focused tile measurement is 294x165, not full-cell: that fix
took Markt MAE8 3.343 to 0.185. JPEG thumbnails are now staged with TurboJPEG
TJFLAG_FASTDCT, matching the shipped hal::JpegImageDecoder (VENDOR-DECODER-DIFF);
that took the 384x216 DAZN cell from 1.647 to 0.776. Manifest comparison
improved from AE29.56%/MAE8 75.38 to AE0.0629%/MAE8 0.160 (top 0.0035%,
grid0.1125%, scrollbar0.0168%). The tile scaler is the recovered vendor
GL_LINEAR_MIPMAP_LINEAR path (createTexture 0xb32eb0, UIImageScalingType 1,
glGenerateMipmap), implemented in common/canvas.c and used by mod_display and
the recorder. Host423 ok, verify45. Limits: exact vendor bitmap fonts; Mali's
exact mip-generation kernel is implementation-defined (box assumed); residual
per-cell sampling/source differences; fb1 not HDMI/cold-start scanout.
DIAL navigation changed only the stock UI screen; no settings/source change.
Staging removed.

STOCK-APPS-GRID-TWITTER-2026-11-05: a new BACK AV stock oracle focused
Twitter on the live page. The firmware window moves by one row, not a 15-item
page: `SVGGrid::onDownKey` 0x10cb938 calls `moveWindowDown(columns)` when the
focused row reaches the last visible row, and `FullScreenGrid::onNextKey`
0xd20530 does the same at the last column. Selection 22 therefore has
`first=10` (DAZN/DW/YouTubeMusic rows), matching stock; the old `first=15` was
a full-page assumption. `ui_vendor` inserts the Markt tile ahead of the 23
parent-1 rows when absent and draws focused non-Markt labels with EF41 font 4
in `#261719`. Live-DB full-image AE0.0619%/MAE8 0.158 against the stock
Twitter capture; label glyphs match exactly but both Twitter and YouTube
Music are 2px left (residual, not patched to the capture). Focused
`make -j24 check-ui-apps-grid` passes. STOCK-APPS-GRID-PARITY follow-up.
2026-11-17: the 2 px cause was ink-bbox centring; the firmware centre path
uses physical width + first-bearing adjustment. `common/apps_label.c` now
calls `oa_font_text_draw_line` alignment 3, `check-apps-label` distinguishes
the rules (old placement exits 134), and the re-rendered Twitter label bbox is
918..998 vs stock 919..999 (1 px left, down from 2). The remaining pixel is
the unreduced rowItems-377 text/mRowM HorizontalMaskScaleTransform; no fitted
+1. Full host suite rc=0. Evidence:
artifacts/analysis/ui-apps-grid-label-2026-11-17/.

CHANNEL-RUNTIME-ORDER-2026-11-05 (host/qemu + read-only fb1): added a
channels module/parser for the recovered ACTIVECHANNELLIST XML (order-preserving,
512-row bound, entity decode, transactional replacement) with
channel-ingest/clear/state/list. ui_vendor prefers a runtime snapshot with an
amber "RUNTIME ACTIVE LIST - LCN/VISIBILITY UNAVAILABLE" marker and keeps the
stored red fallback. Unit/socket/recorder tests pass; host423 ok, verify45;
ARM/qemu passes. ACTIVECHANNELLIST still has no LCN/visibility and no live feed
exists (testtool disabled). (The later live apps-grid/Twitter captures (2026-11-05)
supersede the old "capture absent" note; see STOCK-APPS-GRID-PARITY.)
2026-11-17 CHANNEL-LIST-GEOMETRY: the p0/04 capture plus BinSVG 80
(`DialogAdvancedChannelList.svg`) give panel 0,0,780,1080, banner 0,0,780,162,
tabs 12..262/264..514/516..766 y100..159, filterInfo 123,50,766,95, list
19,179,769,1090, rows 19,195 748x66 pitch75 (11 visible), focus #FE9419 with
40 px #7E000A number/name and 34 px white normal text. `common/channel_layout.c`
+ `check-channel-layout` pass. 2026-11-17: default-off `ui.channels_stock=1`
paints the stock screen with vendor font records 7/12/4/16/18/1;
`check-ui-channels-stock` and `check-ui-channels-stock-capture` pass, the
latter at panel MAE8 2.314/banner 1.393/tabs 0.132/list 2.510/focus 1.510/
row2 2.581/scrollbar 8.319 against the corrected p0/04
capture. The `channel_small` header icon is drawn/staged, Up/Down/Select/Exit
is tested, portal rail 3 (monitor/Zenders) opens the screen only with `ui.channels_stock=1`; the default rail path is unchanged, and the renderer/
input prefer the ingested runtime active list (3-entry test -> Runtime A). The
scrollbar is wired from createScrollBars (768..771 x 195..1011, 11 visible,
min 36); the 67-row fixture yields 133 px (capture 134, 1 px edge). Tabs use
captured ink anchors and the 1 px border (MAE8 0.132), subtitle font 5. The
provisional screen remains default; live EASI, paging and scanout remain open.
2026-11-18 CHANNEL-KEY-PATH: AdvancedChannelListDialog gives Left/Right tab
bar focus (onLeftRightPress 0x00e7e23c), Up/Down list (0x00e7ad28), Select per
pane (0x00e7e2e4 displayFilter/displayService/displayEdit), digits ->
GotoServiceDialog (0x00e7cb18), MENU -> portal 0x29a and GUIDE -> nav 0x0b
(EPG). The stock mode tracks chan_tab and moves the white pill; Select emits
only on the watch pane. Edit pane and GotoServiceDialog remain open. 2026-11-18
CHANNEL-FILTER: ChannelListFilterSortDialog (ChannelListFilter) uses BinSVG 636
(panel 60,117,666,467 #494949, 70 px settings rows, 5 visible) with
CHANNEL_TYPE/FILTER_TV_RADIO_LABEL/FREE_PAY_LABEL/FILTER_LETTER_LABEL/
SORT_LABEL items; `common/channel_filter.c` + check-channel-filter and the
`ui.channels_filter=1` popup (Select on the filter tab; Up/Down item,
Left/Right value wrap; Select/Exit close; apply not implemented) with the
Dutch stock-filter.png. 2026-11-18 CHANNEL-EDIT: ChannelEditOptionsDialog
(ChannelEditOptions) uses BinSVG 100 (panel 0,35,780,1080, strip
0,160,142,1080 #010101@6/10 -> 103, content 142..782 #3F0B13, list
152,211,768,1059) with ADD_TO_HOME/MOVE_TO_POSITION/DELETE|REMOVE/EDIT_NAME/
LOCK/FAVOURITE+TAG/TAG_ALL and the recovered visibility conditions
(`common/channel_edit.c` + check-channel-edit); `ui.channels_edit=1` opens it
on Select over the edit tab, actions not implemented, Dutch stock-edit.png. 2026-11-18 CHANNEL-GOTO: onDigitPress 0x00e7cb18 opens
GotoServiceDialog (GotoService; DialogGoToService.svg 116: main_rectangle
0,0,540,239, authored serviceNumber -133,98,377,298; entry mode 11/font 15,
states 395..398, 1500/3000 ms timeout, getNumericContents/service lookup,
result -> setSelectedItem). `common/goto_service.c` + check-goto-service;
`ui.channels_goto=1` opens on `ui.goto_digit_base` digits (0=off; Select id 53
collides with ASCII '5'), Select resolves runtime RSN else lcn/channel_no and
moves the focus, Exit cancels. 2026-11-19 live capture **corrects** the former
placement: `onDigitPress` skips the modal on an empty list (cbz e7cb44); the
live 1500 ms dialog is a flat 167x167 #481730 box at (41,45)..(207,211) with
white digit ink centred at (125,127) over the unchanged channel screen, not a
white panel at 122,198. Transform is firmware-exact: record 116 tag-2 =
`../png/volume_bg.png` at matrix(1 0 0 1 15 23); the asset (hash 0xb72d0a70,
220x210) has an opaque #481730 core at image 26,22..193,188 -> screen
41,45..208,211 (168x167). `common/goto_service.c` carries that box/ink;
ui_vendor paints only the box and guards on a non-empty list. Multi-digit
entry: digits append up to 4 (ctor arg), each restarts one single-shot timer
(1500 ms; 3000 with the keys-shortcut dialog), Select or expiry runs
findServiceAndEndDialog, Exit 0x21f/0x28b dismisses; ui_vendor arms/resolves
and disarms it (`ui.goto_timeout_ms` is the test override). Show animation:
SVGDialog probes standard-name ids 0x39..0x40; record 116 -> slide down
(type 5), 1000 ms, 150 ms tick, applied by the graphics context above fb1.
Candidate stock-goto.png regenerated. The same
read-only DIAL+fb1 pass captured the populated channel screen, EPG empty
state, sources screen, edit pane and portal rails; one "Toevoegen aan Thuis"
action wrote settingsDB (LauncherItem 53→54 rows, no visible rail change, both
DB copies archived). TV restored to standby, staging removed, no helper.
STOCK-UI-LIVE-CAPTURES-2026-11-19. 2026-11-18 PVR-SCROLLBAR: tracks 692
1910,217,1920,974 and 693 1910,404,1920,984; shipped
calculateBarSizeAndPosition + 20+16 caps (min 36), page 10/7; 2 jobs hide,
12 jobs draw a 630 px bar (pvr-stock-scroll.png); exact skin art open.

PVR-STOCK-LAYOUT-2026-11-17: `DialogPlayList.svg` (BinSVG 692) gives the stock
PVR list (panel #DCDBDA, header #481730 9/10, rows 26,222 1860x66 pitch75,
name/time/duration 181/815/1307, five text tabs). LIBRARY ->
"Opnamebibliotheek"; columns NAME_TITLE/START_TITLE/DURATION_TITLE ->
Naam/Start/Lengte. createComponents ids: recording 0x36=54
icon_record_small (rect 55,237), new 0x116=278 icon_right_arrow, locked
0x1e=30 icon_lock, playback 0x115=277 icon_play_disallowed, partial 0x114=276
icon_exclamation_mark (no rect in 692), serviceType 99/6/8. Only the recording
icon is painted (OA_PVR_RECORDING). USED/RESERVED/FREE_SPACE_INFO_TITLE + " MB"
recovered; no disk stats. `common/pvr_layout.c` + `check-pvr-layout` pass;
default-off `ui.pvr_stock=1` SCREEN_PVR lists OA_SVC_PVR rows and
`check-ui-pvr-stock` passes (real-font/real-icon candidate `pvr-stock.png`,
`tools/pvr-stock-check.sh`). 2026-11-18: the indicator rules are recovered
from SVGFullScreenListDialog::updateRecordingIndicators 0x00df7788 (recording
+0x1c; new +0x1c==0 && +0x1f==0; lock +0x1d==0; play-disallowed +0x1e==0;
radio/TV +0x24==2; partial branch unreachable) and read via optional
`pvr.meta` v1; white masks are tinted #111111. The mod_pvr stub publishes no
meta, so the state recording icon is the fallback. 2026-11-18: record 693 is
the synopsis (`setSynopsisSVGName(693)`); `oa_pvr_synopsis_default` and
`ui.pvr_synopsis=1` paint its chrome, selected name, `pvr.meta` synopsis,
headers, tabs and space labels (162..353/982..1080 bands are #481730
inferences; synopsis list rows not painted). No stock PVR capture, exact tab
font record, space values, scrollbar art, recording engine or scanout.

EPG-STOCK-LAYOUT-2026-11-17: DialogEPG.svg (BinSVG 101) and
MultiServiceTimelineScheduleDialog give the EPG timeline: title PROGRAM_GUIDE
("Programmagids"), date "<weekday-short> %02u/%02u/%u", start/middle/end
"%02u:%02u"; list 3,319..1920,1043 split at service.x1 = list.x + 640 + 1 ->
service column 3..644 and timeline 644..1920 (width 1276). Event bars:
x = width*(start-windowStart)/interval, x1 clamped, interval default 7200 s
(zoom 3600..14400). Five glyph tabs (NOW_NEXT_SCHEDULE/HLP_FILTER/
PREVIOUS_DAY/NEXT_DAY/EXTRAS). `common/epg_layout.c` + `check-epg-layout`
pass; default-off `ui.epg_stock=1` SCREEN_EPG paints chrome, i18n
title/date/times, service rows and OA_SVC_EPG bars, with rows only under an
explicit ui.epg_row_pitch (runtime step not pinned). `check-ui-epg-stock`
passes; real-font Dutch candidate epg-stock.png. 2026-11-17 follow-up:
SVGServiceEventButton styles come from serviceBFA/UFA/FI/UFI (BinSVG
456..459; FA #F7941E/#D37B1C/#7E000A, UFA #7E000A/#6D010F/white, FI
#EDEDED/#D8D8D8/#7E000A, UFI=UFA fill) and the bars use them. showSynopsis
selects record 102; `ui.epg_synopsis=1` renders event title, HH:MM-HH:MM,
plus the bottom timeline split at 641 with service names/bars,
vendor duration and one clipped description line (epg-stock-synopsis.png).
Header fill is a family inference; exact tab font/icons/GuideEventOptionsDialog/
real image backend/wrapping/live EIT/scanout open. Recorder only. 2026-11-18:
selection/focus recovered (onUpDownPress 0x00dcd6a1 service, onScrollTimeline
0x00dcd531 Left/Right event, setFocusedEvent 0x00dd4c5c first end>focus else
last, setFocusTime 0x00dc7098 now-inside-window else middle; focused FA/FI,
unfocused UFA/UFI) and `oa_epg_focus_event` + epg_sel/epg_event are wired.
The INFO key toggles the synopsis (onInfoKey 0x00dcd234); no INFO RC id, so
`ui.epg_info_key` (0=off). Select opens the unrecovered GuideEventOptionsDialog
(logs). The record-102 event image 62,299..382,479 is drawn from the optional
`epg.image` v1 provider via blit_scaled 320x180; absent provider = blank.
check-ui-epg-stock covers selection, FI, image and toggle. 2026-11-18
GUIDE-OPTIONS: EPG Select opens GuideEventOptionsDialog (GuideEventOptions;
OptionsListDialog resource DialogOptionsList.svg 151: bgTextbox
610,806,1310,909 white@7/10, itemPos 610,844,1310,920 #010101, title
634,750,1320,825; pitch 65/height 76; height 65n+16; reposition base BSS
0x1a1a464 unpinned -> ui.epg_options_offset_y). Options: VIEW_CHANNEL;
enhanced -> RESTART (restart URL) else HLP_WATCH (on-demand==2), MORE_INFO
(no-info==0); no enhanced -> MORE_INFO; LAUNCH_SERVICE_PLAYER when a player is
available. `common/guide_options.c` + check-guide-options; `ui.epg_options=1`
opens the overlay (Up/Down, Select logs+closes, Exit), enhanced/description are
the available inputs, restart/on-demand/player 0; candidate
epg-stock-options.png. Background/anchor/actions open.

PVR-MODULE-2026-11-05 (host/qemu): added a vendor-shaped PVR boundary
(integer recording id, start/stop, index query) with a persistent offline stub.
mod_pvr reads pvr.path, atomically stores up to 256 jobs, assigns monotonic ids,
cancels only scheduled jobs and fails closed on corrupt files. Unit and real
Unix-socket tests cover add/list/cancel/reload and cross-process persistence.
Host421 ok, verify45; ARM mod_pvr and qemu test pass. Stub only: no active
recording/timeshift/playback/storage/conflict/series engine, project file store
rather than vendor SQLite metadata, repeat days stored not expanded. No TV
access.

PVR-CONFLICT-STATE-2026-11-05 (host/qemu): the PVR service is now **v2** with
a fixture-only conflict rule (one scheduled/recording padded window per
service; overlap returns EBUSY) and `SCHEDULED -> RECORDING -> COMPLETED`
transitions via `pvr-record`/`pvr-stop`. States persist in the OAPVR1 store;
repeat/unknown transitions return EALREADY/ENOENT. PVR socket test covers
conflict add, record/stop repeats, completed cancel rejection, reload and
cross-process states; ARM mod_pvr and qemu pvr_stub pass. Limits: fixture
policy only, no tuner-count/vendor conflict callback, media capture, timeshift,
repeat expansion or TV access; PVR-MODULE's v1 statements are historical.

LIVE-MODULE-ACCEPTANCE-2026-11-05: first live TV run of the ABI 3 ARM build
under stock Aurora. Staged core/mod_epg/mod_tuner in /tmp, verified hashes on
the TV before execution, and drove load/start/scan/reload/stop/unload over the
real Unix socket with the new oa-client. Tuner scan reached 12 services with
lock/strength/quality/SNR/UNC transitions, fed 12 synthetic EIT events into
mod_epg, and epg-query returned the expected event/metadata. Exact-PID SIGTERM,
socket/staging removal and unchanged stock pids (1967 1785) verified. CPU-only:
no fb1/display/HAL/device paths, no testtool, no vendor backend or cold
startup. Testtool TCP1986 remains disabled; on 2026-11-05 the owner chose
"do not enable now" and "skip fb1/display until an ownership window". No
profile/process/watchdog/display state was changed; reopening either item
needs a new explicit watchdog-safe, recovery-ready instruction.

TUNER-NIM-MODULE-2026-11-05 (host/qemu): added an NIM boundary shaped after
DEV_NIM_DTV_StartTune/MonitorTune/signal (paths 1/2/3/5/7, status 3 unlocked/
4 locked, frequency status[3], strength/quality uint32, float BER/SNR, UNC
0xffffffff), with an offline stub backend. mod_tuner publishes `tuner`, maps
DVB-T/C/S and IP (analog ENOTSUP), runs a 25% scan state machine with lock and
signal metrics, and pushes synthetic EIT sections into `epg.ingest` when the
module is present. NIM unit test and real socket test cover scan/signal/cancel/
reload and EPG query results; host419 ok, verify45; ARM mod_tuner/mod_epg and
qemu NIM run pass. Stub only: no tuner hardware/transponder scan, demux/PID
assembly, real service discovery, vendor execution or live backend. No TV
access.

EPG-EIT-MODULE-2026-11-05 (host/qemu): added a DVB EIT section parser with
table-id 0x4e..0x6f support, section-syntax/length/MPEG-2 CRC validation,
firmware MJD/BCD validity gating, short-event name/text extraction and
actual/running/version metadata. It feeds common/eit_cache.c through a real
mod_epg that publishes `epg` and `epg.ingest`, clears on start/reload and
replaces matching event keys. Control adds epg-ingest/epg-clear/epg-count; a
real Unix-socket test covers ingest, key replacement, bad CRC/stale sections,
clear, reload and stop/unload. Host417 ok, verify45; ARM mod_epg build and
qemu parser run pass. Limits: complete pre-assembled sections, no PID/EIT
filters or section merging, no CRID/first-showing or persistence, no live
tuner source. No vendor execution or TV access.

EPG-PERSISTENCE-2026-11-05 (host/qemu): added opt-in `epg.path` persistence
for the EIT schedule cache. `OAEPG1` text records are loaded on start, saved
atomically after ingest/clear/stop, and malformed records, a missing header,
a directory path or a read error refuse module start. `oa_eit_cache_get_at`
is a project sorted enumeration accessor. A real-socket test covers reload,
fresh-process restart, clear, malformed fail-closed and no `.tmp` left;
`eit_cache` passes host and qemu. Limits: project store, not vendor EIT
persistence; no filtering/CRID/retention/incremental merge, save per section,
512-record cap, no TV/hardware.

EPG-NOWNEXT-2026-11-05: added `epg-nownext <svc> <now_ms>` over the existing
epg v1 query. It returns the earliest current (`start<=now<end`) and earliest
next (`start>now`), with `-` for missing, using the 512-event cache window.
Real-socket tests cover 12:30, exact start/end boundaries, before/after,
invalid args, clear and stop; ARM core links. Project control query, not a
new vendor ABI; no CRID/full schedule or TV.

EIT-TS-DEMUX-2026-11-05 (host/qemu + real socket): added a real MPEG-2 TS EIT
demux (PID 0x12, 188-byte validation, transport-error/scrambled drops,
adaptation fields, continuity duplicate/discontinuity, PUSI pointer, split/
back-to-back sections, 0xff stuffing, 4096-byte cap) plus the nim-ts-replay
backend selected by tuner.ts_path. mod_tuner opens the replay source on start,
closes it on stop/destroy and feeds assembled sections into epg.ingest. Unit demux/
replay tests and a real-socket replay show epg-count 2 with both events;
host423 ok, verify45; ARM/qemu passes. Limits: replay file only, NIM tune/
signal remains the stub, fixed PID, no live demux/hardware, CRID or
persistence; TV work remains owner-gated. No TV access.

NDAL-TUNER-BACKEND-2026-11-05 (host/qemu, mock only): added a selectable
nim-ndal frontend adapter behind oa_nim_ops. Default ops open the configured
/dev/dvb/adapterN/frontendN, tune DVB-T with FE_SET_FRONTEND, read lock/
strength/SNR/BER/UNC with FE_READ_*, and resolve Nd_NIM_SetScanMode/
GetFrequency/GetDeliverySystem/GetSymbolRate/SetTsOutput/SetStandy from
libNDAL_EX.so. tuner.backend=ndal selects it; stub remains the default.
Mock contract tests cover call/ownership/error mapping; host423 ok, verify45;
ARM/qemu passes. Limits: mock only, DVB-T tune path only, no live EIT/demux or
PVR stream, no hardware acceptance; cold start/display owner-gated. No TV
access.

EIT-DVB-DVR-2026-11-05 (host/qemu, mock only): added a DVB section-filter EIT
source (oa_eit_dvb_ops: open demux, PID filter, read/close; default
Hal_Demux_Dvb_* resolution) attached to nim-ndal via
tuner.eit_demux=adapter:index[:pid], opened lazily and closed on stop. Added
oa_dvr_ops/oa_dvr_sink_open/write/flush/close with partial-write handling for
the DVR boundary. Mock tests cover EIT filter/section/error/lifecycle and DVR
open/write/flush/close; a new Unix-socket mod_tuner reload/re-scan test keeps
the TS EIT replay and EPG state. Host424 ok, verify45; ARM/qemu nim_stub and
pvr_stub pass. Review the same day, from the Ghidra listing of libNDAL3.so
(MD5 c842bad804302ec822076c3d9d3ce31d): demux close calls Hal_Demux_Dvb_Close
(DMX_STOP 0x6f2a then close), next rejects a read that is not one complete
section, and nim->stop closes that filter when the frontend is not open. A
HAL -1 with errno 0 maps to -EIO. DVR open mode stays 0 (O_WRONLY). nim_stub
and pvr_stub were re-run on the host, ASan/UBSan and ARM/qemu. The full
host424/verify45 suite was not re-run. Limits: mock only, PID-only filter,
DVB-T tune only, DVR sink not scheduler-driven, no hardware acceptance; cold
start/display owner-gated. No TV access.

Owner authorization 2026-11-05: "I have full control of the TV now. You can
test things and draw things on the screen." Temporary staged tests/display are
authorized; preserve stock Aurora/access and remove staging. Staging now goes
under `/buffer` per owner request. Cold startup, boot hooks and persistent
replacement remain separate gates.

BROADCAST-VENDOR-FIELDS-2026-11-05 (host/qemu): extended the broadcast
contracts with the recovered vendor fields: tuner lock/strength/quality/BER/
SNR/UNC, EPG CRID/first-showing/running-status/state/version/actual, and PVR
repeat days plus start/end padding. Fixture, CLI and Unix-socket tests cover
them, including optional pvr-add arguments. Added a firmware-grounded EIT
schedule cache (keyed by service+event, seconds start+duration query, now/next)
on common/eit_time.c. Host415 ok, verify45; ARM/qemu passes. Fixture/project
code only: no vendor execution/hardware, CRID string resolution, EIT filters,
persistence, series/conflict handling or EITEventRecordList find/remove
semantics. No TV access.

VENDOR-BROADCAST-ABI-2026-11-05 (offline RE + host/qemu tests): reversed the
vendor EIT time codec (MJD>=40587, BCD hh/mm/ss->Unix seconds, duration,
0/0 empty and 0/0xffffffff infinite, merge/grow/shift/clip/moveInto edges),
EITEventKey (21-byte serialised key), ScheduleEvent/ProgramInformation schema,
querySchedule/ScheduleCache index+duration queries, DEV_NIM_DTV_StartTune and
signal/lock paths, and DvrController/NebulaPvrRecordingScheduler recording
APIs. Added common/eit_time.c with host tests (host414 ok, verify45) and an
ARM build/qemu run. Static evidence only: no vendor execution, tuner paths 6/8
unnamed, and the tuner/EPG/PVR contracts still lack signal/CRID/scheduler
fields. No TV access.

BROADCAST-IPC-2026-11-05 (host-only): control-plane coverage for the fixture
contracts. control.c serves tuner-state/scan/cancel/select, epg-query and
pvr-list/add/cancel with pre-lookup validation, bounded multi-line replies and
handle release. tests/broadcast_ipc.cjs drives the real binary and fixture over
the Unix socket through scan/select/cancel, EPG windows/caps, PVR ID/cancel/
repeat, reload reset, stop->ENODEV and clean shutdown. Host413 ok, verify45.
Fixture backend only: no tuner/EIT/PVR hardware, vendor backend, UI or
persistence; no TV access.

BROADCAST-FOUNDATION-2026-11-05 (host-only): project-internal tuner/epg/pvr
v1 contracts plus a fixture backend. The fixture exercises a deterministic
scan state machine (12 services, 25% steps, cancel), overlapping EPG queries
with caps/bounds, and PVR add/list/cancel/reload/teardown. Host412 ok, verify45.
No hardware, EIT/EPG semantics, recording engine, production module or
persistence; CLI/socket coverage was added later in BROADCAST-IPC. No TV access.

EASI-PROBE-2026-11-05 (host-only probe + read-only TV checks): recovered
testtool TCP1986, GETCHANNELLIST RSN/name and ACTIVECHANNELLIST XML. Added
tools/probe/easi-probe.c with a read-only command whitelist, bounded XML
parsing, host fixture and ARM build; host411 ok, verify45. The TV testtool
server is disabled (is_testtool_socket_enabled=0, TCP1986 refused). Enabling
requires profile+restart or pausing the live vendor process, deferred without
physical recovery. Active LCN/visibility and provisional UI replacement
remain open; no vendor process was paused/restarted.

SERVICE-DB-2026-11-05 (host-only): first core-TV data slice. Firmware
SQLiteStreamStorage maps table types0xc9/0xca/0xcb to DVBSerTable/EASISerTable/
AnalogSerTable. A read-only adapter reads the dumped 445 DVB/67 EASI/13 analog
rows with bounded text and missing-table failure; mod_service_db publishes
service.list v1 and the CLI serves count/stats/one-row queries. Exact
StoredDvbServiceData stored-flag predicates (visible/available/encrypted/
numeric/missing) are exposed; the dump totals 67/338/67/0/0. A stored
name/channel_no query with source/predicate filters is also implemented.
Synthetic edge cases, real-dump probe, reload/stop and a real Unix-socket
lifecycle pass. Host409 ok, verify45. A read-only live DB fetch found
54 DVB/67 EASI/13 analog and m_lcn values with low16=0xffff; getLcn
(0xefce65) and isHiddenService (0xefba80) use runtime EASI, so active-list
LCN/filter parity needs a runtime probe or an explicit provisional-order
decision. A provisional `ui_vendor` channel-list screen
(`ui.screen=channels`) now consumes the stored channel_no/name query, marks
itself "NOT RUNTIME EASI", and passes recorder tests with synthetic and real
font packs. Production `system()` calls were removed: display mdev repair uses
posix_spawn/waitpid and the channel test uses nftw cleanup. Tuner, EPG/PVR,
stock channel-list geometry/key path and stock parity remain open. No
persistent TV write; tvssh sent WoL for the read-only fetch. Cold bundle not
rebuilt.

AMP-VIDEO-OWNER-2026-11-04 adds firmware/relocation evidence only: video24 is
extin, whose actual open/close callbacks have no input teardown; the similarly
named release_func belongs to input selection. Private controls forward to
EX_PLAT. Full libv4l2_fd_open behavior/coherent authority remain unresolved;
no native backend, MCU call or new acceptance claim. The metadata-only TV
query used tvssh, which sent WoL after its initial reachability failure.
Observed char81:1, ndp_comp_extin, ndp-extin/ntkndpextin. No device open, fb1
access, staging or boot/PID continuity sample. Existing deployment unchanged
by these commands; this is not a current health/ownership test.

AMP-INIT-2026-11-04 adds blocking injection-only AD82587 Init orchestration.
29952 cases match complete native Init/Reset/Mute control traces/image/cache/
return;45 total reference groups pass in build-tv-v3/amp-init. Strict host,
leak-enabled sanitizer, ARM units and full host366 checks pass. GPIO failures
are ignored by native Init, and1 only means the write loop completed. No native
backend/module hookup, paired shutdown or hardware acceptance. AMP-OWNER adds
an injected owning worker with copied inputs/completions, retained state,
draining quiesce and actual nonblocking join through TLS destructors. Four
groups pass strict host/leak-enabled sanitizer/fresh ARM-qemu; full host370
passes. Target glibc2.23 exports the required GLIBC_2.4 tryjoin symbol; this
does not connect a native backend or integrate module completion/holds.
After the owner reauthorized tests excluding active fb1, the exact60756-byte
ARM worker unit passed all four groups on the TV's actual glibc/pthread.
Hash checked before execution; staging removed/no helper; boot ID and vendor
PIDs1967/1785 unchanged, no-reset retained. No device or framebuffer was opened.
Evidence: amp-owner-tv-2026-11-04. Current permission allows non-display tests
and view-only interrogation in that milestone. On2026-11-05 the owner also
reauthorized temporary fb1 tests, with stock state/access restored afterward;
this supersedes those historical fb1/offline restrictions, not takeover limits.

AMP-I2C-2026-11-04 adds owned fixed-endpoint bus3/address34 transport, native
ARM32 syscalls and explicit write permission/Init boolean adapter. Fresh
Aurora/NDAL3/PreInit instructions compared before implementation;10ms lower
post-write delay is distinct from Init orchestration waits. Three host/leak-
enabled sanitizer/ARM-qemu groups and full host390 pass. Refactored native
amp-probe (28328 bytes, SHA256 d9870fe2ab7e6f24fa257c3c0f17d0e51a5439aa3cdb7baa5bcd993fcbf1e4fb)
read03..05=1b/05/05 with completed2 on TV. Staging removed/no helper; boot ID/
vendor PIDs1967/1785 unchanged, no-reset retained; no fb1/audio write. Native
write acceptance, GPIO/MCU/board authority, worker/module hookup and complete
amp lifecycle remain open. Strict completion counts intentionally differ from
the HAL's nonnegative false-success policy; do not claim failure parity.

AMP-GPIO-QUERY-2026-11-04 recovers unsafe HAL getter side effects before adding
fixed direct reset114 GET670d/670f. Hal_Gpio_GetDirection first marks a pin open
via670a; ordinary Hal_Gpio_Read writes sysfs export. The maintained direct
query has neither effect. Two host/leak-enabled sanitizer/ARM-qemu groups and
full host392 pass. Native probe21812 bytes, SHA256
19517981e612e04eef2c0fc2502cc7963ed7eab739ac1f3e9ac40405769f669d,
returned level1/cached direction0(output) after separate staging verification.
Staging removed/no helper; same boot/vendor PIDs1967/1785/no-reset retained;
no fb1, claim/config/level/reset/mute write or MCU call. This is cached state/
latch observation, not voltage/ownership/rollback acceptance. GPIO/MCU native
control, paired lifetime and consumer/module integration remain open.

AMP-STBC-2026-11-04 adds an injected fixed-MCU8 V4L2 codec after fresh NDAL_EX/
kernel instructions. Getter takes pin and TWO uint32 output pointers; driver
status byte is separate from ioctl return. Expose raw reply byte16/byte8, not a
guessed direction/level pair. Two host/leak-enabled sanitizer/ARM-qemu groups
and full host394 pass. No native fallback or TV/MCU/fb1 operation. OpenDevice
type10 maps video24 and installs process-global fd only in its fresh-open
branch; lower open/close/MCU authority and paired lifecycle remain unverified.
Native/physical/audible acceptance is open. New durable project: ghidra_ndal_ex.

AMP-PROFILE-MODULE-2026-11-04 adds audio_amp_profile/audio.amp_profile v1 and
amp-profile CLI/actual Unix IPC. Copied profile/name snapshots, holds/removal,
failure cleanup/fd counts, suspend/deferred reload/resume and replacement
recovery pass strict host, leak-enabled ASan/UBSan and fresh ARM/qemu. Actual
socket tests include the saved hwprofile; full host361 checks pass. Source now
builds26 modules; installed ABI1/recovery and preserved stages are unchanged.
No TV access/deployment/hardware calls; offline-only restriction remains.
Audio consumer, retained image ownership and native lifecycle remain open.

AUDIO-AMP-PROFILE-2026-11-04 adds bounded hwprofile-to-amp input snapshots and
borrowed profile payload reads. Saved profile selects12Watt,1b/05/05/fine80;
all four scalar defaults arec0, DRC defaults-1. Host/leak-enabled sanitizer/
fresh ARM units and full host356 checks pass;2312 native payload comparisons
bring the reference harness to44 groups, all passing. Provider/cache/retained
image ownership and hardware lifecycle/audible acceptance remain open. No TV
access; owner offline-only restriction remains in force.

AUDIO-AMP-NATIVE-2026-11-04:6000 register-image profiles and38 write failures
match the complete shipped Init body under ARM/qemu, with controlled hardware
callees/absent GPIO descriptions. All43 maintained reference groups pass in a
fresh build-tv-v3/audio-amp-native binary; no production-helper fix required.
This supersedes static-only comparison for the image calculation. Native
profile/image ownership, hardware lifecycle and audible acceptance remain open.
No TV access; the owner's offline-only restriction remains in force.

Current owner constraint,2026-11-05: TV tests including fb1 are reauthorized.
Preserve/restore stock display/operation/access. This supersedes the earlier
fb1 exclusion and offline-only restriction. No persistent replacement, boot
changes or vendor/watchdog takeover. Older restrictions describe original runs.

STOCK-PARITY-2026-11-05 (offline): P1 stock portal is another pre-correction
BGRA capture and is blue-shifted; the corrected copy is in
artifacts/analysis/stock-parity-2026-11-05. capture_compare.py supports
explicit BGR correction, named regions and JSON, and reproduces the earlier
portal AE/RMSE values exactly. A fresh apps-grid comparison is prepared with
apps-grid-regions.json and `make compare-stock-apps-grid`, which refuses until
artifacts/protocol/stock-apps-grid.png exists. Host404 ok, verify45. No stock
apps-grid capture, pixel parity or TV access; the geometry is firmware-grounded
but not an observed stock layout. Reachability audit: navigation code 0x80 constructs
FullScreenPortalDialog; senders are doNavigateFullScreenMarket (0xd1aa2c,
market return 0x29a) and OperationFinder::handleOperation case 0x79
(0xd3e6a0), proving conditional compiled entry paths; a working stock key path
on this model remains unverified. The +0x1fc/+0x200
contradiction is resolved: RectHandler transforms named rectangles before
storage; rowPos is the transform's own mask, so stored rowPos is the cell
surface and the fields reduce to zero-width horizontal masks, not -1015/+1005.
check-vgrid covers first/last cells and a nonzero mask. Operation-0x79 UI
mapping and stock capture remain open.

PLAT-CONSUMERS-SOCKET-2026-11-05 (host-only): a fake plat service provider
starts the real host-build audio (audio.enable=0), source (source.enable=0),
ir (empty ir.device) and panel modules over the socket. They publish
audio/source/input/panel services; plat reload is refused while they are
active; after dependency-ordered stops the provider reloads, all four consumers
reload, and a fresh unload/load/start cycle passes. Five consecutive runs; host
403 ok, verify45. Fake plat only; real HAL/devices, hardware-module reload and
cold startup remain.

GRAPHICS-SOCKET-2026-11-05 (host-only): real graphics + scene_display over the
Unix socket with oa-scene-broker and tests/scene-renderer-fixture.so. graphics
publishes display.gpu:v1; scene_display requires it and publishes display:v2,
display.alpha:v1 and display.async:v1. Reload and dependency-ordered reload
pass; a graphics reload is refused while scene_display holds display.gpu; the
broker child is replaced then reaped, and unload/load/start reuse works. Host402
ok, verify45. Fixture renderer only; real EGL/Mali, physical fb1 and cold
startup remain.

FAKE-FB-SOCKET-2026-11-05 (host-only): an LD_PRELOAD fake /dev/fb1 with the
recovered region/MAU/pan ioctls runs the real mod_display_fb over the socket.
A self-test paint changes yoffset/region/pixel FNV; suspend, stop, start/reload
and unload/load/start all restore the initial yoffset, MAU, eight region words
and pixel hash. Host401 ok, verify45. User-space fake only; real kernel/TDGA,
physical fb1, vendor coexistence and cold startup remain.

FIXTURE-MODULES-IPC-2026-11-05 (host-only): a real `--sock` host runs
ui_theme (synthetic BinSVG), ui_profile (synthetic EFSL), audio_amp_profile
(extracted hwprofile), audio_curve (synthetic 1668-byte AQ/profile0) and
audio_mixer (host broker). All publish services, reload, stop/start or
unload/load, and exit cleanly. Host400 ok, verify45. Host fixtures only;
hardware modules, physical fb1 and cold startup remain.

SKIN-SOCKET-2026-11-05 (host-only): wired the existing skin_socket.sh test
into make check with recorder display, ui_engine, ui_vendor and ui_omarchy.
Missing/invalid startup skins fall back to vendor; skin omarchy/vendor switch
to ready; enter failure keeps vendor fallback1/error5; quit is clean. Host399
ok, verify45. Recorder-only; physical fb1 and cold startup remain.

MODULE-MATRIX-IPC-2026-11-05 (host-only): a real `--sock` host runs ticker ->
ui_clock -> ui_anim, plus ui_navigation, ui_list, power and cec with no
display/HAL. All load/start; nav/list queries and dependency-ordered reloads
pass, including CEC's asynchronous cleanup retry. Host398 ok, verify45.
Host e8c84812…/matrix module hashes in the evidence. Hardware modules,
physical fb1 and cold startup remain open.

UI-STACK-IPC-2026-11-05 (host-only): a real `--sock`/stdin stack runs
settings/launcher.db + image.decode + recorder display + ui_engine + ui_vendor.
Launcher rows, decode hash, ui-state and dependency-safe reloads of
image_decode/settings/ui_engine/nav_display/ui_vendor pass. Host397 ok,
verify45. Host aa6ccb50…, settings f771e777…, image_decode b4a12158…,
engine3783189c…, vendor1419e99c…, recorder9daf8c5e…. Non-HAL only; physical
fb1, full hardware module set, all-consumer holds and cold startup remain.

UI-VENDOR-IPC-2026-11-05 (host-only): `ui-state` exposes `ui.portal screen`;
a real `--sock` host with mod_nav_display (recorder display), ui_engine and
ui_vendor is driven through start/use/stop/start/reload/unload/reload,
including a display-provider reload and consumer restart. `status ui_vendor`
via stdin reports started/ui.portal:v1. No TV/HAL/framebuffer. Full host396 ok,
verify45. Host aa6ccb50…, ui_vendor1419e99c…, ui_engine3783189c…,
recorder9daf8c5e…. Recorder-only; physical fb1, full module set/holds and cold
startup remain.

IMAGE-DECODE-IPC-2026-11-04 (host-only): a real `openaurora --sock` control
plane with an empty autoload config now drives image.decode through the
`image-decode <path>` command and stdin: load/start, PNG/JPEG FNV, invalid-file
errors, status, suspend/EAGAIN/resume, stop/ENODEV/start reuse, reload and
unload/reload all pass. No display/HAL/TV module is loaded. Host suite395 ok,
verify.cjs45. Host binary d65b35b2…, module eb102138…. Limits: ui_vendor/display
reload, held-provider rejection and cold startup remain separate.

VENDOR-DECODER-DIFF-2026-11-04 (offline/qemu): an ARM LD_PRELOAD constructor
executes the shipped PngImageDecoderImpl and JpegImageDecoder before vendor
main, using vendor MemoryBufferSource/MutableImage and requested RGBA
ImageProperties (model3; model2 is BGRA). Nine corpus PNGs plus gray1/2/4/8,
gray+alpha, palette, palette+tRNS, RGB16, RGBA16, interlaced and gAMA variants
are byte-exact RGBA. DMR-small/large JPEG are byte-exact against TurboJPEG
`TJFLAG_FASTDCT`, now used by image.decode; ImageMagick accurate DCT differed
by up to8. A progressive JPEG is exact and a generated CMYK JPEG is rejected
by both classes. Two available real foxxum JPEGs are exact; the other two were
not offline. Probe2d5aff61…, aurora7d6e4ca5…. No TV/HAL/UI. Remaining two
foxxum files, YCCK/APNG, worker/frame lifetime and on-TV/stock parity remain
open.

STOCK-PARITY-2026-11-04 (offline analysis): the saved
artifacts/protocol/shot-launcher-right.png is a pre-correction R/B-swapped
capture. After RGB swap, Prime reads (25,148,249) and Canal (254,33,0),
matching the current source orientation. The corrected stock portal and the
offline portal share 171x95 card geometry at209+190i,478 and rail focus color,
but card artwork/crop differs (Netflix RMSE0.376, Prime0.216, others
0.066..0.104), background is13,14,14 vs36,38,40 and stock status/gear/refresh
chrome is absent. The old capture is not an apps-grid or pixel oracle; a fresh
same-session corrected stock apps-grid capture is still needed. No TV access.

FB-SNAPSHOT-COLD-BUNDLE-2026-11-04 (offline): common/fb_snapshot saves
pixels/var/fix,8 region words (RD0x8020c86c/WR0x4020c86b), read-only MAU and
pan; restore verifies MAU and restores pixels/region/pan. display_fb with
display.restore_snapshot=1 snapshots before region change, restores on stop/
suspend and re-snapshots on resume. fb-restore uses FBR2. Fake-fb library,
tool-file and actual display-module tests pass; host354 ok, focused
ASan/UBSan clean. `make cold-bundle` builds an ARM bundle with25 modules,
oa-supervise, fb-restore and cold config; manifest.sha256 verifies29 entries.
Not executed on TV; full live-driver equality and independent startup remain
open. FB-RESTORE-REVIEW now fixes stale backing/layout acceptance, skipped
region/pan cleanup after mmap failure and false file-save success on close
error. Focused strict host/leak-enabled sanitizer/fresh ARM-qemu and full
host372 checks pass. Var/fix
are saved metadata, not restored modes. DISPLAY-CLEANUP now retains restore
failures/fd, reports failed synchronous suspend and runs stop/unload cleanup
on a joined worker; blocked-driver/create/join/restore/unmap/close tests pass
both variants on host/leak-enabled sanitizers/fresh ARM-qemu, full host382.
Direct firmware teardown/PMI instructions compared; snapshot retry is project
policy, not vendor lifecycle parity. DISPLAY-DSO now passes actual display_fb
host/loader/control-dispatch hold, busy/force reload, deferred resume, failed
start and shutdown tests on host/leak-enabled sanitizer/fresh ARM-qemu; full
host387 passes. GDB confirmed a completed worker could leave shutdown in
poll(-1) after the last timer vanished; a20ms shutdown poll cap fixes gate
retry without later notifications. Exclusive ownership/native equality and
external socket-client/display integration remain open. No TV access; active fb1 is
excluded by current permission. The existing cold-bundle is historical and
must be rebuilt to include the fixes; it is not ready for authorized execution.

VISIBLE-IMAGES-2026-11-04: a supervised no-plat candidate (image_decode v2,
display_fb, settings, ui_engine, ui_vendor) painted the live apps grid on
vendor-initialized fb1 from an empty ui.dir and the real
/buffer/downloaded_images. Log:18 items, first0, scrollbar0/600,51 paints.
The visible capture has15 cards including two JPEG foxxum downloads
(3753/1685,384x216; DAZN/DW) and13 PNGs; the two JPEG card crops match
nearest-scaled originals within≈2.1%/1.1% AE. fb1 pixels/yoffset were saved
and restored; candidate bundle/ready files removed, /proc scan0, vendor PIDs
1967/1785 intact, coredumpnoreset present. This is supervised visible parity,
not independent startup or full region/MAU/pan equality. The test completed
before the current "Don't touch the TV" override; no TV command ran after it.
Independent startup is blocked until explicit reauthorization.

AUDIO-AMP-IMAGE-2026-11-04 recovers AD82587 lifecycle/return contracts and
implements pure38-register profile conversion with caller-supplied retained
image. Strict host, leak-enabled ASan/UBSan, fresh ARM/qemu and full host349
checks pass. Compared statically against decompiled ARM; native Init execution
comparison and hardware ownership/init/resume/audible acceptance remain open.
Open/Close only return object!=NULL; ResumeDevice returns task-create status,
and the task ignores init's result. No TV access or deployment in this work.

HOST-CONFIG-2026-11-04 fixes global configuration leakage: entries/count now
belong to each host's immutable init snapshot. Old implementation fails the
new cross-host regression; strict host, leak-enabled ASan/UBSan and fresh ARM/
qemu registry tests pass, plus54 core lifecycle/power/control/skin checks.
Module reload still does not reread config; reinit requires prior caller
teardown. No TV access/deployment. Separate PNG/JPEG edits remain outside this
milestone; the full Aurora replacement is still incomplete.

TODO-REAUDIT-2026-11-04 reviewed all183 checks at172cd57;182 were retained as
bounded milestones and PNG acceptance was reopened at that snapshot. The
reopened item is now narrowed by the classic-libpng/JPEG follow-up below: the
non-PNG/truncated/lifecycle tests and provider-copy ownership are fixed, but a
vendor-class differential, APNG/CMYK policy, worker scheduling and on-TV
decode remain open. Recorder alpha works; its scene transforms are metadata
only. Fresh full host and all42 maintained ARM reference groups pass. No TV
access or deployment. See the follow-up report and per-item ledger.

IMAGE-DECODE-JPEG-2026-11-04: modules/image_decode publishes image.decode v2.
PNG uses the shipped libpng1.6 classic API with Aurora b30918 setConversions
(expand/pack, strip16, gray/palette, tRNS/filler, no gamma); JPEG uses the
vendor libjpeg-turbo2.0.1 TurboJPEG API with TJFLAG_FASTDCT. Nine real
downloaded PNGs (RGB/RGBA/colormap,400x225) match ImageMagick; two DMR JPEGs
match the shipped JpegImageDecoder class exactly (ImageMagick accurate DCT
differs by up to8). Truncated/non-image inputs reject, suspend returns EAGAIN
and reload republishes. ui_engine keeps OAI1 first,
tries PNG then JPEG in ui.download_dir (default /buffer/downloaded_images),
copies decoded pixels then calls provider release under hold. check-ui-png/jpeg
cards verify 400x225 and48/120 sources plus first pixels. Full host347 ok,
focused decoder/UI ASan/UBSan clean, decoder and UI tests pass ARM/qemu with
vendor libpng/zlib and libjpeg-turbo. Host395 ok. tools/boot autoloads
image_decode. Limits: actual foxxum downloaded JPEGs were not copied offline;
APNG/CMYK/YCCK reject; vendor-class differential is separate and covers PNG
variants/JPEG fast-DCT; worker, on-TV decode and stock parity remain. No TV
access after the owner stop instruction; all decode/UI evidence is offline.

ALPHA-RECORDER-2026-11-04 closes the TODO-AUDIT reopened item:
tests/ui_nav_display.c composes cap_blend with oa_canvas_over instead of
forcing alpha255 and publishes display.alpha, so ui_engine's clear_rgba keeps
transparent regions and partial source-over. check-ui-sources verifies a
transparent panel surround, opaque panel, invalid clear alpha and half-alpha
over transparent/opaque destinations; full host check273 ok, focused
ASan/UBSan (ticker module leak suppressed, unrelated) and the same test under
ARM/qemu pass. Frame2 mean alpha0.40625 =780/1920 with corner alpha0
(artifacts/analysis/alpha-recorder-2026-11-04/). This is production-canvas
fidelity, not vendor-Mali pixel/scanout parity. AGENTS.md now requires a TODO
item to be implemented, tested and firmware-compared for parity work before
it is checked. No TV access or hardware change.

TODO-AUDIT-2026-11-04: all182 prior checked claims inventoried against source,
tests and dated evidence. One reopened (recorder transparent RGBA fidelity);
181 retained at bounded scope with66 descriptions corrected/narrowed.
Fresh full host,42 ARM firmware-reference groups, host vendor corpora, eight
new build-tv-v3/todo-audit ARM layout/font units and host Mesa checks pass.
Recovery script/current image/pristine revert hashes match local artifact map.
No TV access, hardware change or deployment. Historical root build-tv-v3 is
the preserved16-module production stage, not the latest whole source build.
The runtime/deployment state recorded by WORK-REVIEW below is unchanged.

WORK-REVIEW-2026-11-04: reviewed cf78486..4ba1599. Fixed scrollbar ARM wrap
and first-window geometry ordering, four SVGWindow-state caches (not two
orientations), advertising/tracking-field exclusion, image byte flag/callback
boundaries, apps reload/restart/sorted64-card cap/hidden track and shared
128-image cache. Full strict host, focused ASan/UBSan,42 isolated ARM/qemu
groups (14,576 scrollbar geometry/state,32 skin,36 render,80 image) pass.
Native launcher fixtures explicitly normalize only the3 excluded advertising
slots; ordinary fields compare unchanged. Build-tv-v3/work-review identities
and TV upload/hash checks are in analysis/work-review-2026-11-04. Focused
TV CPU units, read-only live DB54 rows and loader-only display_fb dependency
listing pass. No-plat binding rejects HAL init, cannot run mdev and no longer
links HAL libraries; no revised display draw claimed. tvssh used WoL for access
and final cleanup reconnect; a stalled pre-auth local SSH was stopped and a
bounded retry verified removal (tv-cleanup-final.txt).
stock live PID1785/zombie1967 observed. Staging removed/no helper and no-reset
retained. No settings/network/service/boot/persistent write. Full display
snapshot restoration, native watchdog/ownership/fallback and cold startup stay
open; earlier FreshWDT refusal/impossibility inference withdrawn at source.

OA-CANDIDATE-2026-11-04: mod_display_fb (modules/display/display.c with
-DOA_DISPLAY_NO_PLAT) binds a candidate openaurora host to the
vendor-initialized fb1 without plat. The host (settings,display_fb,ui_engine,
ui_vendor; ui.screen=apps; live /conf/sqlite_db/settingsDB.db) logged
"painted apps grid: 18 items, first 0, scrollbar 0/600"; candidate-apps_1.png
is a real 1920x1080 fb1 scanout capture of the grid/scrollbar. Vendor Aurora
stayed owner; candidate stopped, /buffer/oa_candidate and /tmp staging
removed, stock no-signal screen verified. This is the supervised display/
scanout binding, not a cold independent startup. WORK-REVIEW withdraws the
unsupported inference that a historical FreshWDT return1 proves kick refusal
or makes native watchdog maintenance impossible. Vendor stop/watchdog disable
remain unauthorized; the native ownership/watchdog/fallback contract is still
unverified. No cold takeover was executed. Stock screenshot acceptance did not
prove full display-state restoration. Real downloaded-PNG decoding, stock apps-grid pixel parity and
independent startup remain open. No persistent change.

UI-APPS-GRID-2026-11-04: ui_vendor SCREEN_APPS5 (ui.screen=apps) uses the
live parent-0 type2 LauncherItem rows, sorted by m_order_index/id; grid
183,180,1554x720,5x3 cells310x230; top strip0,0,1921,162 #481730; scrollbar
1750,180,8x720. paint_apps feeds the recovered
oa_svg_scrollbar_render_background/render_bar ops into a rasterizer (track
#811924, bar #FFFFFF, caps20/16, min36; geometry via
oa_svg_scrollbar_calculate). Synthetic20 rows->15 cells/bar540; dumped18
rows->15/bar600; offline-apps-grid.png and tv-apps-recorder.png (TV CPU
recorder, ARM) exist. The visible scene-module-probe apps mode confirmed
PORTAL hold screen=5 apps=1, but the layer-1 capture returned the vendor
"Geen signaal" frame and restore refused after the vendor region changed; the
stock screen was verified and the stale backup removed, so no visible apps
scanout is claimed. No stock apps-grid capture: chrome/cell fitting/colors are
a geometry/resource reconstruction. Display/scanout binding, independent
startup, live-DB visible and real PNG decoding remain open. Host check265 ok,
verify.cjs42 ok; /buffer and /tmp staging removed, no helper.

SVG-SCROLLBAR-RENDER-2026-11-04: renderBackground0x10c3658 and
renderBar0x10c3bac implemented as ops-driven sequences. Both cache the supplier
image per orientation, resize the background (this+0x98)/bar (this+0xa4)
surface, configure top/bottom masks with align3/4, draw gTopM/gBotM/gRowM (or
bar_gTopM/bar_gBotM/bar_gRowM) under mTopM/mBotM/mRowM (bar_m*), and stretch
the row rect {0,top_cap,width,height-bottom_cap}. renderBar calls
calculateBarSizeAndPosition first (two window-rect queries); an empty bar
clears both surfaces and clears +0xc8. The +0xc8 byte is background_rendered
(renamed from background_hidden): renderBackground sets it, setScrollPosition
calls background only when clear.8 native/C cases compare sequence/cache/flag;
host, ASan/UBSan, ARM/qemu, full verify.cjs (42 ok), full make check (265 ok)
and a focused TV CPU of the render unit pass. Unit55752/
5cc5a6a259bf1f69bb80c893da620742, reference tab-policy from native-final.txt.
Vendor mask/surface/renderer calls remain stubs; no pixels/apps-grid
screen/rasterizer, so the 1750,180,8x720 scrollbar is not visible. Display/
scanout binding, independent startup, live-DB visible and real PNG decoding
remain open. No device/screen/settings/network/boot change; TV staging removed.

SVG-SCROLLBAR-SKIN-2026-11-04: calculateMinBarSize0x10c397c (0x174 bytes,
CRC0xd9fdda32) implemented as oa_svg_scrollbar_min_bar. Widget standard names:
0x20 bar_gTopM,0x21 bar_gBotM,0x22 bar_mTopM,0x23 bar_mBotM; scrollbar
resources scrollbarFA/UFA/FI/UFI (IDs61-64); BinSVG cap heights20+16 ->
apps-grid minimum36px. The body caches the supplier image per orientation
(+0x74/+0x84), leaves +0xb8 unchanged without an image, then resets and adds
the two moving-cap heights via the renderer vtable slot+0x14 and
RectangleContainer.16 native/C cases (orientation x cache x supplier x
bottom-cap) compare min/cache/trace; host, ASan/UBSan, ARM/qemu, full
verify.cjs (41 ok), full make check (265 ok) and a focused TV CPU of the skin
unit pass. Unit26996/94e26f3959cb13ace4ef905a10d44af3. Geometry now uses the
36px min with the 20-item/15-visible apps-grid cases. renderBackground
0x10c3658/renderBar0x10c3bac bodies (MaskPositioningTransform/
VerticalMaskScaleTransform/SVGSurface), the apps-grid screen, display/scanout
binding and independent startup remain open. The home portal has no card-row
scrollbar and there is no stock apps-grid capture. Live-DB visible and real
PNG decoding remain acceptance gates. No device/screen/settings/network/boot
change; TV staging removed, no helper.

SVG-SCROLLBAR-2026-11-04: SVGScrollBar::setScrollPosition0x10c4138 (0x70
bytes, CRC0x71cda0c0) and calculateBarSizeAndPosition0x10c3af0 (0xbc bytes,
CRC0x37806af8) implemented in common/svg_scrollbar.c. Fields bar pos+0xb0, size
+0xb4, min+0xb8, total+0xbc, visible+0xc0, first+0xc4, background-hidden+0xc8.
Track height=UIWindow::getWindowRect bottom-top (vtable slot0x28/0x1152649).
Formulas: size=height*visible/total clamped to min/height; position by
first/(total-visible) or bottom; full-height bar hidden; negative total
preserves; setPosition rejects not-created/first>total and gates background.
3120 native/C cases (2880 geometry+240 state; no writes outside fields), host,
focused ASan/UBSan, ARM/qemu, full verify.cjs (40 ok), full make check (265 ok)
and a focused TV CPU of the svg_scrollbar unit pass. Unit27208/
e8714135611df38b9fa7fdcd08e37a57, reference tab_policy_firmware
d8f340696db82ce7fb6df6efdad203a0. Apps-grid scrollbar is1750,180,8x720; the
home portal has no scrollbar. calculateMinBarSize0x10c397c (skin IDs
0x20/0x22/0x21/0x23 via supplier/renderer/RectangleContainer), render
background/bar and the apps-grid screen remain open; display/scanout binding
and independent startup are not done. Live-DB visible run and real PNG
decoding remain acceptance gates. No device/screen/settings/network/boot
change; TV CPU staging removed, no helper.

UI-LIVE-CARDS-2026-11-04: ui_vendor reads the live parent-0 LauncherItem rows
through the reloadable launcher.db service. launcher.db adds a borrowed row
view/get; ui_vendor keeps item_type2 rows with a non-empty thumbnail name
(skips slash names), sorts by m_order_index then id, caps at MAX_CARDS and loads
each named OAI1 asset. ui.cards override wins; ui.live_cards=0 restores
DEFAULT_CARDS; missing service/DB/rows fall back. Recorder tests: synthetic3/3,
dumped and live12 selected/9 visible on the TV (the dump has20 parent0 type2
rows). Offline capture offline-portal.png and visible TV capture
tv-portal-live_1.png show the stock nine-card order. The visible dumped-DB
probe restored bytes=16588800 yoffset=1080 MAU=0 region_match=1
snapshot_match=1. The live-DB visible attempt reached the hold but captured the
stock frame and the probe refused restore after the vendor region changed; the
stock no-signal screen was verified intact and the stale backup removed, so no
visible live capture is claimed (live rows were rendered in the recorder test).
Staging used /buffer/oa_portal_20261104 and /buffer/oa_recorder (owner
suggestion), then /tmp; all removed, no helper process, coredumpnoreset present.
The TV was asleep; tvssh.sh woke it. Rail remains static; PNG decoding, live
refresh, scrollbar/skin, scanout binding and independent startup remain open.
Host check265 ok, verify.cjs39 ok.

LAUNCHER-DB-2026-11-04: settingsDB LauncherItem read half implemented.
Member map recovered from launcher_item_info_struct0xfabf50 (16 scalar
columns,10 text columns at+0x38..+0x93e sizes300/60/150; DB blobs match).
copyLauncherInfoToItem0xfac334 (0xf4 bytes, CRC0xa089d47e) implemented as
oa_launcher_info_to_item;8 native/C cases compare the0xa0 item and ten UString
assignments. common/launcher_db.c reads the table read-only with the
getAllLauncherItems (no filter) and getLauncherItemsByParentId (parent match,
skip m_is_deleted/m_is_out_of_sync unless flagged) semantics; the provider
0x107a0c4 is only a vtable forward. mod_settings publishes the reloadable
launcher.db service; launcher-items <parent|all> [deleted] [outofsync] prints
count+rows. Dumped DB=50 rows; live TV probe read-only all=54 parent0=27
parent1(incl-deleted)=24. Host, ASan/UBSan, ARM/qemu, verify.cjs (39 ok), full
make check (265 ok) and four TV runs pass (launcher_item 32-bit refcount,
launcher_db strict, live probe, module load/reload/stop); staging
hash-verified/removed. The shipped SequentialQuery/MemberAccess engine is not
ported and no UI consumes the rows yet. TV was asleep; tvssh.sh WoL woke it.
No screen/input/settings/network/service/boot/persistent change.

LAUNCHER-ITEM-2026-11-04: LauncherItem::LauncherItem(NovoLauncherItem const&)
0xe4794c (Thumb, 500 bytes, CRC0xd1bcb8c5) implemented in
common/launcher_item.c. This is the settingsDB row to UI object conversion used
by LauncherDialog::getLauncherItemsList; it copies17 word fields+4 bytes,
10 UString copies+1 default, the shared_ptr pair at+0x8c/+0x90 with a control+4
refcount increment, sets+0x94=-1 and+0x98..+0xa0=0, and when the thumbnail name
at source+0x3c is non-empty builds "/buffer/downloaded_images/"+name at+0x2c.
The cbz-on-isEmpty branch direction was inverted in the first reading and
caught by the differential. 8 native/C cases (pattern x empty x control) compare
trace,164-byte output and refcount; host, focused ASan/UBSan, ARM/qemu, full
verify.cjs (38 ok) and full make check pass; focused TV CPU of the launcher_item
ARM unit exit0 with staging hash-verified/removed and the 32-bit refcount path
asserted. Build-tv-v3/settings-row-render unit42596/
d5ec4b2a4bd6d58e7194787f2792191c; reference1331260/
c661b4c5d0167eec8658ce66bed80330. The settingsDB adapter/query and
NovoLauncherDataProvider are still unimplemented; UString ops/shared_count dtor
remain stubs; the C side always uses the atomic refcount branch. No
screen/input/device/settings/network/service/boot/persistent change. No pending
job/helper.

SVG-WIDGET-STATE-2026-11-04: widget-state qualification from renderItems
implemented in common/svg_widget_state.c. SVGWindow::setFocus0xeeebd4
(0->1/2->3 on,1->0/3->2 off at +0x6c); SVGWindow::setActive0xeee4ec (inverted
argument:0 activates0->2/1->3, non-zero deactivates2->0/3->1);
SVGTextBox::setFocus0x10c8a28 (redraw+text-slide only when the state changes and
UIWindow::isCreated); setElipses0x10c6f48 (mode5 at +0x220 ignores switching on,
off still stores at +0x1b1). 36 native/C cases (16 window, 16 textbox, 4
elipses) compare ordered traces and state after 0xAA poisoning; the bodies
(CRCs0x085d6c76/0x7b1ef395/0x117744b9/0x1606bd56) are copied verbatim. Host,
focused ASan/UBSan, ARM/qemu, full verify.cjs (37 ok) and full make check pass;
focused TV CPU of the svg_widget_state ARM unit exit0 with staging
hash-verified/removed. Build-tv-v3/settings-row-render unit23336/
417eef21aa10f02356edc929cddb7210; reference1300760/
21eb58423f8efa60054322648091d4b3. Vendor redraw/slide/isCreated calls remain
stubs. Live resources, scrollbar/skin, display/scanout and startup remain open.
No screen/input/device/settings/network/service/boot/persistent change. No
pending job/helper.

SETTINGS-ROW-CONSTRUCT-2026-11-04: SettingItemsListBoxRow constructor0xd53d0c
(Thumb, 0x4cd bytes, CRC0xe68cf4e1) implemented in
common/settings_row_construct.c: base +17 children at fixed offsets,10
UStrings,47 default fields/name-id defaults, mirror probe rewriting0x2e4c/
0x2e50 to120/119. 96 native/C checks (2 mirror states x(47 words+1 byte)) and
the ordered call trace pass; host, focused ASan/UBSan, ARM/qemu, full
verify.cjs (36 ok) and full make check pass; focused TV CPU of the
settings_row_construct ARM unit exit0 with staging hash-verified/removed.
Build-tv-v3/settings-row-render unit41296/
fe301c0f647461920972441c40236c63; reference1284356/
9ec46aa90b38c839baa037ab648d5d71. The ctor is Thumb (objdump needs
force-thumb). Child ctor internals/vtables remain stubs; visibility internals,
live resources, scrollbar/skin, display/scanout and startup remain open. No
screen/input/device/settings/network/service/boot/persistent change. No
pending job/helper.

SVG-IMAGE-POINT-IDM-2026-11-04: SVGImage::create(int,EASIPoint const&,
UIWindow*)0x10c9554 and LauncherHelper::convertOperationIdToIDM0xe4ae0c
implemented. Point overload: setId, supplier gate, rect x/y from the point,
three getClientRect calls for client origin and clamping of the resource size
words (+8/+12) to client.w-x/client.h-y, then imageCreate. IDM: 62-entry
signed16 table at0x14efd84, -1 default. svg-image differential now80 native/C
cases (8 point); launcher536 comparisons (67 IDM). Bodies CRC
0x09f01190/0xf2156f40 copied verbatim; the EASIRect ctor fragment is copied
too. Host, focused ASan/UBSan, ARM/qemu, full verify.cjs (35 ok) and full make
check pass; focused TV CPU of the svg_image ARM unit exit0 with staging
hash-verified/removed. Build-tv-v3/settings-row-render unit49960/
665dcdf16db3758f710b1f6503fe4569; reference1238032/
0f09604f887a618ed332fffefc161658. Vendor callees remain stubs. No
screen/input/device/settings/network/service/boot/persistent change. No
pending job/helper.

SVG-IMAGE-CREATE-2026-11-04: SVGImage::imageCreate0x10c9430 implemented in
common/svg_image.c; svg-image differential now72 native/C cases (16 new:
created/uncreated x0xb0 x field-set x parent). Created resizes+draws;
uncreated creates/sets the surface, chooses scaled draw by byte0xb0, then
UIWindow::create; field words0xa8/0xac/0xb4/0xb8/0xbc. Shipped body CRC
0x5c029f6e copied at its original address; guard literal0x10c9550; three
targetHandle BLs retargeted into the body page because0x1149000 is occupied.
Host, focused ASan/UBSan, ARM/qemu, full verify.cjs (35 ok) and full make check
pass; focused TV CPU of the svg_image ARM unit exit0 with staging
hash-verified/removed. Build-tv-v3/settings-row-render unit47624/
393ae80d6fe9578884d193ec56b3cf47; reference1232196/
3c1081844a190c3e2ef1d63a0756aa41. Vendor surface/draw calls remain stubs; the
EASIPoint create overload0x10c9554 (CRC0x09f01190) is unimplemented. No
screen/input/device/settings/network/service/boot/persistent change. No
pending job/helper.

This is the canonical state summary. Latest narrow verification is recorded
in the dated entries below; the earlier CEC session is historical. Notes are preserved in
[the archive](artifacts/archive/README.md); they contain superseded claims.

## TV and persistent recovery

UI-FB-SIM-2026-11-04 (layout capture addendum): the host test display recorder
rasterizes clear/fill/blit/blit_scaled into 1920x1080 RGBA frames when
OA_NAV_CAPTURE is set (numbered present frames plus a .panel snapshot in
check-ui-settings-panel). ui-layout-portal.png captures the real ui_vendor
portal draw calls without TV/GPU. Synthetic panel assets paint no background,
so a real-asset preview needs OAI1 export + real ui.dir; the Mesa-wrapped
renderer DSO is still needed for GPU composition. Layout evidence only, not
scanout/vendor parity. make check passes 265 ok. No device/screen change.

UI-FB-SIM-2026-11-04: offline display simulation feasibility. `tests/
display_present` runs the real fbdev display module with a fake framebuffer on
host and as an ARM binary under qemu-arm-static (8 groups pass). The same
GLES scene code runs on host Mesa llvmpipe via `make scene-gles-mesa` (adapter
tests/egl_default_display.c maps eglGetDisplay(1) to EGL_DEFAULT_DISPLAY; 9
transition types pixel-exact, reopen/cleanup pass). qemu-arm-static cannot
emulate Mali//dev/mali and the sysroot has no ARM EGL besides the vendor blob,
so vendor rasterization and stock-vs-ours scanout comparison still need the
TV. Evidence: artifacts/analysis/fb-sim-2026-11-04/ and
artifacts/reports/UI-FB-SIM-2026-11-04.md. No device/screen change; no
staging or helper. Pending offline work: 1920x1080 fake-fb capture harness and
a Mesa-wrapped renderer DSO for the full preview.

UI-DISPLAY-REVIEW-2026-11-04: owner observed missing focused sliders/Modus
chevrons during real display preview. Fixed the captured-panel/live-text skin
to redraw shipped FA/UFA slider and selection PNG children after background
erases, sharing shadow digit/knob values; final run captures normal/focus0/1/2/
3/4/7. Stock-reference widget crops within2/255 per channel; both buffers identical
for each held state. Strict host/ARM build and focused regressions pass. Build
build-tv-v3/display-review: scene-module-probe542560/dced32954abe4ca03087f5e93a3c0225;
mod_ui_vendor188488/3467dc0004bdf5b34360eb6f4c289c8e. Last TV sample: stock
framebuffer MD541735daa69dc137743b59efe12db4a19, pan0,0, full16588800-byte
backing/region/MAU0 restoration verified. No helper left; /tmp staging/backup
removed, coredumpnoreset retained. No services/boot/network/persistent change.
Diagnostic only; focused typography, dynamic tabs/values, native widget/provider/
imageCreate and independent startup remain open. Report and dated evidence own
the stock-buffer selection correction and earlier failed-preview records.

UI-REVIEW-2026-11-04: reviewed28ef959..b50e3f0. Fixed SVG image resource
capacity16->32/max alignment/callback validation; upper bytes now tested.
Renderer signed arithmetic UB fixed via shared checked percent helper; all
native zero-divisors raise, prior saturation claim withdrawn. EDOM is explicit
error-policy deviation; no native zero-divide executed. Raw checkbox byte and
independent paired-child coverage added. Real divide fragment replaces stubs.
1771396 renderer/276 setter/56 image and prior native groups pass, plus full
strict host/Unix IPC, focused ASan/UBSan, ARM/qemu and three real-TV CPU units.
Build-tv-v3/ui-review image29380/bfe1350de41b8a6b6a87609ca6c9d3e9;
render234244/c5c94cb8f6cfcd523538147589843772;
setters33896/46cd1dada531c715434e80101da0ecbd;
reference1198032/1f6f229b70eb6b2303df52c4bfd0992f. TV staging separately
hash/size verified, removed/no-helper scan passed, no-reset retained. No
screen/input/device/settings/network/service/boot/persistent change; no pending
job/helper. Review only; imageCreate/live backend/startup/visible gates remain open.

GOAL-PAUSED-2026-11-04: owner paused the goal after commit15e8de8
(SVGImage::create/destroy orchestration), pushed, working tree clean. At that
commit strict host/ASan/UBSan/ARM-qemu, verify.cjs (35 ok lines) and full make
check pass; focused TV run of the svg_image ARM unit exited0 with staging
hash-verified and removed, no helper, no-reset flag intact. Nothing is running,
no pending job/helper/staging. Resume at imageCreate0x10c9430, then
convertOperationIdToIDM, row construction, child visibility internals/live
resources, scrollbar/skin, display/scanout and independent startup. No
screen/input/device/settings/network/service/boot/persistent change.

SVG-IMAGE-2026-11-03: SVGImage::create/destroy orchestration implemented in
common/svg_image.c and verified by18 native/C cases. create0x10c9638:
UIWindow::setId, SVGContext::getImageSupplier, supplier vtable slot2 resource
gate, rect copy, optional parent getClientRect + EASIRect::offset (x to words
0/2, y to1/3), imageCreate. destroy0x10c8ef4: SVGWindow::destroy +
SVGSurface::setCleanUISurface(this+0x9c). The shipped bodies (CRCs
0xbdf31b8d/0xcb48ce8f) are copied at their original addresses with a fake
supplier object/vtable; the offset fragment is copied verbatim. imageCreate
0x10c9430 (SVGSurface/UISurface/drawImageResource raster+actor subsystem)
remains an ops callback, as do the vendor calls behind the ops. Host, focused
ASan/UBSan, ARM/qemu, full verify.cjs (35 ok) and full make check pass;
focused TV CPU of the svg_image ARM unit exit0 with staging hash-verified and
removed. Build-tv-v3/settings-row-render unit27492/
72cffb9a41550743f01580a9e804558e; reference1202736/
55ee2b711faf21b61183479d03ed86c4. No screen/input/device/settings/network/
service/boot/persistent change. No pending job/helper. imageCreate internals,
row construction, child visibility internals, live resources, scrollbar/skin/
module/display/startup/visible acceptance remain open.

SETTINGS-ROW-SELIMAGE-2026-11-03: setSelectionBoxImageId internals implemented
and verified by1770796 native/C comparisons. The shipped140-byte body at
0xd54374 is copied verbatim (CRC0xcf7f04a2) and called from the copied
renderItems case-0x3 path: store id at row+0x2e54, getRectangle("image"),
SVGImage::destroy(row+0x2cf0) unconditionally, then create from rect+8 when the
re-read id is nonzero. New ops destroy_image replaces set_selection_image; the
15th key "image" widens the mask to32768. verify.cjs's qemu timeout was raised
30s→180s (doubled sweep runs ~33s). Host, focused ASan/UBSan, ARM/qemu, full
verify.cjs (34 ok) and full make check pass; focused TV CPU exit0 with staging
hash-verified and removed. Build-tv-v3/settings-row-render unit230100/
b906eb04493376658c6d82588e4089cc; reference1173116/
2db63cd8508c518d76ef9b08332df52d. No screen/input/device/settings/network/
service/boot/persistent change. No pending job/helper. SVGImage::destroy/
create internals, convertOperationIdToIDM, row construction, child visibility
internals, live resources, scrollbar/skin/module/display/startup/visible
acceptance remain open.

LAUNCHER-IMAGEID-2026-11-03: real LauncherHelper::getImageId implemented in
common/launcher_image_id.c and verified by469 native/C comparisons against the
verbatim shipped body0xe4aaf4 (copied to0xe4a000; guard literal0x01791d68
backed by page0x1791000, canary written before mprotect). Mapping: op>61=-1,
state==1 alternate else default, ops30/31/36/37=-1, 42/56/57 state-ignoring,
op52=825/790 asymmetric. Host structural checks, ASan/UBSan, ARM/qemu, full
verify.cjs (now34 ok lines) and full make check pass; focused TV CPU exit0 with
staging hash-verified and removed. Render ops glyph_id can be wired straight to
the real function (op2→733/734/734/734 tested). Build-tv-v3/settings-row-render
unit224760/c389c67af6b879bcf931ef9269951408; reference1170852/
380939250f9bac3df2084c267908ab44. No screen/input/device/settings/network/
service/boot/persistent change. No pending job/helper.
convertOperationIdToIDM, setSelectionBoxImageId/SVGImage internals, row
construction, child visibility internals, live resources, scrollbar/skin/
module/display/startup/visible acceptance remain open.

SETTINGS-ROW-17-19-2026-11-03: renderItems types0x17..0x19 (progress-bar rows)
pass886060 native/C comparisons; every renderItems switch case0..0x1a is now
implemented. Percentage is100*(0x2dfc-0x2df0)/(0x2df4-0x2df0) with truncating
signed division matching the shipped __aeabi_idiv; bars are row+0x1570 (0x17)
or row+0x1724 (0x18/0x19). 0x17 alone uses the alexa rect and row byte0x2e46
for its name/ball branches; 0x18/0x19 use names0x1bd/0x1be/0x1c0/0x1bf and
setDoubleDirectionalBar(1); 0x19's image refresh sets setVisible(1), unlike
0xb. New callbacks: set_ball_image/create_progressbar/set_percentage/
set_double_directional plus a silent __aeabi_idiv trampoline. Division is only
tested with a fixed10..90 range (no div-by-zero characterisation). Build-tv-v3/
settings-row-render unit221916/6f887a7fe7ece4dd590c84e87b9e887e;
reference1168648/8c3f0e7a70091990cbc63513bd244367. TV already awake, no-reset
flag kept, staging size/hash separately verified, test exit0, staging removed,
no helper. No screen/input/device/settings/network/service/boot/persistent
change. No pending job/helper. getImageId's real mapping, image internals, row
construction, child-visibility internals, live resources, scrollbar/skin/
module/display/startup/visible acceptance remain open.

SETTINGS-ROW-11-15-2026-11-03: text-entry variants0x11..0x15 pass394384
native/C comparisons (mode/max3/10,4/5,5/none,2/4,9/15; created row
UStrings0x2e0c/2e14/2e1c/2e24 vs numeric0x2e00 for0x15; 0x13 omits max+cursor
and returns after setEntryMode) plus full strict host, focused ASan/UBSan,
ARM/qemu, all prior groups and focused real-TV CPU. All row-side UString reads
now use the generic row_ustring; no new trampoline was needed after the callee
audit. Build-tv-v3/settings-row-render unit184024/
da0010c9f48ec8f6b969fba1029aa0cb; reference1135628/
983fa244ea672a632a12710fdb7000f6. TV already awake, no-reset flag kept,
staging size/hash separately verified, test exit0, staging removed and no
helper in /proc/*/exe. No screen/input/device/settings/network/service/boot/
persistent change. No pending job/helper. Cases0x17..0x19, row construction,
child visibility internals, live resources, scrollbar/skin/module/display/
startup/visible acceptance remain open.

SETTINGS-ROW-C-2026-11-03: renderItems type0xc (text2/text3/text4+slider)
passes312224 native/C comparisons (four own literals, alignment6 on0x1f68
only, row UStrings0x2e2c/0x2e34, nameless uncreated slider) plus full strict
host, focused ASan/UBSan, ARM/qemu, all prior groups and focused real-TV CPU.
The sweep now covers the full 13-key presence mask plus separate image
(0xb) and textbox (0xc) state passes; the callee audit caught the missing
SVGTextBox::setTextAlignment trampoline. Build-tv-v3/settings-row-render
unit173688/581135cfd4492a0dacf8aac5bd2ec1bd; reference1133784/
40ba362932bf993d0d87e06c1d0440fc. TV already awake, no-reset flag kept,
staging size/hash separately verified, test exit0, staging removed and no
helper in /proc/*/exe. No screen/input/device/settings/network/service/boot/
persistent change. No pending job/helper. Cases0x11..0x15,0x17..0x19, row
construction, child visibility internals, live resources, scrollbar/skin/
module/display/startup/visible acceptance remain open.

SETTINGS-ROW-B-2026-11-03: renderItems type0xb (slider bar+image1/image2)
passes74604 native/C comparisons (both-rect gating, image-state fork with
plain setWindowRect refresh or0x2e4c/0x2e50 create, mixed-state image1
re-create quirk, row+0x1498 slider with0x214/0x216/0x215/0x217 and
setSliderValue) plus full strict host, focused ASan/UBSan, ARM/qemu, all
prior groups and focused real-TV CPU. Harness now separates the image
children's created state from the row child with a dedicated pass.
Build-tv-v3/settings-row-render unit159736/
0aa47f2ca5618763f1350abe5b52b9a0; reference1127136/
6904c4fa5cfb7a46a542a6e470d810e7. TV already awake, no-reset flag kept,
staging size/hash separately verified, test exit0, staging removed and no
helper in /proc/*/exe. No screen/input/device/settings/network/service/boot/
persistent change. No pending job/helper. Case0xc,0x11..0x15,0x17..0x19, row
construction, child visibility internals, live resources, scrollbar/skin/
module/display/startup/visible acceptance remain open.

SETTINGS-ROW-A-2026-11-03: renderItems type0xa (second slider row) passes70456
native/C comparisons (own slidebar/text2 literals, fixed0x1e8.. text-box
names with no font, row+0x1498 slider with0x214/0x216/0x215/0x217,
setSliderRangeValues on the created path) plus full strict host, focused
ASan/UBSan, ARM/qemu, all prior groups and focused real-TV CPU. A full callee
audit preceded the sweep; only the case's own key/label literal redirects
were new. Build-tv-v3/settings-row-render unit147256/
682bb42a43bf68513cdbc58ac655dd0b; reference1118192/
f372ead9eaeb5d488a469284488b0570. TV already awake, no-reset flag kept,
staging hash-verified, test exit0, staging removed, no helper. Cases0xb/0xc,
0x11..0x15,0x17..0x19, row construction, child visibility internals, live
resources, scrollbar/skin/module/display/startup/visible acceptance remain
open.

SETTINGS-ROW-COVERAGE-2026-11-03: corrected a silent renderItems coverage
hole — the presence mask iterated only7 bits so image2/banner/slidebar/text2
were never present and type0x9's body never ran. The sweep is now a full
11-key pass plus a separate point/word/label/flag pass, and type0x9's created
slider is implemented (setWindowRect+setSliderRangeValues+setSliderValue).
66312 genuine comparisons pass with host, focused ASan/UBSan, ARM/qemu, full
verify.cjs and full make check; TV CPU exit0 with staging hash-verified and
removed. A third NUL-sled (SVGSlideBar::setWindowRect 0x10c4790) was caught.
Build-tv-v3/settings-row-render unit137816/9ee7b135e0425d619379400d798ec87c;
reference1114416/9a734643a7b592128c464d3f77529ab4. Cases0xa..0xc,0x11..0x15,
0x17..0x19, row construction, visibility internals, live resources, scrollbar/
skin/module/display/startup/visible acceptance remain open.

SETTINGS-ROW-SLIDER-2026-11-03: renderItems type0x9 (slider row) passes95624
native/C comparisons ("slidebar"+"text2" lookups, empty-char* textbox create
with formatted0x2df8 text, slidebar create from0x2df0/0x2df4 plus
setSliderValue) plus full strict host, focused ASan/UBSan, ARM/qemu, all
prior groups and focused real-TV CPU. Corrected two earlier readings: types
5/6's rebuild fold reads text1 slot12 (not image1) and setScalingType gets
the stale isCreated result while create gets0x92/0x93. Build-tv-v3/
settings-row-render unit136416/12625ef29fda096965cb78d1c58d5b97;
reference1112368/efe772995d71a2f1f264f0ec8694b2a2. TV already awake,
no-reset flag kept, staging hash-verified, test exit0, staging removed, no
helper. Cases0xa..0xc,0x11..0x15,0x17..0x19, row construction, child
visibility internals, live resources, scrollbar/skin/module/display/startup/
visible acceptance remain open.

SETTINGS-ROW-BUTTON8-2026-11-03: renderItems type0x8 (plain button) passes43976
native/C comparisons (0x2eac/0x2eb0/0x2eb4/0x2eb8 names in slots1/0/3/2,
icon-0 create, created setText refresh, no images/glyphs/stores/draw-on-top)
plus full strict host, focused ASan/UBSan, ARM/qemu, all prior groups and
focused real-TV CPU. No new callbacks; no rebuild branch so no crash input.
Build-tv-v3/settings-row-render unit122876/a9960598965254a2454a35d1677ae2b0;
reference1090492/321845c147d592de59a292c8ad296523. TV already awake, no-reset
flag kept, staging hash-verified, test exit0, staging removed, no helper.
Cases0x9..0xc,0x11..0x15,0x17..0x19, row construction, child visibility
internals, live resources, scrollbar/skin/module/display/startup/visible
acceptance remain open.

SETTINGS-ROW-BANNER-2026-11-03: renderItems type0x7 (banner button) passes40904
native/C comparisons (direct "banner" string, type-5 names, four glyphs,
elipses/shadow, icon create, created refresh without setText, setDrawOnTop)
plus full strict host, focused ASan/UBSan, ARM/qemu, all prior groups and
focused real-TV CPU. No new callbacks; the rebuild path folds text1 and is
excluded when null. Build-tv-v3/settings-row-render unit117948/
556e9adbfe0f37fcb4e245c59d767fb1; reference1089004/
e8c29ea89e6b4c4d818a3eba678f87af. TV already awake, no-reset flag kept,
staging hash-verified, test exit0, staging removed, no helper.
Build-tv-v3/settings-row-render. Cases0x8..0xc,0x11..0x15,0x17..0x19, row
construction, child visibility internals, live resources, scrollbar/skin/
module/display/startup/visible acceptance remain open.

SETTINGS-ROW-BUTTON-2026-11-03: renderItems types0x5/0x6 (launcher button +
image1/image2) pass38216 native/C comparisons (destroy/reinit, type5 vs type6
name sets, four glyph ids from getImageId(row[0x2dd4],state), highlight/
sublauncher/elipses/shadow, icon-carrying create, inline0x92/0x93 stores,
setDrawOnTop) plus full strict host, focused ASan/UBSan, ARM/qemu, all prior
groups and focused real-TV CPU. Two ABI fixes: getImageId is two-arg
(op,state) and create_button carries the icon id; the rebuild path faults on
a null image1 and is excluded. Build-tv-v3/settings-row-render unit113460/
accfc355c08beec4f27529c75d2f3e28; reference1086648/
0ecf0c2d784ea39266e0d7db6229d3ed. TV already awake, no-reset flag kept,
staging size/hash separately verified, test exit0, staging removed and no
helper in /proc/*/exe. No screen/input/device/settings/network/service/boot/
persistent change. No pending job/helper. Cases0x7..0xc,0x11..0x15,0x17..0x19,
row construction, child visibility internals, live resources, scrollbar/skin/
module/display/startup/visible acceptance remain open.

SETTINGS-ROW-TEXTENTRY-2026-11-03: the text-entry family0xd/0xe/0xf/0x10
passes33608 native/C comparisons via one parameterised body (names1/0/3/2,
empty-label create, mode/max0/4,0xa/5,0xa/5,1/10, created numeric0x2e00 for
0xe/0xf vs value-text0x2e04 for0x10) plus full strict host, focused
ASan/UBSan, ARM/qemu, all prior groups and focused real-TV CPU. The
differential caught an un-stubbed SVGTextEntryBox::setText (0x10b8160) that
slid through zero halfwords into a neighbouring stub; all twelve callees in
the family are now installed and audited. Build-tv-v3/settings-row-render
unit84360/5478829a37dba33078596133b049a5da; reference1049500/
5c32008cb7758bcb3d3ddceb015533a5. TV already awake, no-reset flag kept,
staging size/hash separately verified, test exit0, staging removed and no
helper in /proc/*/exe. No screen/input/device/settings/network/service/boot/
persistent change. No pending job/helper. Cases5..12,0x11..0x15,0x17..0x19,
row construction, child visibility internals, live resources, scrollbar/skin/
module/display/startup/visible acceptance remain open.

SETTINGS-ROW-13-2026-11-03: renderItems type0xd (text-entry box) passes24392
native/C comparisons (names1/0/3/2 from0x2ebc/0x2ec0/0x2ec4/0x2ec8,
empty-label seven-arg create, entry-mode0/max-chars4/cursor-auto, created
setNumericContents from0x2e00) plus full strict host, focused ASan/UBSan,
ARM/qemu, all prior groups and focused real-TV CPU. Two harness gaps fixed:
the per-case "selectionbox" literal (0xd55140) and the empty-label literal
(0xd55144). Build-tv-v3/settings-row-render unit80200/
cc442f3a259d0edfbf8ada9ce22e2fa9; reference1048972/
0d006d8c71faac8c0f9a0ac7467b20d1. TV already awake, no-reset flag kept,
staging size/hash separately verified, test exit0, staging removed and no
helper in /proc/*/exe. No screen/input/device/settings/network/service/boot/
persistent change. No pending job/helper. Cases5..12,0xe..0x15,0x17..0x19,
row construction, child visibility internals, live resources, scrollbar/skin/
module/display/startup/visible acceptance remain open.

SETTINGS-ROW-SELECTION-2026-11-03: renderItems types0x2/0x3 pass21320
native/C comparisons (selection box names in slot order1/3/0/2, empty-label
create, setSelectedItemWithId; case0x3 image-id call between lookup and null
check) plus full strict host, focused ASan/UBSan, ARM/qemu, all prior groups
and focused real-TV CPU. setSelectionBoxImageId internals remain a stub.
Build-tv-v3/settings-row-render unit68940/de749fa24ece86e7b20de2fdcd06fabd;
reference1028772/806eee8791762ba808a2fd17233dd5e0. TV already awake, no-reset
flag kept, staging size/hash separately verified, test exit0, staging removed
and no helper in /proc/*/exe. No screen/input/device/settings/network/service/
boot/persistent change. No pending job/helper. Cases5..21,23..25, row
construction, child visibility internals, live resources, scrollbar/skin/
module/display/startup/visible acceptance remain open.

SETTINGS-ROW-16-2026-11-03: renderItems type 0x16 (checkbox) passes7592
native/C comparisons (names9/10/11/12, alignment5, empty-label seven-arg
create, 0x2e44 checked; created path setWindowRect/setText) plus full strict
host, focused ASan/UBSan, ARM/qemu, all prior groups and focused real-TV CPU.
Two harness fidelity fixes: row label slots are UString objects (first word
char*) and are now dereferenced everywhere; the checkbox create is a
seven-argument call needing a wide preserving trampoline. The presence grid
widened to five keys. Build-tv-v3/settings-row-render unit57908/
9a3996a5f7b7a557e6df98438d80837b; reference1018508/
b7d9fc934aeb87adb442af25c74289a7. TV already awake, no-reset flag kept,
staging size/hash separately verified, test exit0, staging removed and no
helper in /proc/*/exe. No screen/input/device/settings/network/service/boot/
persistent change. No pending job/helper. Cases 2..25 except0x16, row
construction, child visibility internals, live resources, scrollbar/skin/
module/display/startup/visible acceptance remain open.

SETTINGS-ROW-1A-2026-11-03: renderItems type 0x1a passes3032 native/C
comparisons (shared tail 0x2e8c x4 names without setFont, then the button
case body with 0x2ed0/0x2ecc/0x2ed8/0x2ed4) plus full strict host, focused
ASan/UBSan, ARM/qemu, all prior groups and focused real-TV CPU. The case's
own "button" literal (0xd54e24) needed an owned-string redirect. Build-tv-v3/
settings-row-render unit52876/83222713de62681546e6ca4f43fbccd2;
reference1006308/5c97553c04ccd4331190efb376342993. TV already awake, no-reset
flag kept, staging size/hash separately verified, test exit0, staging removed
and no helper in /proc/*/exe. No screen/input/device/settings/network/service/
boot/persistent change. No pending job/helper. Switch cases 2..25, row
construction, child visibility internals, live resources, scrollbar/skin/
module/display/startup/visible acceptance remain open.

SETTINGS-ROW-RENDER-2026-11-03: renderItems 0/1/4/shared-tail paths pass2264
native/C comparisons (prologue/base/3 rects, type-selected children, created
gates, always-create) plus full strict host, focused ASan/UBSan, ARM/qemu,
all prior groups and focused real-TV CPU. Jump-table dispatch, reconstruct
fallthrough into case 4, dead-temp button create and 0x2dec-label slot read
from the ELF/objdump, not decompile. Build-tv-v3/settings-row-render
unit49420/c2bf2da32e109d5914526814c13b98d0; reference1004372/
f60da58c6f420ab9a6bffe4090e0d6b7. TV already awake, no-reset flag kept, staging
size/hash separately verified, test exit0, staging removed and no helper in
/proc/*/exe. No screen/input/device/settings/network/service/boot/persistent
change. No pending job/helper. Switch cases 2..26, row construction, child
visibility internals, live resources, scrollbar/skin/module/display/startup/
visible acceptance remain open.

SETTINGS-ROW-SETTERS-2026-11-03: label/progress/range setters pass324 native/C
comparisons (child select/created gates/always-stores) plus full strict host,
focused ASan/UBSan, ARM/qemu, all prior groups and focused real-TV CPU. Saved
setType-adjacent bodies closed: empty-format decimal text, wrapped percent with
__aeabi_idiv edges, type-selected children. Build-tv-v3/settings-row-setters
unit33304/91fdb5c24bb31ce2344a7796e6ed6cb8; reference933404/
d295d9d4fb62e388a55e4cc0aa6eda46. TV already awake, no-reset flag kept, staging
size/hash separately verified, test exit0, staging removed and no helper in
/proc/*/exe. No screen/input/device/settings/network/service/boot/persistent
change. No pending job/helper. Actual renderItems/row construction/child
visibility internals/live resources/scrollbar/skin/module/display/startup/
visible acceptance remain open.

SETTINGS-ROW-TYPE-2026-11-03: setType cache/rebuild/render/query and exact child
setter ordering pass12480 shipped ARM/C cases plus prior groups, full host/Unix
IPC, ASan/UBSan, ARM/qemu and focused real-TV CPU. Model type event joins to owned
row cache/child fields; no full widget renderer. Type24 preserves untouched1ca8;
unknown types only change labels. Full renderItems and pending label/progress/
range sources saved. Build-tv-v3/settings-row unit73700/
18e83e5cd1d9a9126172f211a022ad66, reference884992/
6f7d199a7942cbeb9c082c0028feb360. TV already awake, no-reset/free space checked,
staging size/hash separately verified, CPU test exit0, staging removed and no
helper in /proc/*/exe; no-reset flag retained. No screen/input/device/settings/
network/service/boot/persistent change. No pending job/helper. Actual widget/
resource/skin/module/rendering/startup/visible acceptance remains open.

SETTINGS-MODEL-2026-11-03: owned item/text/value/image snapshot and draw providers
pass2048 dispatch calls plus fault injection/deep-copy/reentry checks on strict
host/full suite/actual Unix IPC, focused ASan/UBSan, ARM/qemu and real TV CPU.
Model type writeback retained; default OK is explicit localized provider input;
numeric endpoints use verified %d. Build-tv-v3/settings-model unit77080/
f72781ca27b1d9e525b2e76d676c7684, GLIBC_2.4 only. TV already awake; no-reset
flag/free space checked, staging size/hash separately verified, test exit0,
staging removed and /proc/*/exe found no helper. /conf/coredumpnoreset retained.
No display/input/device/settings/network/service/boot or persistent changes.
No pending job/helper. Actual live item/resource acquisition, module/skin/row
widget integration and rendering/startup/visible acceptance remain open.

SETTINGS-DRAW-2026-11-03: complete parent SettingItemsListBox::drawRow dispatcher
passes18441 shipped ARM/C comparisons plus all prior groups; full strict host/
Unix IPC, focused ASan/UBSan and fresh ARM/qemu units pass.36 types/16 styles/
32 variants/9 bounds exits cover type writeback, setter/image priorities and
temporary string/vector lifetimes. Typed context-bound callbacks and resource
failure unwind, no module/service/hardware integration. build-tv-v3/settings-draw:
unit69108/de6663fcf9ab09417d3da564a7540840;
reference865972/3475e6122271bb8f53986e0c078d7b22. No TV access/wake/staging/
deployment or hardware/boot/network changes; no pending job/helper. Actual
item/text/vector/widget providers, rendering/scanout/startup and visible parity
remain open. Owner reaffirmed TV testing authorization; this item stayed offline.

SVG-LIST-REFRESH-2026-11-03: base/manager updateRow join and row setChecked
pass2880+24 native/C cases and all prior groups, strict full host/Unix IPC,
focused ASan/UBSan and fresh ARM/qemu units. Refresh total+8/slots/wrapping
upper bound and checkbox set-before-cache order established. Row-view fixture
rv_slots[i*8] indexing corrected to rv_slots[i]. Parent virtual+0x60 resolves
to SettingItemsListBox::drawRow (d50f60), saved but still unimplemented. Build
build-tv-v3/list-refresh: update40576/74a98ddc619d6efc9864a8044e67ff41,
widgets50976/920cbb14407eecd17e09f42ab261ac69,
reference747480/7183f3a632fec0682e9ddf83fb016ede. No TV access/wake/staging/
deployment/hardware changes; no pending job/helper. Parent/rendering/backend/
startup/visible parity and full replacement remain open.

ARM-HARNESS-REVIEW-2026-11-03: reviewed0493f91;153 native animation comparisons
and every prior group pass from fresh build-tv-v3/arm-review. Full strict host/
Unix IPC, focused ASan/UBSan and ARM animation/widgets/ui.list pass. Owned string
handles/context, actual parse/free/equality order, signed counts, character bounds
and NULL-name empty construction corrected. Wrong-page scrollbar stub fixed and
all installers bounds-checked. Unpublished OAL1 payload checks are atomic; text
temporary max-aligned; routing prose corrected to vertical. ARM unit68848/
af5a22b097f815056718febb0ec0e1f0; reference727940/
155459ad850f1846299b9d45c2e94390; ui.list79760/
3cc7ac7bb20227ef76d0146571649fe2. Starting14-case binary passed; old SIGSEGV
had no retained core, exact historical cause unproven. Host GDB ARM support
verified; bundled GDB lacks ncurses5. AGENTS updated. No TV access/wake/
deployment/hardware mutation; no pending test/Ghidra/helper job. Full replacement
and native rendering/startup acceptance remain open.

SVG-LIST-ANIM-2026-11-03: startSelectAnimation gates/rect-snapshot/search/
start passes 14 native/C comparisons with exact call order/args, snapshot
words and started float bits, plus full strict host, focused ASan/UBSan,
ARM/qemu and all previous reference groups. ARM unit 41568/
55826924de76d0055dbd52381a71bcab; reference 742252/
a954cefaa3c3435bd604a9b403faa213, build-tv-v3/tab-policy. Disabled/
missing-row/unchanged-rect exits, the +0x24c/+0x25c archive/store, the +12
name/+28 duration fields, the (1,length-1) substring args and the 1000.0f
scale from the literal pool are asserted; both sides run the real atof on
the same bytes with float-bit compare. No new module/service/UI consumer.
Parent refresh, scrollbar construction/rendering internals, owned backend/
context and visible acceptance stay open. No TV access/wake/staging/
deployment or hardware mutation; no pending job/helper.

SVG-LIST-SLIDE-2026-11-03: setSlideValue progress/slider/text routing passes
72 native/C comparisons with exact call order/args, written values and stored
words, plus full strict host, focused ASan/UBSan, ARM/qemu and all previous
reference groups. ARM unit 41960/1e4a649908c226f42070078e4520aeb8;
reference 688504/3b0579ccd12a63417d447f78786c12a4, build-tv-v3/tab-policy.
Two flag bytes, the type word, +0x1498/+0x13c0 bar selection, the +0x1ca8
text box, the empty UString format and the +0x2df8 store are asserted;
progress paths store nothing. No new module/service/UI consumer. Parent
refresh, scrollbar construction/rendering internals, startSelectAnimation,
owned backend/context and visible acceptance stay open. No TV access/wake/
staging/deployment or hardware mutation; no pending job/helper.

SVG-LIST-WIDGETS-2026-11-03: widget-level row/list getters pass21 native/C
comparisons with exact call order/args and return values, plus full strict
host, focused ASan/UBSan, ARM/qemu and all previous reference groups. ARM
unit28016/1f3652f87e52c1b095b9373070778cd7; reference661432/
a6f10183566624e4b0c58788b9ef4d6f, build-tv-v3/tab-policy. Numeric forward
through the embedded +0x18d8 entry and the selected-id created/none gates
with the +0x28c cell-then-array walk are asserted. The differential fixed a
single-vs-double indirection misread at its source. No new module/service/UI
consumer. Row editing, parent refresh, scrollbar construction/rendering
internals, startSelectAnimation, owned backend/context and visible acceptance
stay open. No TV access/wake/staging/deployment or hardware mutation; no
pending job/helper.

SVG-LIST-MODULE-2026-11-03: first ui.list v1 consumer over the verified
layers passes host, focused ASan/UBSan, ARM/qemu and actual Unix-socket IPC.
ARM unit78640/b798fca761bba0127fc824e79be9c6dc; module477796/
cc7cb4a6e792b423a5e9e8015d956426, build-tv-v3/list-service. Owned 9/5/16
geometry; verified key chain with inert render targets; list-state/list-key
over socket/CLI; OAL1 reload persistence; suspend/shutdown gates; clean exit
with socket removal. Widget-level row getters/editing, parent refresh,
scrollbar construction/rendering internals, startSelectAnimation, owned
backend/context beyond words/counters and visible acceptance stay open.
No TV access/wake/staging/deployment or hardware mutation; no pending
job/helper.

SVG-LIST-UPDATE-2026-11-03: row-view getters and the full refresh pass100+20
native/C comparisons with exact call order/args and resulting list state,
plus full strict host, focused ASan/UBSan, ARM/qemu and all previous
reference groups. ARM unit37116/18e9b7c333c0b3453fb5d7d067a3eff1;
reference637612/44c48cac483ec8c83886d682760c8e7d, build-tv-v3/tab-policy.
Slot arithmetic, wrapping last-visible, item bounds/handles, the virtual
total, the stored count word and the refresh operand order are asserted.
The differential fixed a volatile-call harness rule for entry-point calls.
No new module/service/UI consumer. Widget-level row getters/editing, parent
refresh, scrollbar construction/rendering internals, startSelectAnimation,
owned backend/context and visible acceptance stay open. No TV access/wake/
staging/deployment or hardware mutation; no pending job/helper.

SVG-LIST-SCROLLBAR-2026-11-03: scrollbar create forward and setScrollPosition
gating/store/show pass294 native/C comparisons, plus full strict host,
focused ASan/UBSan, ARM/qemu and all previous reference groups. ARM unit
25168/e4ee0a5440050006f786a37a8d060b3e; reference605412/
fbab2d68f4d9e54abaf6a75741b82965, build-tv-v3/tab-policy. Signed
first-vs-vis gating, conditional background/foreground rendering and the
rect/arg forwarding are asserted. No new module/service/UI consumer. Row
getters/editing, parent refresh, scrollbar construction/rendering internals,
startSelectAnimation, owned backend/context and visible acceptance stay open.
No TV access/wake/staging/deployment or hardware mutation; no pending job/helper.

SVG-LIST-IMPL-2026-11-03: updateImpl and rotateRows pass6952 native/C
comparisons with exact call order/args and resulting manager/array/selection
state, plus full strict host, focused ASan/UBSan, ARM/qemu and all previous
reference groups. ARM unit39636/bb24bb2f323f2132bdc1dc37d3db45f0;
reference580456/5e7a254d0d315a088860cc206d03389e, build-tv-v3/tab-policy.
Proved row +0x1C setFocus identity and sret getWindowRect transport; start
clamping, unfocus gating, full/partial distinction, per-row show/update/draw,
hide sweeps, writeback/clamp/refocus and the empty-message path are asserted.
No new module/service/UI consumer. Row getters/editing, parent refresh,
scrollbar construction/position bodies, startSelectAnimation, owned
backend/context and visible acceptance stay open. No TV access/wake/staging/
deployment or hardware mutation; no pending job/helper.

SVG-LIST-SCROLL-2026-11-03: updateScrollBar gating/rect/show/position passes
4320 native/C comparisons, plus full strict host, focused ASan/UBSan,
ARM/qemu and all previous reference groups. ARM unit
33264/ea13fa9dbef0abeb09bb453a2a1a15d6; reference531912/
7e750cd4bc6bd0923809741e00ece1c0, build-tv-v3/tab-policy. Signed
size-vs-total gating, the literal x/y/w/h formula with wrapping arithmetic,
conditional show and the hide path are asserted. The differential caught a
stub-convention defect (r3-clobbering branch to 4-arg stubs); multi-arg
installers now preserve every argument register. No new module/service/UI
consumer. updateImpl, row widget internals, row getters/editing, parent
refresh, scrollbar construction/position bodies, startSelectAnimation, owned
backend/context and visible acceptance stay open. No TV access/wake/staging/
deployment or hardware mutation; no pending job/helper.

SVG-LIST-ROWS-2026-11-03: RowManager field layout, focusItem body and
updatePartial forward pass324 native/C comparisons, plus full strict host,
focused ASan/UBSan, ARM/qemu and all previous reference groups. ARM unit
31856/51f101743bf2de2025e947a8cfb45010; reference496352/
52391ba87be496651ede73f678d3d20f, build-tv-v3/tab-policy. Layout +12 first/
+16 count/+20 selected-rel/+28 rows, wrapping rel arithmetic, ordered row
(un)focus and rel store are asserted against real native bytes. No new
module/service/UI consumer. updateImpl, row widget internals, row getters/
editing, parent refresh, scrollbar/animation bodies, owned backend/context
and visible acceptance stay open. No TV access/wake/staging/deployment or
hardware mutation; no pending job/helper.

SVG-LIST-MOVE-2026-11-03: eight primitive list move/selection/window bodies
pass5040 native/C comparisons with exact call order/args, plus full strict
host, focused ASan/UBSan, ARM/qemu and all previous reference groups. ARM
unit29592/633ac2af584f29dfde1f1796cc74404d; reference476308/
84ac2e10c385693d50c8ea6d3d84f3f9, build-tv-v3/tab-policy. Window up/down
shift without animating; only to-top/to-bottom animate, and the receiver
split (list box versus this+0xf8 manager) is asserted. No new module/service/
UI consumer. Primitive move targets, RowManager internals, row getters/editing,
parent refresh, owned backend/context and visible acceptance stay open.
No TV access/wake/staging/deployment or hardware mutation; no pending job/helper.

SVG-LIST-BODIES-2026-11-03: seven lower SVGListBoxBase key bodies pass26048
native/C comparisons with exact call order/args and handled truth, plus full
strict host, focused ASan/UBSan, ARM/qemu and all previous reference groups.
ARM unit48868/a64cc362dbdb16fa2838f28d2922a16a; reference453928/
1c170d59ddd2622891e4b486501de5aa, build-tv-v3/tab-policy. The differential
caught a real page-down scroll/wrap inversion and proved move/window/animation
primitives target the list box while only manager queries and focusItem target
this+0xf8. No new module/service/UI consumer. Primitive move/getter/editing,
parent refresh, owned backend/context and visible acceptance stay open.
No TV access/wake/staging/deployment or hardware mutation; no pending job/helper.

SVG-LIST-INPUT-2026-11-03: SVG key/message and typed row-value callback routing
pass999216 native key cases,49344 message joins and68640 type/raw-value cases,
full strict host, focused ASan/UBSan, ARM unit and all previous reference groups.
ARM unit26824/9c01c0509bbedcf847a4ab550d2f3fc5; reference387540/
3277a450de22e3949b2f19e1df75eee5, build-tv-v3/tab-policy. Full-width widget
aliases/priority/original operands and separate raw row sources are preserved.
No new module/service/UI consumer. Lower movement/select/page, primitive getters/
editing, parent refresh, owned backend/context and visible acceptance stay open.
No TV access/wake/staging/deployment or hardware mutation; no pending job/helper.
Owner requested stopping after this item and its handoff/commit/push.

SETTINGS-LIST-2026-11-03: list map/Right-Left/Digit callbacks pass65600 shipped
map/matcher and138240 native method cases, full strict host, focused ASan/UBSan,
ARM unit and all prior groups. ARM unit30512/175c832887165a55aa210d4e0dc33742;
reference358336/3ac22cad43a7e8901ad147801d5e296b, build-tv-v3/tab-policy.
Original row and post-key record are separately pinned lifetimes; Digit consumes
iff row exists, mirrored events are fresh. No new module/service/UI consumer.
Typed row values/lower SVG movement/routing/parent refresh, owned backend/context
and visible acceptance remain open. No TV access/wake/staging/deployment,
actual keys/drawing/settings writes or pending Ghidra/build/helper job.

SETTINGS-NAVIGATION-2026-11-03: navigateInList callback body passes101384
shipped ARM state/action comparisons, including signed viewport wrap/captured
geometry and repaired cursors before read. Full strict host, focused ASan/UBSan,
ARM unit and all prior reference groups pass. ARM unit28652/
329ea6b5c147420d8b66e2ea4bd247b1; reference320444/
b26527ce44cd218d558d24f0ca7da126, build-tv-v3/tab-policy. Active entries are IDs,
not pointers/widget indices. Count/cursor safety outside valid native domain
is explicit. No new module/service/UI consumer. Widget keys/lower SVG/row,
parent refresh, owned backend/context and visible acceptance remain open. No
TV access/wake/staging/deployment, keys/drawing/settings change or pending job.

SETTINGS-INPUT-2026-11-03: qualified base map/five callback input bodies pass
65600 shipped map/matcher routes and86400 native method cases. Full strict host,
focused ASan/UBSan, ARM unit, metadata/token/vtable verifier and prior groups pass.
ARM unit33244/ad1ad9e636556ead378bc63c3afbcf02; reference293592/
4f6b30beff52c1ef1c70f23a79160beb, build-tv-v3/tab-policy. No new module/service
or UI consumer. navigateInList/list-key implementation, parent refresh, owned
backend/context and visible acceptance remain open. No TV access/wake/staging/
deployment, keys/drawing/mute/setting change or pending Ghidra/build/helper job.

TAB-LEAF-2026-11-03: six callback handler bodies pass238860 shipped ARM cases,
including the actual signed-division helper, logical raw digit writes, action/
event identity and handled truth. Full strict host suite, focused ASan/UBSan,
ARM unit and all previous reference groups pass. ARM unit34024/
88e3284f0522353e59df410462de86e9; reference239948/
242d1b0f249cadfd4a8ade6487f97768, build-tv-v3/tab-policy. Volume uses isShowing;
digit end is qualified SVG, others virtual. No new module/service or UI queue
consumer. Remaining settings map/list/mute bodies, backend/context integration
and visible acceptance remain open. No TV access/wake/staging/deployment or
persistent mutation; no pending Ghidra/build/helper job.

TAB-DISPATCH-2026-11-03: common fallback map and pre-first key join pass65600
actual shipped ARM map/matcher cases and16384 caller joins, plus full host,
focused ASan/UBSan, ARM/qemu unit and prior reference groups. The joins install
the separately verified C pre-handler as a virtual method, not a second
independent proof of that body. ARM test44532/e25592dbcfbb7146f83018ffba44815c;
reference205780/b36b2bd2db145f79b9ccd13b5999bea4, build-tv-v3/tab-policy.
No new module/service or attached UI consumer. Base/leaf handler implementation,
owned backend/context, permission/lifetime gates and display acceptance remain
open. No TV access/wake/deployment/persistent change or pending job/helper.

TAB-PREHANDLE-2026-11-03: full outer method body implemented via callbacks,
65664 valid-tree ARM trace/message/state/handled-truth cases match. vertical_tabs
marker and caller zero/nonzero contract verified. Invalid missing-child cases
return ENODATA safely, not claimed native parity. Full host/focused sanitizer/
ARM policy and prior reference groups pass. Native pure test41588/
a22c76e4c4d19719b0c646f7b74d2ae9; reference183692/
c7f77c6d0b832860186390ab7ca64262, build-tv-v3/tab-policy. No new module/service
or attached UI consumer. Fallback map was subsequently implemented by
TAB-DISPATCH; owned backend/runtime context, permissions
and display acceptance remain open. No TV access/wake/deployment/persistent
change or helper/Ghidra/build job pending after checks.

TAB-EVENTS-2026-11-03: common callback controller implements the recovered
onUpDownPress/onRightLeftPress method bodies;1008 shipped ARM action/argument/
state comparisons pass, including changes during callbacks and original-message
identity. Full host suite, focused sanitizer/ARM policy and prior reference
groups pass. ARM pure test21512/e032185de9554ef077d02570bb4a60aa;
reference113600/8f69a99ddbc17289e2433a15e3a6847e, build-tv-v3/tab-policy.
No new module/service or attached UI
consumer; outer pre-handler/focus/permission/backend integration remains open.
No TV access/wake/staging/deployment/persistent change or Ghidra/helper pending.

HOTEL-CONTEXT-2026-11-03: settings now publishes read-only settings.hotel v1;
hotel-state works through actual Unix IPC. HMCSettings mapping/column_int byte/
word semantics verified; saved DB150e2be30e5948571860a8c60c9da525 reads0/1/0
with content unchanged. Not a TV cache poll. Common helper composes ui.profile
with persisted hotel values, retaining app/media/entry. Peer-publication rollback/
removal lifetime and closed writable-state bugs fixed.345 shipped row-copy
cases, prior corpora, real vendor-SQLite ARM DSO/corpus, host/sanitizer/policy/IPC
and23-source-module host loader checks pass. Native build only settings24588/
636e6abd4526dcea42dd523d349bdc76/maxGLIBC2.4; test485204/
6705c8bb048fe4526d49b67a7c7b1902, build-tv-v3/tab-policy. CONTENT-HEADER-OWNERSHIP
also confirms show+50 clears content's own five full-screen pointers, not paint
or TabDialog's header. No TV access/wake/staging/deployment/installed ABI/recovery
change. No helper/build/Ghidra job pending after checks. Controller/native
defaults/writers/cache/app/permission/visible parity remain open.

TAB-WRITEBACK-2026-11-03: ui.navigation v2 now exposes independent tab/item/
raw submenu-byte setters via C/CLI/actual Unix IPC. v1 prefix retained; OAN2
preserves all raw state and reads OAN1.1792 shipped setter cases/1792 DSO reload
round-trips, prior corpora, full strict host, focused sanitizer/ARM-qemu DSO
checks and23-source-module host preflight pass. Native build only mod28936/
4e0364e286f500720dad7d917422190e/maxGLIBC2.4; test492940/
d686e6827c8b088e289c56ae9dce3929, build-tv-v3/tab-policy. Corrected picture
content+18 as isShowing and+8/+c show/hide; immediate destruction after false
is not proved. Full event/lifecycle/consumer/hardware acceptance remains open.
No TV access/wake/staging/deployment or installed ABI/recovery change; no job/
helper pending. Paused/resumed research did not leave a running experiment.

TAB-CONTEXT-2026-11-03: source now builds23 modules. New ui_profile/ui.profile
v1 snapshots explicit swprofile file and exposes copied immutable connectivity/
hotel-support facts (exact-one semantics/default0/1). Saved profile both1,
MD5 a1d9e5e80a926a6e0abd812c98852894; this is not active hotel mode/live state.
Network-tab37a0 source is menu-capability byte9, not Wi-Fi availability. Scalar
decoder/shipped ARM65281 hashes/27 profile lookups, preceding884736/9216
corpora, full strict host suite, focused sanitizers/ARM DSO lifecycle and host
23-module preflight pass. Native build only ui_profile36832/67e4491c6909c2a251d38d62131e9d54/
maxGLIBC2.4; test483612/8c15a5d5bc6acb1671b2ada0b7e3356b,
build-tv-v3/tab-policy. No TV access/wake/staging/deployment, installed ABI/
recovery change or job/helper pending. Mutable hotel/app/media/entry context,
permissions/writeback and navigation/UI consumer remain open.

TAB-SELECTION-2026-11-03: initial fallback/selection helper implemented from
UIGroup and TabDialog ARM. Missing requested tab retains group index0 ->first
created tab; empty group focused_tab=-1/content_tab=0.9216 actual group-code
qemu cases pass in addition to884736 availability cases. Full host suite and
focused sanitizer/ARM tests pass. Final ARM pure test25220/d797381250fd2b7955961b249bf27454;
reference49624/47edeca6b311b14de6e6d8d842ca8e29, build-tv-v3/tab-policy.
No TV connection/wake/deployment or current-state inference; no job/helper pending.
Runtime context, content permission/writeback and queue/UI consumer remain open.

TAB-NAVIGATION-2026-11-03: reviewed consumer prerequisites against fresh ARM.
common/tab_policy availability matches actual shipped168-byte predicate under
qemu in884736 cases, including raw byte XOR/default IDs. Initial focus request
is open!=0 or signed item>0, still subject to content/permission gates. Corrected
old key-handler address: d700a0, not d6faec. Full host suite and focused
sanitizer/ARM pure tests pass;
build-tv-v3/tab-policy is offline-only, no TV connection/wake/deployment.
Native context, unavailable-tab fallback, content/writeback and UI consumer
remain open. No current TV-state inference from the older suspended record.

NAVIGATION-SERVICE-2026-11-03: ui_navigation publishes ui.navigation v1,
retains firmware-default0 tab/row/open fields and queued route IDs, exposes
nav-* CLI/Unix IPC. take copies current selection; OAN1 reload preserves state
and pending IDs. Project queue16, no drawing/modal dispatch/provider calls.
Full strict host/focused sanitizers/ARM-qemu and actual local Unix IPC pass;
host loader preflight includes new module (source22). Native build only DSO
26488/da07746c756b32322156219eceb36142/maxGLIBC2.4; test482168/
feeab5416f0c2be1e926db176ece119c/maxGLIBC2.17, build-tv-v3/navigation-service.
No target loader/hardware acceptance, TV access/wake, staging, deployment or
settings/persistent change. Latest imported TV record still reports suspension;
no current-state inference. No helper/build/Ghidra job pending. UI consumer/
TabDialog writeback/queue pressure/native interaction and other parity open.

LAUNCHER-ROUTING-2026-11-03: common launcher_route adds full62-entry signed
operation result conversion and28 ordered unconditional settings plans.
Firmware main pre-handler active-item branch ends main dialog with converted
result; DemoApp modal return reaches OperationFinder under its guard, queues13
for settings -> TabDialog(true,false). Focus/edit/sublauncher branches prevent
universal Select claims. Missing writes retain row/open state; enqueue is not
immediate dispatch. Not yet service/skin/IPC integration;4b/a6 and provider/
runtime/modal branches open. Logging/telemetry excluded. Full host/focused
sanitizers/ARM-qemu and independent62/28 firmware corpora pass. Native test
build only26996/33b69aae50bed048b2c73a592d7c1acf/GLIBC2.4, build-tv-v3/
launcher-route. No TV connection/wake/keys/staging/deployment; last imported
TV session still reports suspended, not newly polled. No job/helper pending.

AGENT-WORK-REVIEW-2026-11-03: reviewed ff89e27..e7e7333. Scanner now confines
key reads to eligible heap/Aurora read-only maps, translates snapshot pointers,
requires complete printable terminated keys and escapes delimiters. +ac is a
possibly stale lookup key (fresh ARM); raw+a4 UString metadata always retained.
Original prefix/snapshot defects reproduced. Full host/focused sanitizers/
ARM-qemu pass. Native build only37392/dc22cd80cc1d6b0f5e26ba730c3186e9/
GLIBC2.7, build-tv-v3/review-latest; not staged or executed on TV.
154 navigation case-local call inventories and SubLauncher virtuals verified
offline. Corrected uninventoried TabDialog absence/tab ownership and identical
VK/ICE claims. Last imported navigation session reports TV suspended; no TV
connection, wake, keys or hardware/persistent change in this review. No current
TV state/persistence inferred from old snapshots. No helper/build job pending.

UI-GLYPH-ROUTING-2026-11-03: firmware conditional dispatch verified through
doExecute/renderText/drawCharacter; nonnull GPU getter selects GL drawText,
null selects CPU fallback. Saved vtables/context verify nonnull configuration,
not execution of the captured frame. Probe optional RGBA base/opaque-parent
regression passes host Mesa/focused sanitizers/TV. Opaque178,29,43,255 title
gives1318 white core/1072 differences vs vendor1446, not a parity fix. RGB sampled
from saved background; title alpha255 is an explicit comparison condition.
Actual parent/FBO/presentation remains open. Native161920/MD5
e59d750f830df849618c4898281778bd/maxGLIBC2.7, build-tv-v3/glyph-background;
output8294400/be8e8e0ae0abe3e2aeb1ee9937fa4614 downloaded/hash checked.
All staging/helpers gone; same boot71f7eb63-727f-4b9a-a9c7-2b04dc3f9197,
fb1 pan0,1080/backing41735daa69dc137743b59efe12db4a19, hook/hosts/SSH22/
telnet2323/Samba REJECT. No window/swap/input/settings/restart/persistent change.
Owner requested handoff/commit/stop; no helper/build/Ghidra job pending.

UI-FONT-GPU-2026-11-03: lower scene_gles coverage-glyph/FBO composition API
implemented from shipped ARM/shaders. Full strict host, focused ASan/UBSan,
ARM-qemu geometry and owner-approved native private-pbuffer synthetic/title
tests pass. No service/wire/UI integration, no window/visible acceptance.
One-pass core1971 still differs from vendor1446 by525; two-pass core1228 differs
by1150, so this is NOT a closed pixel fix. Native-varying versus old-composition
shader gives identical two-pass full hash; do not fit offsets or blame fonts.
Persistent framework/task/client/renderer/context graph was read, but actual
title draw execution was not traced; the old Surface was freed/rejected.
Final native160268 bytes/MD5 772970e414644b47ec2c3b415a7a1cbd/maxGLIBC2.7,
build-tv-v3/glyph-gpu. Corpus8294400/25e09914c06a252c31cf92de49d419ef.
All staging/helper gone; same boot71f7eb63-727f-4b9a-a9c7-2b04dc3f9197,
fb1 pan0,1080/full backing41735daa69dc137743b59efe12db4a19, hook/hosts,
SSH22/telnet2323 and /vendor/iptables Samba REJECT. No display drawing/input/
settings/restart/persistent mutation. ui.title stays default-off; no job pending.

FONT-X-OFFSET-2026-11-03: closed getter error: b42468 returns -signed font+5,
not zero. Guarded live font18 header reads0xe9 (-23); shipped font18/font7
minimum-lefts-23/-18 explain title23 and normal MODE-row18. common/font_box
now reserves the global offset and positions start/center/end accordingly.
Title origin23,5/ink136..388,31..85 matches saved vendor bounds; core pixels
still differ, so title default-off and complete raster/style parity remain open.
Full host/focused sanitizers/ARM-qemu/native memory-only corpus pass. Native
162884 bytes/MD5 22074919b41c8f0e789f0e3615ae3029/maxGLIBC2.7, build-tv-v3/font-x.
Separate size/hash verification before execution; staging gone/no helper/job.
Same boot71f7eb63-727f-4b9a-a9c7-2b04dc3f9197/live1785/hook/hosts, SSH22/
telnet2323 and Samba REJECT; no display/input/device/settings/persistent change.

UI-TITLE-LIVE-GRAPH-2026-11-03: owner opened stock settings panel. Later ready
capture confirms red panel and title ink136..388/31..85. View-only heap scan plus
firmware-grounded pointer reads find foreground Surface108,5,691,95 and retained
LineObj23,5, exact Instellingen/zero margins/start1/center3/unit glyph ratio.
Flag+1b1 maps to CharClipping, not bold. X assignment remains open; no UI source
or coordinate change. Offline saved graph verifier passes; private data durable
in workbench/title-horizontal-20261103. Scanner32936 bytes/MD5
9d542f8a2cc4121590a18a45552871f1, separate verification before execution,
removed/independently checked. Same boot71f7eb63-727f-4b9a-a9c7-2b04dc3f9197/
live1785/hook/hosts. No drawing/keys/settings/device/persistent change or helper/
job pending. Earlier launcher captures were stale relative to owner ready cue;
no MAU defect established, no fbregion execution. Owner can use TV normally.

UI-TITLE-BOX-2026-11-03: optional title now uses existing boxed alignment/clip
renderer, full583x90 viewport; font18 height80 gives local Y5. Corpus absolute
ink113,31..365,85 agrees vertically with dated vendor sample;23px X open, title
default-off. Full host/focused sanitizers/ARM-qemu and native memory-only corpus
pass. Native tests/font_box154344 bytes/MD5 4da2f04d1f5f857d2a69b69598cbf9da,
maxGLIBC2.7, build-tv-v3/title-box. Separate hash check before execution, staging
removed/absence checked and no helper/job pending. Current read-only sample:
same boot71f7eb63-727f-4b9a-a9c7-2b04dc3f9197/live1785, firmware/hook/hosts
hashes match, SSH22/telnet2323 listening, Samba OUTPUT REJECT retained. No
display/input/device/settings/persistent operation; not reboot persistence proof.

UI-WORK-REVIEW-2026-11-02: reviewed through6822fce, fixed scanner read-span
overflow and ui.edit_init bypassing the lab flag. Full host/focused sanitizer/
ARM-qemu checks pass; build-tv-v3/review-20261102, details/hashes in report.
No TV connection, display operation or deployment in this review. The other
agent's saved live-scan-title-2026-11-02.txt records a created font18 title
candidate and actual list/row geometry; this supersedes the earlier absence
sample for those observations, not a current live poll. ui.title remains
default-off with unexplained draw/layout delta. Durable copy of that agent's
research: artifacts/workbench/agent-ui-review-20261102; no helper/job pending.

UI-ROW-LABELS-2026-11-02: offline label-source trace completed. Ordinary key
constructor/drawRow/setLabel add no prefix; langprofile Languages/Dictionary
contains41 locales/2435 records. MODE hash5aa5907f record987 resolves dut slot10
to exact Modus bytes4d6f64757300. Hash-checked bounded full-table evidence script
passes; live translation-fit flag and actual parent/resource/ratio state remain
open. No fitted-coordinate/renderer/persistent change and no TV connection in
this investigation. Owner's latest observation is awake HDMI1 external video;
last verified device/access/privacy state is the following historical sample.
Handoff updated and work stopped as requested; no helper/build/Ghidra job pending.

UI-LIVE-OBJECTS-2026-11-02: read-only vtable-candidate scanner added/tested.
Native32736 bytes/MD5 c7ac91ee12465bad32819cebfbe13c57/GLIBC2.7,
build-tv-v3/ui-scan. Full strict host/focused sanitizers/ARM-qemu pass; native
four-heap-range176934912-byte scan completes:6 uncreated textbox candidates,
no settings/row/list/dialog candidate in that subset (not global absence).
Owner reports awake HDMI1 external video. Blank OSD/WS OTHER do not mean standby
or crash; one Menu1048 POST201 produced no observed menu. No navigation/power/
device operation followed that report; this turn returned to view-only work.
Old wspoll.c not run due to concrete parser bugs; host Node WS queried state.
Same stock boot71f7eb63-727f-4b9a-a9c7-2b04dc3f9197/live1785/zombie1967/
firmware64c252340d3af6c5d66072611b7bad7a/access/privacy; staging removed and
checked, no helper/job pending. No persistent change. Actual settings instance/
text/ratio/skin and visible acceptance remain open; fitted origins unchanged.

UI-TEXT-VIEWPORT-2026-11-02: common/font_box.c joins recovered widget alignment
mapping with vertical/local line rendering. Exact9-alignment pixels and actual
460->489/488/font7/20 render54 offscreen lines, Y2/1. Full strict host/focused
sanitizers/ARM-qemu/native TV CPU tests pass. Native152496 bytes/MD5
e0c91d6934f7803622016fd48bbb427a/GLIBC2.7, build-tv-v3/font-box. Same stock
boot71f7eb63-727f-4b9a-a9c7-2b04dc3f9197/live1785/zombie1967/access/privacy;
staging removed/checked, no helper/job pending. No display/device/settings/
persistent operation. Settings/Picture/SVGDialog margin bindings and BitmapFont
X offsets were incorrectly called0; FONT-X-OFFSET corrects that to the negative
global minimum-left bearing. Base-list ctor insets0, setLabel adds no fixed prefix. Actual
parent/window/text/resource/ratio state still open: conditional origin31,184
does not establish old fitted49,184. No guessed offset or UI fit replacement.

UI-TEXTBOX-COMPOSE-2026-11-02: common/widget_layout.c composes fresh normal
single-line textPos surfaces, alignment/font marker policy; full-height row
slices, not top/bottom cap subtraction. Actual460->489/488 and20 live startup
font metrics yield heights66/70 and fonts7/20 for an explicit parent. Text
color strings are stroke, fill none. Pre-mask textPos rejected pending complete
second-pass/cache support. Full strict host/focused sanitizers/ARM-qemu/native
TV CPU tests pass. Final native124016 bytes/MD5 d1e11762fe72fc0d2314731bd953e2ad/
GLIBC2.7 in build-tv-v3/textbox. Same stock boot71f7eb63-727f-4b9a-a9c7-
2b04dc3f9197/live1785/zombie1967/access/privacy; staging removed/checked,
no helper/job pending. No display/device/settings/persistent operation. Actual
parent/glyph-origin/ratio/clip and visible text integration remain open; fitted
UI coordinates and captured panels unchanged.

UI-ROW-WINDOWS-2026-11-02: ordered BinSVG group geometry now in
common/widget_layout.c; exact iterator rectangle accessor in common/binsvg.c.
Fresh firmware proves first mask raw/pre-mask identity/later cached transform
and normal rowItems/mRowM -> child-window composition. Actual460 tests derive
text1/labelLong/text2 for an explicit parent, not a live widget instance.
Full strict host/focused sanitizers/ARM-qemu/native TV CPU tests pass. Native
85492 bytes/MD5 7d40f2f7997459b0e683e82b5eb02a71/GLIBC2.4 in
build-tv-v3/row-windows. Same stock boot71f7eb63-727f-4b9a-a9c7-2b04dc3f9197/
live1785/zombie1967/access/privacy; staging removed and checked. No display/
device/settings/persistent operation, no helper/job pending. Animation groups
explicitly unsupported; actual parent/textbox/text-origin/style integration
remains open and fitted UI origins unchanged.

UI-THEME-SKIN-2026-11-02: ui_vendor now holds/rebinds ui.theme and resolves
DialogLauncher animation markers from resource bytes. First numeric mode wins;
only copied mode survives selection/removal. Missing resource/markers means0,
missing optional provider retains stock4 fallback, ui.fs_type override retained.
ui.launch_anim remains default0/lab-only, not a vendor launcher transition.
Full strict host, focused sanitizers, ARM-qemu/native TV real-DSO policy/lifetime
tests pass, live resource selects60/type4. Native test479640 bytes/MD5
e876bcf71623a2ad6333402a7184827f; ui_vendor161632 bytes/MD5
72c2d2ba71d5751a8542aff979354ab9, both maxGLIBC2.17, build-tv-v3/theme.
Recorder display/injected progress: no visual/device acceptance claimed. Same
stock boot71f7eb63-727f-4b9a-a9c7-2b04dc3f9197/live1785/zombie1967/access/
privacy; all staging/fixtures removed and checked, no helper/job pending.
Actual row/textbox geometry, styles and visible integration remain open.

UI-THEME-PROVIDER-2026-11-02: common/svg_pack.c owns a fully validated immutable
index/binary snapshot; mod_ui_theme publishes ui.theme v1 (record/named/count).
Borrowed views require a service hold. Full strict host, focused ASan/UBSan,
ARM-qemu and native TV real-DSO lifecycle+702-record corpus checks pass. Source
now21 modules; preserved16-module stage/installed ABI1 unchanged. Native test
508228 bytes/MD5 9975f90fcce4483dd9b2187d034b549e/GLIBC2.17; provider
47116 bytes/33609e021a52fab6c3e9b61b0459d6d4/GLIBC2.4 in build-tv-v3/theme.
Same stock boot71f7eb63-727f-4b9a-a9c7-2b04dc3f9197/live1785/zombie1967/
access/privacy; staging and synthetic fixtures removed and independently checked.
No device/display/settings/persistent changes, no helper/job pending. Actual UI
service ownership/rebind and widget/text integration remain open; current panels
and text origins unchanged. Failed replacement still has no host binary rollback.

UI-BINSVG-VIEW-2026-11-02: common/binsvg.c adds bounded immutable record
validation/iteration and first-match named rectangle lookup, optionally scoped
to the first matching group (including descendants). All702 records/11888
elements/6733 rectangles/39 animations pass strict host/focused sanitizers/
ARM-qemu/native TV; full host suite passes. Actual477 slices now feed the
maintained geometry helpers from the pack, with an explicit test window.
Native75356 bytes/MD5 4ecee7b4a67391ff35dcc22ac47ed2cd/GLIBC2.7 in
build-tv-v3/binsvg. Live theme hashes match offline copies. Same stock boot
71f7eb63-727f-4b9a-a9c7-2b04dc3f9197/live1785/zombie1967/access/privacy;
staging removed and checked. No device/display/persistent changes, no helper/
job pending. Indexed loader/theme provider/actual widget integration remain
open; current UI still uses fitted origins/captured panels.

UI-HORIZONTAL-ORIGIN-2026-11-02: common/font_text.c adds aligned line layout/
drawing with physical width, center overhang trim/reset-X and end right-bearing/
reverse paint order, correcting the previous advance interpretation. Whole-line
validation; explicit plain EF41 unit-ratio scope, no word justification/shaping.
Full strict host, focused sanitizers/corpus, ARM/qemu and native TV synthetic/
30-line font7/16 offscreen checks pass. Native82476 bytes,
MD5 bd1384ee414f673ad2858477ddcc7d3c, GLIBC2.7, build-tv-v3/font-line.
Same stock boot71f7eb63-727f-4b9a-a9c7-2b04dc3f9197/live1785/zombie1967,
hook/hosts/access/privacy; staging removed and checked. No device/display/
persistent changes, no helper/job pending. Actual widget style/resource/clip/
vertical-origin integration remains open; existing UI origins still fitted.

UI-TEXT-ORIGIN-2026-11-02: concrete list/row/textbox margin bindings resolve
the zero-margin base getter. Vertical logical placement and phase-preserving
ratio-floor helpers implemented in common/text_origin.c. Strict full host,
focused sanitizers, ARM/qemu and native TV contracts pass. Native30248 bytes,
MD5 d8dcf038231ff43f355573d7798f7b7a, GLIBC2.4, build-tv-v3/text-origin.
Same stock boot71f7eb63-727f-4b9a-a9c7-2b04dc3f9197/live1785/zombie1967,
hook/hosts/access/privacy; staging removed and independently checked. No
display/device/persistent change, no helper/job pending. Horizontal/direction/
actual style/coordinate/runtime theme integration remains open; UI origins
remain fitted. See UI-TEXT-ORIGIN for exact entries and rejected assumptions.

UI-SLICE-STRETCH-2026-11-02: retained double-ratio horizontal stretch and middle
destination construction implemented; composed raw477→measured/painted row test
passes without screenshot fits.49,538 VFP rectangle cases pass ARM/qemu and
native TV, full strict host/focused sanitizers pass. Native46836 bytes,
MD5 d38cfe511c7b0b6f3aaa8ba31c57b92d, GLIBC2.4, build-tv-v3/slice-stretch.
No device/display/persistent changes. Same boot71f7eb63-727f-4b9a-a9c7-
2b04dc3f9197/live1785/zombie1967/access/privacy; staging removed and checked.
No helper/job pending. Runtime theme/client-window/text-origin integration
remains open; fitted UI coordinates unchanged. See UI-SLICE-STRETCH.

UI-LIST-METRICS-2026-11-02: raw slice measurement, painted-row cached metrics
and visible-count ordering implemented in common/text_layout.c. Raw475/477
slice heights give step70/top16/bottom10. Strict full host/focused sanitizers/
ARM-qemu and native TV list_metrics test pass. Native36008 bytes,
MD5 e888fe330468ff6b40e61b3e883d3c1d, GLIBC2.4, build-tv-v3/list-metrics.
Same stock boot71f7eb63-727f-4b9a-a9c7-2b04dc3f9197/live1785/zombie1967,
access/privacy, staging removed and checked. No device/display/persistent change.
Older widget-name expansion corrected at source; pointer chains retained.
Runtime transformed inputs/window step/text origin and UI integration remain
open; optional live label positions remain fitted. No helper/job pending.

UI-MASK-LAYOUT-2026-11-02: common/text_layout.c now also supplies explicit
mask positioning and vertical/horizontal/mirrored row arithmetic, recovered
from firmware. Strict host/full suite, focused sanitizers, ARM/qemu and TV
tests pass. Native26776 bytes/MD5 f45e0b8791697caa2cf09da628cb4d51,
GLIBC2.4 in build-tv-v3/mask-layout. No display/device operations. Same stock
boot71f7eb63-727f-4b9a-a9c7-2b04dc3f9197/live1785/zombie1967/access/privacy;
staging removed and independently checked. No helper/job pending. Actual
runtime metrics/slice composition/text origin and full widget integration are
open; current optional live label origins remain fitted. See UI-MASK-LAYOUT.

UI-TEXT-GEOMETRY-2026-11-02: common/text_layout.c implements the recovered
single-line textPos height adjustment with float32/truncation and bounded errors.
Foreground consumes+1ec textPos; +254 is addition. This corrects the newer
research's width/round-half-away/unknown-consumer claims. Strict host/sanitizer/
full suite and49,728 ARM VFP comparisons on qemu and TV pass. Native17620 bytes,
MD5 873adb0528dc642df3fab21e6be64cc9, GLIBC2.4, build-tv-v3/text-geometry.
Same boot71f7eb63-727f-4b9a-a9c7-2b04dc3f9197/live1785/zombie1967, hook/hosts/
access/privacy and safety markers; no device/framebuffer access. Staging removed
and independently checked. No pending helper/job. Goal resumed; actual row/mask
positioning, baseline and complete layout integration remain open.

UI-GLYPH-DRAW-2026-11-01: single-glyph RGBA compositor, clipping/signed bearings
and firmware coverage arithmetic implemented. All52022 shipped glyphs compared
to stored coverage offscreen; full host249 plus three font groups, focused
ASan/UBSan, ARM/qemu and TV pass. Native build-tv-v3/font-draw identities are in
the report; no device/framebuffer access. Same stock boot71f7eb63-727f-4b9a-
a9c7-2b04dc3f9197/live1785/zombie1967/access/privacy; staging removed and checked.
SVG marker mapping confirms focused488 is bold with a different text rectangle
from regular/default489; captured recoloring is not focus text parity. String
layout/font-data provider/UI text integration remain open. Owner requested
handoff and stop after this item; no helper/build/Ghidra job remains pending.

UI-FONT-LIVE-2026-11-01: common/font_pack.c reads the vendor index and one
record by ID (font7=847,332 bytes; font16 also loaded from the live /vendor2
pack; the 30 MB pack is not loaded whole). common/font_text.c renders one LTR
packed-UTF8 line with EF41 advances, explicit spacing, a clip and
common/font_draw coverage compositing; it validates the whole line before
drawing (missing/invalid draws nothing). Fits vs the corrected capture: row
labels font7 at (49|79,184+70*row) IoU0.9799..0.9840; text values font7
(Natuurlijk493,183; Uit553,533; Auto536,605; Aan545,673) IoU0.875..0.954; slider
digits font16 at (659,250+70*(row-1)) IoU0.907..0.921; disabled "Beeld zoomen"
font16 grey at (51,602). C measures font7 height61/advances118,143,302,168,48,
67,83 and font16 height68/digits49,51. ui_vendor ui.text=1 pre-renders 17
items, erases only the captured text strips (labels x40..486, text values
x480..680, digits x648..738) and blits live text; missing/invalid font falls
back to the captured panel. Title/tabs/slider graphics and focus overlays stay
captured; row8 uses the visible captured string. Host check-font-pack/
check-font-text/check-ui-settings-text (live+missing) pass; full make check 251
indented checks plus the font groups. Real fb1 (PID20201, ui_engine1952912c… v2,
ui_vendor e0e7a690…) vs the corrected panel: 24,545/2,073,600 any-channel
(1.184%), only22 px >8 (max11), RMSE0.2712/255; rows0-4/6 have no >8 diff
(row5 5, row7 7, row8 10). fb1 restored (16588800 bytes, offset0,1080), staging
removed. Next: title/tabs/slider graphics/focused labels (firmware geometry
only — analysis/ui-text-setup-2026-11-01 records the decoded state-indexed
resources and renderForeground line/font/alignment fields; transformed textPos
and per-widget setup are still undecoded, so no title/tab implementation from
fits), value/tab interaction and exact alignment/substitution/localization.
Evidence: artifacts/analysis/ui-font-live-2026-11-01/ and UI-FONT-LIVE-2026-11-01
report.

UI-FONT-SELECTION-2026-11-01: common/font_finder.c implements firmware-derived
stable typed maximum-height selection, signed height/line-count division and
global-smallest fallback. Startup20 IDs/heights verified from decoded theme.
Host full249 plus two font groups, focused sanitizers, ARM/qemu and native TV
tests pass. build-tv-v3/font-selection binaries37748/b4afdf02bc01759f17107257dd5c5204
and24240/c476f17d4f3d747e4ec4b429f55b16ff. Same stock boot/live1785/zombie1967,
access/privacy, all staging removed. No device/display operation. Widget text
style/layout/render integration remains open; see UI-FONT-SELECTION report.

UI-FONTS-2026-11-01: bounded EF41 grayscale bitmap reader and packed UTF8
lookup implemented; all38 live/offline font records pass host, ASan/UBSan,
ARM-qemu and TV checks. Full host suite exits0. UI text rendering/font selection
remains unimplemented; browser/FreeType native-row claim corrected. Native test
31640 bytes/MD5 1867d20017ecdc3e9c633afe9c7ba798, GLIBC<=2.7, isolated
build-tv-v3/font-bitmap. Same stock boot71f7eb63-727f-4b9a-a9c7-2b04dc3f9197,
live1785/zombie1967/access/privacy; no devices opened or drawing. Temporary
staging removed and independently checked. See UI-FONTS report/raw analysis.

Vendor UI is running on 192.168.178.87 / 70:54:b4:fe:70:c6. Following physical
USB recovery, fresh SSH key login and root telnet worked; Ethernet, routes,
hosts block, Samba OUTPUT REJECT and privacy/internet/WoL values were checked.
[Stability evidence](artifacts/reports/STABILITY-2026-10-31.md).

- Review's later view-only sample: boot71f7eb63-727f-4b9a-a9c7-2b04dc3f9197,
  uptime6min, stock Aurora PID1785 and zombie1967. The boot changed before our
  query; its cause was not established. Installed core/hook/hosts hashes match
  the values below; SSH22/telnet2323, Samba REJECT and safety markers remain.
  No restart or TV write was performed by the review. Raw review-tv-state.txt
  is in artifacts/analysis/cec-ownership-2026-11-01.
- Boot ID ebb0aaaa-72a2-4410-9f8d-95b9249f8a90 was the earlier CEC-session
  id. A later same-day view-only read did not recheck that id. SSH and ping
  answered, uptime was 14h48, and load was about 15 from the usual uninterruptible
  driver threads. No process was named aurora. dmesg showed `[COREDUMP] SIGNR:6`,
  then `kcec: SW RX data full`. `sdb` was attached. `run.sh` was in `do_wait`.
  Vendor partitions stayed mounted. Nothing was restarted. The earlier PID 1737
  claim is superseded.
- /conf/oa_safe and /conf/coredumpnoreset present; /conf/oa_boot absent.
  Native and web launcher boot are disabled. No native test/helper was left running.
- Installed core is ABI 1, MD5 a898384df076572cf377749f25427689.
- Hook MD5 0b1cd32a9de2b0251f6252e6603db8b7; keepalive
  4ebd0f9d7ee9f470afde8b0f2807522b. One keeper repairs SSH/telnet permissions/
  listeners, hosts/Samba protection, privacy/internet/WoL and Ethernet/DHCP.
- Privacy: internet=1, ads/personalised/marketing/third-party/ACR=0,
  DNT=1, logging=0, wake-on=1. Internet=0 disables networking on this firmware.
- SSH 22 is key authenticated; telnet 2323 is unauthenticated root fallback.
  Standby suspends services; historical quick-standby WoL works. Deep standby
  and guaranteed always-on remote access have not been proved.

The tested recovery image is 994da7ff76a0b2fbafb8f6fa0c682627, with script
de1591298d633cf6422a1ade4e8835a9 (584 bytes). Loose payload and
recovery-stability copies match. Raw mtd13 is older; identities are in
[artifacts/README.md](artifacts/README.md). Do not rebuild/replace these during
ordinary development.

Outage lesson: an stdin upload in a backgrounded AND-list likely truncated the
hook. Separate upload, size/hash verification and subsequent actions. The exact
older USB script worked; the earlier failed recovery attempts do not prove a
syntax defect.

## Development build and evidence

SKIN-SELECTION-2026-11-01: host socket/stdin `skin NAME`/`skin` and startup
ui.skin policy now select modules and fall back to vendor on missing/start/
enter/first-frame failure, after safe failed-candidate cleanup (including NULL-
returning failed init). ui.skin v1 status is separate; drawing/registration stays
ui.engine v2. Runtime override is not persisted. Host249/focused ASan/UBSan/
Unix socket/native contracts pass. Real GPU PID8795 switches Omarchy/vendor,
recovers missing skin, verifies alpha and restores full backing hash
41735daa69dc137743b59efe12db4a19/pan0,1080. Same boot/PID1785/protections/access,
staging removed. Native build-tv-v3/skin-selection, exact final-tested.md5 and
stage.md5 in analysis identify artifacts. Production16/installed ABI1 unchanged.
Real OmarchyTV/content/exact visual/cold parity and crash recovery remain open.

UI-DIAG-2026-11-05: added the reloadable `ui_diag` skin over ui.engine. It
probes 12 project services (engine/display/settings/launcher/service/EPG/
tuner/PVR/curve/input/portal/lua), paints green/red rows with details where
exposed, supports Up/Down and Select refresh, repaints on module changes, and
loads optional EF41 text with bar fallback. Recorder test covers rows,
selection, reload and teardown; skin_socket switches omarchy→diag→vendor over
the real socket. ARM module builds. Fixed probe list, recorder-only; no
TV/HAL/cold acceptance.

FULL-STACK-REHEARSAL-2026-11-05: `tests/full_stack_ipc.cjs` exercises the
deferred TV takeover sequence offline with the same module order
(plat/nav_display/settings/service_db/image_decode/ir/ui_engine/ui_vendor),
the firmware-dump DB and workbench UI. It verifies portal state, `input:v1`,
key 22/21, `reload ir`, `reload ui_vendor`, reverse stop/unload and clean exit
over the real socket. `make -j24 check-full-stack-ipc` passes. Recorder
display/host plat and injected keys only; no UART/BLAST/fb1/HAL/TV.

UI-ENGINE-REVIEW-2026-11-01 supersedes the split's v1 dispatch contract below.
ui.engine v2 uses skin-owned trampolines and a bounded event queue; legacy
register_skin fails ENOTSUP. Forced unload/rebind, both skins' re-registration,
async/alpha companion return, failed receipts/readiness, timer failures, assets
and identity reset are covered. Host242 checks/focused ASan/UBSan/native skin
contracts pass. Actual GPU PID4365 passes vendor-instant Select,11 rail revisions,
reload/module cycle/BGRA24,23,22,153/full restoration. Backing MD5 remains
41735daa69dc137743b59efe12db4a19, pan0,1080, same boot/PID1785/access/privacy.
Staging/backups/helpers removed. Native build-tv-v3/ui-engine-review and report
identify final binaries; production16/installed ABI1 unchanged. Initial retained-
transform timeout was fully restored and corrected. Full content/visual parity
and automatic fallback remain open.

UI-TRANSPARENCY-2026-11-01: firmware rectangle reader + ARM fill/opacity
conversion recover portal RGBA36,38,40,153. Both display backends now publish
display.alpha v1; canvas source-over and CPU identity premultiplication preserve
alpha, ui_vendor owns companion hold. Host227 checks/focused sanitizer pass; real
GPU readback BGRA24,23,22,153, dialog/reload/module cycle and complete restore
pass. Independent real-video appearance and exact animation sequence/cadence
remain open (owner requests explicit audit). Native build-tv-v3/ui-alpha:
scene_display59752bytes/5d6a1d411c37b1769b2098c348bcd9c6, UI90184/
42aa9ed02e8cdeceff9fee818569b4cd(max2.4), probe500996/
6acfb7f39389f2fd5f91958df1b554ab(max2.17). Same stock boot/PID1785,
full framebuffer41735daa69dc137743b59efe12db4a19/pan0,0/access/privacy; staging
removed. Installed assets/core and matching production16-module stage unchanged.

RAIL-ASSETS-2026-11-01: verified eleven vendor APNG frames exported to ignored
artifacts/workbench/rail-ui-20261101 with provenance/hashes. Full-bundle regression
exposed MAX_ICONS24 truncating the loop to nine frames; capacity now29 includes
the maximum12 cards. Focused strict/sanitizer and full host226 checks pass.
Real TV private bundle, GPU dialog completion, UI reload and module suspend/
resume pass; seven image revisions observed in nominal660ms do not establish
visible frame order/30ms cadence. Full backing hash41735daa69dc137743b59efe12db4a19,
pan0,0 and same boot/PID1785/access/privacy/protections verified afterward.
Staging/backups/readiness/helpers removed; installed assets unchanged. Native
build-tv-v3/rail-assets: UI89704bytes/7f0106c721fcb478266f4166127081cb(max2.4),
diagnostic501052bytes/1d6120b69608b09e554b2313ddc87904(max2.17).
Production16-module stage unchanged. RAIL-ASSETS report distinguishes the
initial pre-fix run/manifest from the final tested DSO.

UI-ASYNC-2026-11-01: ui_vendor consumes display.async receipts, acknowledges only
actual success, owns its sampler/holds and caches transform-only dialog progress.
Four strict host/sanitizer/TV groups, full host226 checks pass. Actual TV portal
with installed assets, Down/Select/Exit, completed dialog, UI reload and host-only
module suspend/resume pass. Full snapshot/region/MAU/pan restored; independent
hash41735daa69dc137743b59efe12db4a19/pan0,0 unchanged. Same boot/PID1785,
hook/hosts/access/privacy/safety markers. All staging/backups/readiness/helpers
removed. Installed assets lack rail_hl01..11; no rail animation acceptance here.
Native build-tv-v3/ui-async: UI DSO89728bytes/0e29cd402c4aa9cacf678aaa85ea8522
(maxGLIBC2.4), final unit463032bytes/ffca0080be7e9a324fe09197774859cb and
tested diagnostic499600bytes/6da1edfe2327da62cb38988c34091eca (max2.17).
The old3-group unit identity is historical; final-tested.md5 owns current unit.
Source18 modules, matching production16 unchanged. Remaining visual/asset/input,
full feature parity and cold/TV standby acceptance remain open.

SCENE-DISPLAY-2026-11-01: optional scene_display canvas/coalescer publishes
display.async receipts; legacy present rejects ENOTSUP. Four strict host/
sanitizer/TV groups, full host222 checks pass. Real101-request burst retains
the final identity receipt; full diagnostic observes412 GPU completions, host
drain/unload and full snapshot/pan/MAU/region restoration. Independent backing
hash41735daa69dc137743b59efe12db4a19/pan0,0 unchanged. Same boot/PID1785,
hook/hosts/access/privacy/safety markers; staging/backup/helpers removed. Native
build-tv-v3/scene-display: DSO53236bytes/9293d421420b1ad0d7b03e41f3a57f1a
(maxGLIBC2.4), unit469528bytes/7f6f98030dcd8f40631713f2e369435a and
diagnostic487196bytes/a62146c477759bfb3d3e3d94d2dd055e (max2.17). Source18
modules, matching production16 unchanged. Subsequent UI-ASYNC above integrates
ui_vendor/readiness; full visual/cold acceptance remains open.

GRAPHICS-MODULE-2026-11-01: mod_graphics/display.gpu v1 adds owned watch/timer,
nonblocking quiescence, public host-id tickets and suspend/resume/holds. Four
strict host/sanitizer/TV groups pass; full host218 checks. Actual service
completes410 GPU frames, then the real host reactor retries cleanup until DSO
unload and full framebuffer/region/MAU/pan restoration. Native isolated artifacts
under build-tv-v3/graphics-module: DSO69900bytes/2afefd7ffaedc6bff9e411561e05ddc0
(maxGLIBC2.15), lifecycle478980bytes/f3ff7b116074fe7cee3f7440cb2fc065 and
diagnostic483724bytes/3e091ecdf8ef747c6c949d70b24d6415 (max2.17). Same stock
boot/PID1785, full hash41735daa69dc137743b59efe12db4a19/pan0,0, hook/hosts,
access/privacy/safety markers. Live Mali hash matches offline source. Staging/
backup/FIFOs/helpers removed. Source now17 modules; production stage remains16,
not rebuilt/deployed. Next: GPU display consumer/coalescing/ui_vendor/readiness.
Abnormal child exit latches unproven cleanup; automatic native recovery is open.

SCENE-CLIENT-2026-11-01: lower nonblocking parent (submit/pump/take/shutdown,
WNOHANG reap) passes five strict host/sanitizer/TV groups and410 actual GPU
frames through the diagnostic adapter. Blocked finish/close retains the child;
shutdown never waits/signals, canceled results stay collectable. Full host214
checks pass. Isolated build-tv-v3/scene-client: unit90108bytes/
4068c3b34d51bb38e0b340fdeb3a2762 (maxGLIBC2.15), diagnostic91068bytes/
df6428c2f968b617121474b15fc933c7 (max2.17); helper/renderer hashes unchanged
from SCENE-HELPER. Child exit0, full snapshot/pan/MAU/region restored; independent
hash41735daa69dc137743b59efe12db4a19/pan0,0 unchanged. Same boot/PID1785,
hook/hosts hashes/access/privacy/safety markers. Staging/backup/FIFOs/helpers
removed. Production stage unchanged. Next: host service/watch/reap timer,
coalescing, completion-driven readiness and UI/module lifecycle integration.

SCENE-HELPER-2026-11-01: separate EGL-free bootstrap plus late-loaded renderer
passes two process fixture groups on strict host/sanitizers/TV and410 actual GPU
frame requests on the TV. Constructor fd survives inherited-fd cleanup; child
drains/reaps before full snapshot/pan/MAU/region restoration. Independent full
hash41735daa69dc137743b59efe12db4a19 and pan0,0 unchanged. Same boot/PID1785,
installed hook/hosts/access/privacy/safety markers; staging/backup/helpers removed.
Full host209 checks pass. Isolated binaries under build-tv-v3/scene-helper:
bootstrap57304bytes/596643ed63c76231e6a7e31fd22d7efd, renderer68064bytes/
f4196fa2413cbf60efdfb136d8b56e4b, diagnostic74588bytes/
d875eff769e4b421dd6e6d4d70bf14fb; maxGLIBC2.4/2.4/2.17 respectively. No
production stage refresh. Next is nonblocking parent provider/completion/readiness
and module lifecycle; the diagnostic client blocks and must stay out of the host.

SCENE-BROKER-2026-11-01 adds the lower immutable-image IPC and blocking owner
server. Four injected-renderer groups pass strict host, ASan/UBSan, ARM/qemu and
actual TV; complete host suite207 checks pass. Native unit87760bytes/
ba89e0afce422f03e8254ae1b0c307cc, maxGLIBC2.4,
preserved under build-tv-v3/scene-broker. Target mmap_region rejects read-only
MAP_SHARED on sealed files; instruction-backed MAP_PRIVATE correction passes
with all seals retained. No EGL/hardware calls in this test. Staging removed;
same boot/PID1785, full framebuffer hash41735daa69dc137743b59efe12db4a19,
pan0,0, installed hook/hosts hashes, access/privacy and safety markers confirmed.
Production stage unchanged. The later SCENE-HELPER closes executable integration;
host service remains open. Mali must load after inherited-fd sanitation. See report for the
initial timeout and emulator-only ancillary truncation discrepancy.

EGL-WINDOW-2026-11-01: direct GPU display diagnostic passed, owner independently
confirmed upright/full-screen/smooth effects. Eight types each51 presents in
about1000.4ms at50Hz pacing. Full16588800-byte snapshot, MAU0, region and pan0
restored; full backing MD5before/after41735daa69dc137743b59efe12db4a19. Stock
boot71f7eb63-727f-4b9a-a9c7-2b04dc3f9197/PID1785 and protection/access hashes
remain; staging/backup/helpers removed. No production module integration or
stage refresh. Current native binaries under build-tv-v3/egl-window:
egl-window-probe88780bytes/5a66a935317e0623660151ffac96a926 and regression
egl-scene-probe74504bytes/aed778d42cc3aa4e3ff8ddc995b9767c, maxGLIBC2.17.
The regression also verifies cached textures, bounds, thread ownership and
pbuffer reopen. Next: nonblocking owning helper/service/completion/readiness
and module lifecycle integration. Synchronous EGL cannot run in quiesce.

SCENE-WARP-TV-2026-11-01: the display v2 software scene warp was exercised on
real fb1 with tools/display/scene-probe.c (ARM, staged /tmp, SHA-256 checked,
vendor Aurora left running). All eight types presented at p=0..1; the identity
endpoint readback matched BGRA (80,0,0,255) for every type; the probe restored
all 16,588,800 bytes with snapshot_match=1 and original yoffset 0. Per-present
timings: types 0/2/3/4/5/6 87-117 ms; type 1 keystone 483 ms; type 7 427 ms;
type 8 493 ms. Vendor PIDs 1967/1785 unchanged, staging removed, no helper left.
Readback is not scanout proof and these software timings are far below smooth
30/60 fps; the EGL path remains the parity target.

PANEL-OBSERVATION-2026-11-01: the owner watched the real-GPU UI on the panel for
two runs (~20 s). The rail highlight played once, but appeared to restart before
completing because the probe's 2000 ms rail window ends with a focus-changing
Down key that resets the sequence; the hold/observation window must extend past
the last frame before any key. The dialog transition visibly moved DOWN, not up:
we apply only the recovered full-screen type-4 shift (negative clip y) to the
whole scene, while the vendor's dialog has its own named-rect animation
(SVGDialog::drawAnimatedRectangles 0x10c5161 looks up the animation record's
rectangle in the dialog description and draws it). The full-screen surface and
the dialog therefore move separately; our single whole-scene shift sends the
dialog the wrong way. Next: recover the dialog's named animation rect/motion
(record name at +0xc, rectangle lookup at this+0xdc) and draw the dialog upward
over the type-4 background shift, then re-observe on the panel.

DIALOG-MOTION-AUDIT-2026-11-01 (partial): DialogLauncher.svg (resource 129,
span 57345..57634) contains the element `animation_slide_up_fade_in` followed by
four signed-16 values -109, 1096, 100, 100. SVGDialog::drawAnimatedRectangles
(0x10c5161) iterates the AnimationContainer at this+0xe8, reads the record name
at +0xc, builds a UString, calls an unnamed helper at 0xc86b4c and then 0xc8724c
with operands (1, len-1) before RectangleContainer::getRectangle at this+0xdc,
and draws the resulting rect through the facade. The exact meaning of the
substring step (the helper is not exported) and whether the four values are a
from/to pair or a rect is not resolved. Do not implement a dialog offset until
those are decoded; the whole-scene type-4 shift remains the only implemented
motion and is the observed wrong-direction defect.

DIALOG-HELPERS-2026-11-01: the two helpers are identified by their call-site
labels: 0xc86b4c = UString::length() and 0xc8724c = UString::getSubstring(uint,
uint). drawAnimatedRectangles calls getSubstring(name, 1, len-1), i.e. drops the
record name's first character before RectangleContainer::getRectangle. If the
record name carries a leading type marker, the looked-up name is exactly the
pack element "animation_slide_up_fade_in" (values -109,1096,100,100); that is
consistent with the name existing in DialogLauncher/MainMenu3/4/Tall, but the
record-name prefix and the four values' semantics (rect vs from/to) are still
unproven. Consequence: no dialog offset has been implemented; verify the
hypothesis against the AnimationContainer record construction or a live A/B
before changing the motion.

DIALOG-DIRECTION-2026-11-01: the firmware pipeline does not invert the type-4
motion. The vendor vertex shader is exactly `gl_Position = in_Position;
ex_Texture = in_Texture;` (source at 0x13f8b28..0x13f8bbc), the fragment shader
only multiplies alpha, and onRenderCompleted draws the same four-vertex quad with
UVs (0,0)(1,0)(1,1)(0,1). Our scene_gles applies the same oa_fs_apply type-4
rule (y -= (1-p)/6) and only inverts the texture v to compensate for top-down CPU
rows; that does not change the motion direction. With clip +y at the top (the UI
renders upright), p=0 is 1/6 lower and settles upward. The owner still reports
the dialog moving down, so the remaining difference is in what content is
transformed or when it is presented (single-surface screen swap / async frame
coalescing), not the recovered arithmetic. Resolve with frame-level panel
evidence (camera capture or a step-hold) before changing the transform sign;
do not invert the recovered vendor rule.

DIALOG-DIRECTION-MEASURED-2026-11-01: the GPU window path was measured on real
fb1 at held endpoints with a new probe diagnostic (first non-black row):
identity top=0, type-4 p=0.5 top=45, p=1 top=0. That is exactly the recovered
rule (dy = -(1-0.5)/6 clip = 1080/24 = 45 px): the surface starts lower and
slides up, and p=0 is fully transparent because the shader multiplies alpha by
progress, so an endpoint readback at 0 shows black. The transform arithmetic and
the GPU orientation are therefore correct; the owner's panel report of a
downward dialog is not the transform. Remaining suspects: the single-surface
screen swap at completion, or the owner observing the close/instant switch.
Resolve with a UI step-hold that pauses the dialog content at p=0.5 and p=1 for
direct viewing; do not invert the rule.

DIALOG-MOTION-FINAL-2026-11-01: firmware settles the question. The only caller of
AnimationContainer::addAnimation is AnimationHandler::handleAnimationElement
(0x00ef8fb8, call at 0x00ef90f2), and DialogLauncher/MainMenu resources contain
zero animation elements (named-animations.tsv has no rows for 129/136/139). There
is therefore no separate dialog named-rect motion to recover: the entire
transition is the full-screen type-4 rule (dy = -(1-p)/6 clip = 45 px at p=0.5
for 1080), the recovered 1000 ms controller, the cubic min(1,1+(p-1)^3) easing
and the alpha = progress fade. Our implementation applies exactly that to the
dialog content, and the real-fb1 measurement (identity=0, p0.5=45, p1=0) matches.
Do not add a guessed dialog offset or invert the rule; the residual panel
appearance is a presentation/hold question, not firmware timing.

SELECT-PATH-2026-11-01: firmware shows the launcher has no Select transition.
MainLauncherMenuDialog::onSelectPress (0xe48405) only calls
focusLauncher(false), and focusLauncher (0xe4831c) does index/logging/menu-active
bookkeeping with no animation controller or SVGDialog start. Our previous
type-4 dialog animation on Select was an invention and caused the visible
wrong-direction artifact. mod_ui_vendor now switches instantly by default; the
type-4 path is lab-only behind ui.launch_anim=1 (ui_nav and ui_async enable it to
keep animation coverage). Host make check 227 ok.

SUBL AUNCHER-ITEM-2026-11-01: sublauncheritemFA.svg (resource 552, span
232881..233354) recovers the vendor sub-launcher item: background (-2,0,1920,1080);
gRowM/mRowM (121,251,240,140); textPos (79,374,323,39); glyph (121,253,240,138);
scalerect (121,251,240,140). Its animation records are 300 ms linear:
#scalerect scale 1,1 -> 1.35,1.35; #glyph y 0 -> -24; #glyph x 0 -> -42 (the
-fvc variant 556 has the same three records). This is the next screen's tile
geometry and focus animation. Do not implement the card focus animation yet:
the scalerect's transform anchor/origin and the DialogSubLauncher (189) item
grid positions are not decoded, and our current card row is an invented layout.
Next: decode DialogSubLauncher 189 (item positions/count) and the animation
element's transform origin, then build the sub-launcher screen against them.

SUBL AUNCHER-LAYOUT-2026-11-01: the list/grid placement math is recovered.
FullScreenGrid::getFocusedButtonPosition (0xd206d0) tail-calls
SVGGrid::getButtonPosition (0x10ca8ac), which computes:
  x = column * this[+0x1e8] + this[+0x1fc]
  y = row    * this[+0x1e4] + this[+0x1f4]
  rect = (x, y, x + this[+0x200], y + this[+0x1ec])
The SVGGrid constructor (0x10cc605) zeroes +0x1d8..+0x200, so the six layout
members are filled later (create 0x10cacb9 / setWindowRect 0x10cacf1 or the
description lookup). Next decode where those stores happen and with which named
description rects, plus the #scalerect transform origin; then the sub-launcher
screen can be built without guessing.

SUBL AUNCHER-LAYOUT-2-2026-11-01: the six SVGGrid members are not set by
create/setWindowRect directly. setWindowRect (0x10cacf0) calls 0x10cabc8, which
calls SVGGrid::renderBackground (0x10c9ed0) among three others; renderBackground
computes the layout from the grid's area and margins using a division helper
(0x1285478) and reads/writes +0x1d8..+0x200: e.g. at 0x10ca194..0x10ca1dc it
derives +0x1dc/+0x1e8 from the area span minus +0x1f4/+0x1f8 and +0x1fc/+0x200,
and +0x1ec/+0x1fc from the other axis. The item-count members +0x1e4/+0x1e0 gate
the computation. Still undecoded: which description rects supply the margins and
the exact division constants, and the #scalerect transform origin. No screen code
was written; the next decode is renderBackground's inputs.

RAIL-CADENCE-TV-2026-11-01: real GPU UI run on the set with the preserved rail
stage refreshed to the current modules, our 10 ms-poll ui_vendor and the probe's
UI/rail sampling. Completion-paced advance is now implemented: the rail tick
waits for the async present serial to complete before advancing, so no frame is
coalesced away. Result: 11 image revisions over the 2000 ms measurement window
(the earlier 660 ms window under-counted because the full-frame async path
completes ~100 ms/frame), backdrop raw BGRA 24,23,22,153 matching the expected
premultiplied vendor colour, dialog type-4 completion, reload and host
suspend/resume passed, and the 16,588,800-byte snapshot restored
(snapshot_match=1, region_match=1); vendor PIDs 1967/1785 unchanged.
A first run with the stage's older modules showed BGRA 13,14,14,255: the
predates-alpha scene_display made ui_vendor fall back to the opaque clear. Reusing a
preserved stage requires refreshing every module, not just ui_vendor. Frame order and
scanout remain unproven.

EGL-SCENE-2026-11-01 adds common/scene_gles.c and opt-in context/scene probes.
The actual TV Mali-G51 passed offscreen pixel/orientation/fade/triangle and
close/reopen checks; no native window or fbdev writes. Scene helper70384bytes/
98e60a726b5169bf77614fd504ca17f1 (maxGLIBC2.17), context helper23032bytes/
b0f82f027ad28d251a5ac4ea95ff7609. The context helper is preserved there; the
70384byte scene helper is historical/source8a535b6 and that build path was rebuilt.
Five1080p uploads/renders/readbacks take301..374ms. EGL-WINDOW subsequently
validates visible native presentation; production service integration remains open.
Final TV read retains the same boot/PID1785/access/privacy/hashes and pan0,0;
sampled16580608-byte framebuffer prefix hash unchanged (last8192 backing bytes
not sampled). Staging/helpers removed. Target Mali source MD5d1aa5c1679a9467ec51865d4f2120112
matches TV. New Ghidra project is partially analyzed; see report/tool limits.

UI-SCENE-REVIEW-2026-11-01 corrects fan-triangle UV interpolation, GL_LINEAR
sampling and progress-alpha fade/premultiplied BGRA from fresh firmware reads.
Dialog progress now requests frames; provider aliases/interruption/failed-resume
cleanup are covered. Full strict host203 ok, focused ASan/UBSan and ARM/qemu
display regressions pass. Real-fb1 tests twice drew all types and restored
16588800 bytes and original yoffset0 (snapshot_match1), without stopping stock
Aurora or running HAL init. Final probe101324bytes, MD547dcd8ca304e67f42eed48c3a3172b33,
maxGLIBC2.17, under build-tv-v3/review-scene; full production stage unchanged.
Final live reads retain boot71f7eb63-727f-4b9a-a9c7-2b04dc3f9197, PID1785,
installed hashes, listeners and privacy/safety markers. Staging/helper removed.
Five-present default y-slide batch improved4499.56->399.68ms; general transforms
remain slow. This does not close smooth animation, independent scanout/startup,
cold/resume or visual frame-sequence acceptance. See the report for exact scope.

UI-ANIM-SLIDE-2026-11-01: text-slide math implemented from instructions, not
inferred. `AnimationHelper::calculateSlidingDuration` 0xef0210 is
`1600 + trunc(distance/50)*1000` and `calculateSlidingMargin` 0xef0264 returns
0 through the 800 ms pause, then `(int)(distance*frac)` with the clamp only
above — forward ends at distance, reverse at zero; a short slide (distance < speed)
has a zero span and is immediate after the pause. Constants re-read from the
binary: pause 800.0f at 0xeefc8c, divisor 0x32 in the constructor 0xeefc54,
multiplier 1000.0f at 0xef0260. Added `oa_anim_slide_duration`/
`oa_anim_slide_margin` (common/ui_anim.c) and published them through `ui.anim`
v2. Exact vectors in tests/ui_anim_review.c pass on host (make check exit 0,
195 ok), ASan/UBSan and ARM/qemu against the TV libc. No TV access, no drawing,
no deployment; installed ABI 1, recovery images and hook/keeper hashes unchanged.
The report's "returns to zero" sentence was corrected at source and in FINDINGS.
Caller wiring is now in mod_ui_vendor as well: `SVGTextBox::isTextSlidingNeeded`
@0x10c76b0 sets the distance to text_width − box_width, the framework samples at
10 ms, and `SVGTextBox::onAnimationProgress` @0x10c8e48 arms a single 2000 ms
timer (progress > 0.99, constant at 0x10c8ee8) instead of a repeating one. The
module starts a pass when the loaded title exceeds `ui.slide_box` (default off),
offsets the title blit by 29 − margin, and re-arms after the 2000 ms rest.
tests/ui_slide drives two full passes through the real DSO with a settable
ui.clock and observes the clipped source column; it also covers the repeat armed
at progress 0.99, animation disabled, suspend/resume and stop/start. This is
caller behaviour verified offline, not a live on-TV visual observation.

REVIEW-FIXES-2026-11-01 (GPT-6.1 Sol review): fixed before accepting the
milestone. The slide now uses `oa_ui_time_elapsed` (90,000,000 ms period) instead
of raw subtraction; start/repeat are gated on `ui.anim` enablement; the title is
clipped to `ui.slide_box` via a reusable crop buffer (the old code blitted the
whole label); the repeat is armed at progress > 0.99 while the sampler still
runs; the sampler/repeat are deleted on suspend/stop and the slide state is
cleared (the old code could dereference a released display or suppress the next
repeat); allocation failures are logged; `oa_anim_slide_margin` clamps the
float-to-int cast; the wobble uses the double precision π from 0xb32aa8; and
`mod_ui_vendor`/`mod_ui_anim` link `-lm` (verified DT_NEEDED) because `sinf` was
undefined. The module now calls the v2 provider for duration/margin instead of
carrying a copy. Host, ASan/UBSan and ARM/qemu rerun after these fixes.
Initial limits, subsequently fixed by PROVIDER-REBIND and UI-SCENE-REVIEW:
late ui.anim/ui.clock discovery and stale pointers after forced provider reload.
Ordinary reload while held remains blocked by the host.

LIVE-SLIDE-PROBE-2026-11-01: the slide was exercised on the TV with real timers
and no display hardware: tests/mod_slide_probe.c published a recording display
plus a CLOCK_MONOTONIC-backed ui.clock, the real mod_ui_anim/mod_ui_vendor ran from
/tmp with ui.anim_enable=1 (default-off bootstrap lever), size/SHA-256 checked
and staging removed afterwards. 914 samples at a mean 10.08 ms cadence; first
nonzero margin at +822 ms, final 163 at +3808 ms, repeat restart at +6557 ms
(= 4554 + 2000, the 0.99 threshold), clean exit. Vendor PIDs 1967/1785 unchanged
and no helper left. This is not visual scanout evidence; fb1, keys, settings and
vendor modules were not touched.

RAIL-HIGHLIGHT-2026-11-01: `MainLauncherMenuDialog::init` calls
`SVGButton::setMainlauncherHighlightId` five times (0xe4981a/0xe498ec/0xe499e8/
0xe49ac6/0xe49b98), once per category. The setter stores the resource id at
+0x96c (0x10aeee5); `SVGButton::renderForeground` (0x10af894) creates an
SVGImage from it at `RectangleContainer::getRectangle("mainlauncher_highlight")`.
Resource 579 (myMenuLauncheritemFA.svg) contains that named rect, so the rail
buttons use the category resources, not launcheritemFA/FI (536/537). Resource
579's local signed-16 rects: glyph (119,240,150,150), mainlauncher_highlight
(119,212,199,210), background (-2,0,1920,1080). The highlight resource
`mainlauncher_item_highlight_animated.png` is an 11-frame, 30 ms APNG of an
orange bar at the image's left edge growing to full height; all 11 fcTL entries
use dispose_op=0 and blend_op=0 (full-canvas SOURCE replacement), so no frame
compositing is required. The APNG num_plays
field is metadata: PngImageDecoderImpl::decodeNextFrame (0xb30654) increments the
frame index and only decodes while index < count, with no rearm at the end, so
the last frame is held. The 0.3 s 536/537 records are launcher tiles, not the
rail.

Placement recovered: init creates five SVGButtons named HOME/VIVA/SETTINGS/
APPLICATIONS/SOURCES; updateCategoryButtonRects looks up description names
`button1`..`buttonN`; setMenuItemPositions walks the rect vector cyclically with
the type array at +0x39b4; setMenuItemPosition calls SVGButton::setWindowRect
(vtable slot 0x30 = 0x10ade19). DialogMainMenu.svg (136) defines button windows
(6,211/330/460/600/719,160,160). The capture shows the focused 150x150 tile at
(11,450) and the bar at x 6..10, y 458..591 (mid-growth), so the 210x210 image
is drawn at (focused_x-5, focused_y+10). Implemented in mod_ui_vendor: rail_hl01..11
OAI1 frames from the vendor APNG, a 10 ms decoder poll that advances a frame once
now-last >= the 30 ms fcTL delay (numerator used as ms; last stamped at decode)
while the portal shows (the last frame is held, no wrap), playhead reset on
focus change, scaled into the button window. tests/ui_rail_hl asserts frame
order, the poll/delay gate, the one-shot stop and the window; host make check
227 ok, focused ASan/UBSan pass.
Live probe on the set (fake display, no fb1/keys): 166 blits, mean gap 29.98 ms,
window x=6 y=461, clean exit; staging removed, vendor PIDs unchanged. Visible
panel appearance is still unverified.

PROVIDER-REBIND-2026-11-01: mod_ui_vendor now reacts to `module/changed` and
`service/removed`. Events only schedule a 0 ms rebind timer (event dispatch runs
with the subscriber as cur_module, so holds and timers belong to ui_vendor);
`service/removed` nulls the cached display/ui.anim/ui.clock pointers before they
dangle. The rebind reacquires missing services, restarts or holds the slide as
enablement allows, and ignores ui_vendor's own lifecycle events. Suspend defers
rebinding: events mark it pending and resume performs it, so no display hold is
taken while suspended. tests/ui_rebind covers late ui.clock/ui.anim publication,
the disabled gate, forced unload of ui_anim, and provider return. Host make
check 197 ok and ASan/UBSan 197 ok; the ARM/qemu rebind run passes; TV rerun
pending.

FULLSCREEN-ANIM-2026-11-01: the full-screen progress path is recovered.
`SVGDialog::startAnimation` @0x10c5009 returns for mode 0x38 and otherwise maps
modes 0x39..0x40 through the byte table at 0x153b80c (01..08) to HAL types 1..8,
starting a 1000 ms controller (0x447a0000 at 0x10c5094) when the HAL supports the
animation, an app exists and `UIApp::modalTargetsDepth() == 0`.
`SVGDialog::onAnimationProgress` @0x10c4dac feeds `min(1,1+(p-1)^3)` to
`UIFramework::setFullScreenAnimationProgress`, and `SVGDialog::destroy`
@0x10c4e10 forces 1.0 when the target is still below 1. The HAL
(`hal::OpenGLGraphicsContext`, type +0x78, progress +0x74, dirty +0xa4) clamps
and rewrites vertex positions in `iterateFullScreenAnimation` @0xb32910 with the
π/2-3/1-3/1-6 pool at 0xb32aa8. Correction 2026-11-01 from the instructions:
the surface is one 4-vertex clip-space quad built in `onRenderCompleted`
@0xb33075 (96 bytes, `GL_TRIANGLE_FAN`, positions (-1,-1)..(1,1), UV 0..1);
types 2/3 add to the x field and types 4/5 to the y field at 0xb329b6 (the
pointer+4 is bytes with a 0x18 stride), not a second vertex group. Type 1 scales
only the two right vertices, a keystone. Encoded as `oa_fs_apply` and the
scene-level `oa_fs_scene_transform` (clip-space affine, keystone flagged) with
cross-check vectors. The display now publishes v2 with
`set_scene_transform(type, progress)`: all draws go to an offscreen RGBA scene and
present() maps it through the recovered quad (corrected to triangle interpolation,
linear sampling and alpha fade by UI-SCENE-REVIEW, BGRA output);
fake-fb tests cover x-slide, scale, keystone and clearing. mod_ui_vendor is the
consumer: on dialog progress it pushes the selected type with the eased value and
clears on completion/suspend/stop. `SVGWindow::getWidgetStandardName` (0xeee798)
names the modes: 57 flip, 58 slide-right, 59 slide-left, 60 slide-up, 61
slide-down, 62 fade, 63 grow, 64 bounce; `SVGDialog::create` tries 57..64 in
order and starts the first widget present. DialogLauncher.svg (129) declares
only animation_slide_up_fade_in, so mod_ui_vendor selects type 4 by that rule;
ui.fs_type remains an explicit override. Evidence: host 200 ok, ASan/UBSan 200
ok; check-ui-nav asserts the type-4 selection. Subsequent UI-SCENE-REVIEW supplies
ARM/qemu and existing-layer real-fb1 execution. Smooth/visual independent
acceptance remains open.

RAIL-TIMING-2026-11-01: MainLauncherMenuDialog moves rail items synchronously
(setMenuItemPositions from scrollItems/updateButtonPositions/init/onExit/
preHandleKeyPressMessage; no controller call). The focus animation is per
SVGButton: drawButton starts the controller only when the window's animation is
enabled and getAnimationDuration() > 1.0 ms; getAnimationDuration
(atof(record+28) x 1000.0 double at 0x10af1f0, max over records, default 0)
supplies it. Generic launcher tiles launcheritemFA/FI (536/537) are 0.3 s
linear scale 1->1.32 with glyph x->-34, y->-37; service buttons use 1.35.
Category glyph resources 579..598 have no animation records, and whether the
rail buttons are built from 536/537 is unproven — do not copy the 300 ms onto
the rail. mainlauncher_item_highlight_animated.png is an 11-frame APNG at
30 ms/frame (330 ms); the sublauncher/launcher highlight files hold one frame.

SPEAKER-GAIN-2026-11-01 is the latest review: direct SetOPUGain operands are
0..0x8000 and bypass UI AQ/balance/ratio processing. GetOPUGain's cached100 to
0x8000 mapping makes it unsuitable for exact rollback. Lower codec/client
dispatch passes three wire and six session groups host/sanitizers/ARM-qemu/TV,
using injected I/O only; no actual gain/table/mute write occurred. Native units
37668bytes/a90d0a2c4635af1210a9ecb1467d9bf2 and
67756bytes/bcd8ad1eff1f78aaa0dbb97543e7dc2c are preserved in
speaker-wire-tested-tv.tar under analysis/cec-ownership-2026-11-01. Staging
removed; boot71f7eb63-727f-4b9a-a9c7-2b04dc3f9197, live Aurora1785,
installed hashes, listeners and privacy protections unchanged. Broker/service
remain query-only. Only ARM unit tests were rebuilt in build-tv-v3/tests;
the production16-module set below retains its previously tested identities.

MIXER-MODULE-2026-11-01: mod_audio_mixer publishes
audio.mixer v1 and the core exposes mixer-query/result/cancel. Nonblocking IPC,
owned watch/reap timer, WNOHANG teardown, cancel/drain, held-provider protection,
resume failure cleanup and stale-ticket rejection are implemented. Five DSO
groups pass host/sanitizer/ARM-qemu/TV. Real TV socket query/reload/query returned
device0 L/R32768 twice; standalone core config/start/status/quit also passed.
No HAL init, setters, drawing or stock-UI restart. Both stages were removed;
boot71f7eb63-727f-4b9a-a9c7-2b04dc3f9197, Aurora1785, installed hashes,
listeners, safety markers and Samba REJECT remain. Rooted installed core ABI1
MD5a898384df076572cf377749f25427689 stays unchanged.

Current matching build-tv-v3: core08f549d4026cfb626c1ffc93b2e02fc6, all16
modules and helper/supervisor. All16 modules passed real-TV --check from a
verified temporary stage, removed afterward. stage.md5 identifies this complete
set. Previous ABI3 corefc9.../13-module set (including old test fixtures) is
archived at artifacts/archive/build-tv-v3-before-mixer-20261101.tar; SHA256 and
all old stage.md5 entries verified. ABI1/ABI2 and recovery files preserved.
Current exact tested mixer stage/tar and matching manifest are in analysis.
Target libc spawn's return0 followed by exec-failure exit127 is firmware behavior,
not a qemu defect; the adapter handles both immediate and asynchronous failure.

AUDIO-BROKER-2026-11-01: oa-audio-broker owns its
native PID-bound query socket in a separate executable, with strict32-byte local
seqpacket IPC and no HAL initialization/setters. Real posix_spawn execution on
TV returned device0 L/R32768, then closed/reaped cleanly; unrelated inherited
fds were absent. Parent85640bytes MD5bf227ea86b93b3a8c0c0055250fe0348;
helper62176bytes MD52e2856c667df2a40d2cbb38589a6753d, preserved in analysis.
Full host suite, focused sanitizer and ARM/qemu fixtures pass. Helper needs at
most GLIBC2.4; parent2.15. Fresh read-only firmware instructions confirm the
plat prelude's mixer initializer calls the PID-binding initializer. Parent
loop/module/CLI integration was subsequently added in MIXER-MODULE. No gain/table/profile/mute write.
Staging /tmp/oa-audio-broker-20261101 removed; boot71f7eb63-727f-4b9a-a9c7-2b04dc3f9197,
Aurora1785, installed core/hook/hosts hashes, listeners and Samba block unchanged.

CEC-ASYNC-2026-11-01: the lower CEC owner now has
nonblocking ticketed acquire/send/receive/release and copied take() results.
Four injected-I/O groups pass host/sanitizer/ARM-qemu/TV, including blocked open/
receive, copied path/tables/frames and failed-close generations retaining fd.
Test86172bytes/MD5d2ca064a491065637b78f9349c56e2b0 is preserved in analysis;
/tmp/oa-cec-async-20261101 removed. Same boot/PID1785, installed hashes,
listeners and Samba block remain. No live device, STBC or bus operation occurred.
Full host suite passes. Service adapters/native ownership/cancellation remain
open; both lower owners now support nonblocking submissions and value results.

AUDIO-ASYNC-2026-11-01: the lower audio owner accepts
nonblocking ticketed open/gain/close and returns copied results with take().
Three injected-I/O groups pass host, ASan/UBSan, ARM/qemu and TV. Full host suite
passes; no real socket, amp or CEC access occurs in those tests. Verified native
test75264bytes/MD571a53754d8c48fe97cfb65580c0f8d2c is preserved in analysis;
/tmp/oa-audio-async-20261101 removed. Boot71f7eb63-727f-4b9a-a9c7-2b04dc3f9197
and Aurora1785 were unchanged, as were core/hook/hosts hashes, listeners and
Samba protection. The module bind service still rejects all arguments: native
ownership and async service/lifetime integration remain open. CEC's synchronous
receive now treats positive1 as success instead of propagating stale worker errno.

New work uses ABI 3 in build-tv-v3, not the installed ABI 1/recovery build.
Core and all modules must move together at a future authorized deployment.
Historical build-tv-v2 remains preserved. ABI 3 adds a nonblocking quiesce gate
that can refuse destructive cleanup, including force and partial-start failures.
Six device-free DSO groups passed host, ASan/UBSan, ARM/qemu and actual TV.
The earlier core 8b06fd51c9ff662f13815ef6406dc184 plus 13 modules passed
--check on the TV, exit 0; temporary /tmp/oa-quiesce-20261101 was removed.
The archived previous build-tv-v3 core fc9eb71f924dd850c7ba4f1c9b8a02cd, max GLIBC2.17,
adds shutdown retry and was not checked on the TV. Its archived stage.md5 identifies
that historical set; modules were not rebuilt for that core change.
No production module was started in that earlier preflight. Stock boot/PID, installed core/hook/hosts
hashes, listeners and Samba block were reconfirmed unchanged. Host shutdown
now retries a quiescence veto offline (SHUTDOWN-2026-11-01). Offline CEC and
audio workers pass host, ASan/UBSan, ARM/qemu and the full host suite
(OWNER-WORKER-2026-11-01). mod_cec can suspend and resume its idle worker, and
mod_audio creates the mixer owner without binding a socket. Enabled HAL suspend
still fails closed. They were not in that previous13-module stage, not deployed,
and do not open live hardware. This core is not deployed.

Subsequent WORK-REVIEW-2026-11-01 fixes are ahead of that preserved stage set.
That review's source/host build had15 modules, including ui_anim and cec; the
that milestone's matching16-module build added audio_mixer (source is now21;
see UI-THEME-PROVIDER above). Review
fixes worker state ownership, join failure retention, fully nonblocking quiesce
and pending reload retry. The loop-thread bind_session service rejects every
argument with ENOTSUP until an async interface exists. Animation timer ownership,
resume, reentrant completion and extreme-coordinate conversion were fixed.
Full host make check and focused sanitizer/ARM-qemu checks pass. Review build
directories are build-review-san and build-review-arm. No review binary was
uploaded to the TV; no production module/hardware acceptance is implied.

| implemented milestone | evidence / limit |
|---|---|
| owned worker posts, descriptor-size checks, registry fixes | host, sanitizer and ARM/qemu tests; MODULE-SAFETY report |
| state-aware reload / restore failure handling | nine host/sanitizer/ARM-qemu regression groups; suspended activation deferred; no binary rollback |
| dependency-ordered lifecycle | nine host/sanitizer/ARM-qemu groups; service snapshots survive reload; CLI propagates failures; native device ownership remains open |
| sleep-cycle engine / power service+CLI | nine engine plus seven wrapped-power host/sanitizer/ARM-qemu groups; final entry/restoration and pinned notifications implemented; hardware acceptance remains open |
| bounded control replies / Unix transport | status heap overflow fixed; full-table/tiny-buffer checks plus five backpressure/partial-write/disconnect/input/cleanup groups pass host/sanitizer/ARM-qemu; stdout console remains synchronous |
| --check loader/ABI preflight | staged core plus 11 modules passed on TV, exit 0; staging removed; RUNTIME-CHECK report |
| present always commits FBIOPAN_DISPLAY | fake-device host/sanitizer/ARM tests; not deployed or tested drawing |
| maintained six-/four-word PWM declarations | decompile + return instructions; brightness still unverified independently |
| O_RDONLY fbregion diagnostic | four GET requests tested; staged fb1 query removed after use |
| oa-supervise/heartbeat/fallback | host and ARM fake-hardware smoke tests; real native takeover unverified |
| standby firmware recheck | outer/idtv/wake-network stages traced; monitor helper is task state and UART send helpers are semaphores; POWER-STANDBY-CONTRACT; no new hardware behavior |
| ui_vendor assets/rendering | historical framebuffer comparison; not full navigation or independent display parity |
| animation firmware/extractor | UI-ANIMATIONS: 39 named descriptors; all 702 resource IDs/names CRC-verified; list/dialog controller is mod_ui_anim offline; text slide wired in mod_ui_vendor; full-screen type/progress mapping encoded in oa_fs_apply; rail timing and renderer composite remain open |
| ui_clock / ticker paired hooks | FROST_Time arithmetic and reloadable UI time implemented; seven host/sanitizer/ARM-qemu DSO groups; absolute vendor clock phase unverified; ui.anim samples this clock |
| CEC/audio foundations | spec-based frame/status/ARC and identity/name/power validators; audio scalar ABI, prelude ownership, failure/cache/handoff fixes; six wire plus five fake-HAL groups pass host/sanitizer/ARM-qemu; transport/policy integration open |
| CEC packet/transport RE | raw/VPL ABI and 16-byte storage tested in four host/sanitizer/ARM-qemu groups; VPL status/filter/close/reopen hazards recovered; live open remains open |
| native raw CEC backend | PreInit/real cdev registration recovered; explicit blocking open/send/RX/close, failed-close retention and fd-zero/reopen logic pass three injected-I/O host/sanitizer/ARM-qemu groups; module-level injectable transport (`cec_module_transport.h`) and an end-to-end host fake (`check-cec-module-fake`: auto-open, RX `50 7a a8`, TX `04 04`, close) pass; hardware acceptance and `cec.enable` remain open |
| offline CEC/audio owners | injected authority; mod_cec idle suspend/resume and mod_audio owner pass host, ASan/UBSan and ARM/qemu twice plus the full host suite; hardware_open_supported is 0; enabled HAL suspend returns failure; no live open; OWNER-WORKER |
| System Audio/ARC route | cec.audio v1 on mod_cec; injected 1.3a System Audio and 1.4 ARC; local volume/mute refused while the mode is on; 8-byte reload snapshot; host make check plus one ASan/UBSan and one ARM/qemu run; no live bus or amp write; OWNER-WORKER |
| portal navigation | mod_ir input.feed, mod_ui_vendor hit/open/home/back/source and mod_ui_anim list/dialog; 4-byte reload snapshot; host make check plus one ASan/UBSan and one ARM/qemu run; no ttyS2 or fbdev; live UART code byte unconfirmed; UI-PARITY |

The previously TV-tested preflight core MD5 was 424ef6ea213cb706acb51a7adb39f778.
The preserved historical offline ABI 2 build in build-tv-v2 has 13 modules, including ui_clock
and audio_curve. Core MD5 54a626f4c3a00b2e90490bc2626fe055;
ui_clock d9fa142605ef2a8fa75fa7f0fb1db7db;
ticker 9f1fdadf6f9ca721ed0a97f2d5da98eb. Core max GLIBC2.17.
Latest audio 4bb669961f0379575d98a5e2fcbb01eb and plat
b66b3a1eeff42ef77be782ad06674249 include the prior contract fixes and were
rebuilt after the service header addition. audio_curve a644c66e92bd6d53ef1032a990f8c4cc.
That ABI 2 full13-module set has build/host validation, not an on-TV preflight or
deployment; the separate curve/ticker real-TV runtime test is described below. Older
installed audio/panel/source have standalone unresolved V4L2 imports; the rebuilt
matching closure passes. --check proves loadability, not initialization/hardware.

Last fb1 read: MAU0 primary, PA0x35bbb000, size16588800, stride7680;
1920x1080 virtual1920x2160, offset0,1080; region
{0,0,1920,1080,0,0,3840,2160}. This does not diagnose previous invisible output.

Offline follow-up: both target NAND kernel slots confirm the GEM +0x70 size
store; fresh decompression matches reconstructed ELF segments. OSD binds that
allocation size separately from advertised dimensions. Update payload byte4
commits, byte5 requests gated vsync; 0x63 enables the region, not alpha. New raw
instruction logs and details are in OSD-BUFFER-CONTRACT. No TV access occurred.

Alpha/PM follow-up (OSD-KERNEL-INIT): normal-plane blend-enable callback does
no register write; SetPar global alpha is separate. Driver PM callbacks restore
cached registers/palettes, and PanDisplay can recover first-pan show state.
Existing fbdev is the first independent-validation candidate; cold/resume native
acceptance remains open. No new device call, deployment or TV access occurred.

## Settled decisions and next work

Owner focus is CEC/audio. Latest follow-up is CEC-OWNERSHIP-2026-11-01: PreInit
emulation and real registration are recovered, and a blocking raw backend now
exists/tested offline. Native authority/worker/reload integration and actual node/
hardware acceptance remain open. New PreInit project is durable in workbench.
November 1 follow-up: [CEC-LIVE](artifacts/reports/CEC-LIVE-2026-11-01.md).
The existing NDAL fd 83 maps to /dev/video28 (ndp-hdmi-switch); shared-owner
logical-address query returned TV address 0. Native ntkcec major 229 is registered
but has no node; a temporary node's open failed with EPERM while stock owns it.
No raw init/close, RX dequeue, authority write or takeover was attempted.
Vendor cache identifies Steam Deck at LA8 / PA1000, power On. Three standard
queries 83/46/8f to LA8 returned ioctl success AND driver acceptance. Cache
mirrored name/address/power into an unseen LA4 slot; this is not proof of a second
client or fresh replies to each query. No response payloads were captured.
2026-11-12 correction: the cache loop printed the array slot index, not a proved
wire logical address. Raw first-opener TX now shows LA8 NACK and LA4 ACK; LA4
accepted 83/46/8f but sent no reply, so its identity is still unconfirmed.
See CEC-FIRST-OPENER-2026-11-12.
Temporary files/node and probe processes are gone. Same boot/UI, Ethernet/MAC,
SSH/telnet, hosts/Samba blocks and hook/keeper hashes verified afterward.
No persistent deployment, reboot, audio write or recovery change occurred.
Audio follow-up: [AUDIO-ROUTING](artifacts/reports/AUDIO-ROUTING-2026-11-01.md).
Verified live amp descriptor has one instance at 033341c0, ESMT AD82587_D (id1),
with callbacks matching AMP_AD82587_Create. Earlier mod_audio AD82586C comment
was wrong and is corrected. AOUT output 0 owns present speakers 0,1,2,3,5;
outputs 1/2 have no handle/list. Decoder main volume, speaker EasySet gain and
amp register volume are separate layers. A new offline audio-state diagnostic
decodes the saved 612-byte cache; strict host/sanitizer/ARM outputs match.
These /proc reads preserved the same live UI/boot and made no device/audio write.
Native amp GPIO/I2C/scale/lifecycle and audible acceptance remain open.
Subsequent [AUDIO-BOARD](artifacts/reports/AUDIO-BOARD-2026-11-01.md) recovers
reset GPIO114, MCU mute GPIO208/STBC8, I2C bus3/address34 and actual register-read
ABI. A temporary ARM amp-probe read registers03..05=1b/05/05, ioctl count2/exit0;
it did not initialize/reset the chip or change gain/mute. Staging/probe removed;
same stock PID/boot, network/access and privacy/hook/keeper identities verified.
An incorrect fd-inspection cat blocked on vendor stdin; its surviving PID9821
was explicitly terminated and absence verified. Use readlink for fd targets.
Native lifecycle, volume conversion and audible acceptance remain open.
Latest [AUDIO-VOLUME](artifacts/reports/AUDIO-VOLUME-2026-11-01.md) traces UI
volume via speaker gain and101-entry AQ tables. New common/audio_curve.c decodes
normal/aggressive tables with verified low16-bit narrowing. All101 normal entries
match a202-byte live vendor table. Strict host/sanitizer/ARM-qemu and the same
test executed on the actual TV pass. Staging removed; same boot/UI, Ethernet,
SSH/telnet, hosts/Samba and hook/keeper hashes verified afterward. No gain/mute
write, module deployment or recovery change. The helper is not yet integrated
with mod_audio/HAL; routing, profile/default policy and native audio lifecycle
remain open. SetMainVolume's named wrapper only range-checks, with no device write.
Latest [AUDIO-CURVE-MODULE](artifacts/reports/AUDIO-CURVE-MODULE-2026-11-01.md):
audio_curve now publishes audio.curve v1 with caller-owned table copies and
bounded lookup. AQ path/profile are explicit; no guessed fallback. Six real-DSO
lifecycle/CLI/hold/collision/file/FIFO/suspended-reload groups pass host,
sanitizer, ARM/qemu and on the TV. Full host suite passes. Three temporary staged
test/module files and fixtures removed; stock boot/UI/access/privacy/hook/keeper
unchanged. This data provider is not yet connected to mod_audio gain application.
AUDIO-CURVE-IPC-2026-11-05 adds read-only `audio-curve <volume>` and
`audio-curve-dump` control queries over the real socket: curve values 110/200,
reload 210 and the 101-entry dump; focused decoder/module/fixture-IPC tests
pass. Still data-only: no speaker gain, ALSA/amp write, mute/routing/balance,
profile/default fallback or audible acceptance.
AUDIO-SPEAKER-MAP-2026-11-05 adds the pure
`PLAT_VAUD_SetSpeakerVolumeBalance` mapping (level clamp100, balance clamp
±50, HAL balance balance+50, equal left/right) and a read-only
`audio-speaker <level> <balance>` query. Unit and real-socket assertions pass;
the ARM core links. No speaker-id validation, HAL/ALSA/amp write, cached-volume
short-circuit, mute/routing or audible acceptance.
Latest [AUDIO-GAIN-TRANSPORT](artifacts/reports/AUDIO-GAIN-TRANSPORT-2026-11-01.md)
finds that message-backed Hal_Audio_Ctrl0 can hide sendmsg failure, while the
speaker ALSA setter updates a request cache and ignores lower failure results.
Getter returns that cache; no audible acceptance follows. A new read-only
mixer-probe passed on TV with ALSA_CONFIG_PATH=/vendor/etc/alsa.conf, count 1,
range0..100, value0. Default fresh-SSH configuration first failed; vendor/run.sh
supplies this variable for the stock runtime. Helper removed and boot/UI/access/
privacy/hook/keeper state verified unchanged. New durable Alsa project and
separate manifest retain receiver/cache evidence. Native gain integration still
needs checked dispatch/completion/lifetime, not a blind HAL table call.
Latest [AUDIO-NETLINK](artifacts/reports/AUDIO-NETLINK-2026-11-01.md) resolves
timing: the target kernel invokes the callback synchronously; table data is
copied before the syscall returns. Operation errors are still discarded.
New bounded codec passes host/sanitizer/ARM-qemu. A fresh native query returned
device0/left32768/right32768, exit0, without gain/table writes or HAL init. Probe
and staging removed; same boot/UI, network/access/privacy/hook/keeper verified.
Process/socket ownership and owned blocking execution remain to integrate. Codec
is not in production audio yet. Neither reply nor ALSA cache proves DSP/audio.
Follow-up: common/audio_client.c now owns a process-bound blocking session with
explicit fd lifecycle, validated queries and checked table/selection sends
(dispatched only). Five injected-I/O/fork groups pass host/sanitizer/ARM-qemu;
full host suite passes. Refactored query probe (44556 bytes, MD5
bfef5a6123cbece7d17dfee92440f5e3) passed on TV with the same raw gain values.
Staging removed; same boot/UI/access/protections verified. No real table/selection
write was tested. An owning worker now serializes that session off the host
loop and rejects NULL I/O with ENOTSUP. It is not wired into mod_audio.
Production artifacts were not rebuilt/deployed. OWNER-WORKER, AUDIO-NETLINK.
CEC-TRANSPORT-CONTRACT records the preceding transport evidence:
normal traffic uses private V4L2/kernel CEC, not UART. VPL close/reopen is unsafe
for reload; driver filtering alone rejects some spec-valid messages, while stock
layers lose/ignore that result. Packet marshalling is implemented/tested offline;
offline authority and an owning worker now cover injected I/O and an idle
module. Live open and hardware acceptance remain open. OWNER-WORKER.
CEC-AUDIO-CONTRACT records ARC/System Audio requirements and audio ABI fixes.
Required /tmp/opencode material has moved to artifacts/workbench (4.2 GB at
migration), including firmware, Ghidra projects, toolchains and specification
copies. Active paths are durable; temporary compatibility links are not required.
See workbench/README and SHA256SUMS. New PreInit/HdmiSwitch projects have separate
manifests in analysis/cec-ownership; the historical migration manifest is retained.
Installed files and recovery are unchanged.

Latest power follow-up is POWER-STANDBY-CONTRACT. Target Ethernet private ioctl
opcode 1 sets a next-suspend policy (0 keeps PHY power, 1 powers down), not an
immediate link transition. Driver file from dump and imported copy match MD5
2efe1ee138ee29c2d490f6e4a667a38d. The new internal host cycle is tested with fake
entry. mod_power now routes standby through the host.sleep service and a final
RAM-entry callback; ordinary hooks do not sleep. CLI standby and power/state
ordering pass seven wrapped-I/O groups. Other modules need explicit quiescence
hooks and device/wake ownership. No TV execution/deployment; recovery unchanged.

APPS-GRID-2026-11-01: the full-screen apps portal is DialogFullScreenPortal.svg
(114): background/main_rectangle, top strip (0,0,1921,162) #481730, appsGrid
(183,180,1554,720), scrollbar (1750,180,8,720), dialogTitle (7,39,546,90),
customerLogo (1587,32,300,120), paging (893,984,223,60), portalMode
(1474,984,250,60). FullScreenPortalDialog::init gets the appsGrid description and
calls FullScreenGrid::create(id 0, rect, items, dialog); create passes 5 as the
column count (SVGGrid +0x1e0) and offsets the rect by the parent client origin.
FullScreenGrid uses FullScreenGridFA.svg (375 focused, 376 unfocused): mRowL
(156,122,0,230), mRowR (576,125,0,229), scrollPos (591,127,6,229), mRowM/rowPos
(225,121,320,230). gTopL/mTopL and gBotL/mBotL are zero-size path/polyline
elements (tags 7/6), not rectangles, so mTopL/mBotL yield no rectangle and the
top/bottom margins are 0. The button SVG is FullScreenGridButtonFA/UFA
(373/374): mRowL (149,0,36,180), mRowM (187,0,320,180), mRowR (509,0,36,180),
bottom strip (69,180,545,66); text is FullScreenGridTextboxFA/UFA (378/379).
SVGGrid::calculateHeight (0x10c9d00) zeroes +0x1f4/+0x1f8/+0x1e4, then sets top
= mTopL height, bottom = mBotL height, row step = mRowL height (rect fields
+8/+0xc/+0x10/+0x14 are x/y/x1/y1). SVGGrid::create (0x10cacb8) stores the
column count in +0x1e0. renderBackground (0x10c9ed0) computes visible rows =
(h-top-bottom)/row step and column step = (w-left-right)/cols with __aeabi_idiv
(0x1285478, truncated); item height = rowPos height; getButtonPosition
(0x10ca8ac) gives x = col*step + left, y = row*rowstep + top,
x2 = x+left+step+right, y2 = y+item_h. The per-cell background loop rewrites
left/right from rowPos and the mask rectangles, so after a paint they hold the
last cell's values; createListButtons (0x10ca924) then calls getButtonPosition
for every cell. A fresh grid has zeroes (col*310, width 310); which state the
vendor uses at createListButtons time is not established. Do not render the
grid with an assumed inset. Still undecoded: the HorizontalMaskScaleTransform
width evaluation and the widget-standard-name id->name map (0xeee798,
conditional).
common/vendor_grid.c encodes only the verified arithmetic and tests/vendor_grid.c
asserts the portal and gridFA numbers (make check-vgrid); no screen was rendered.

APPS-GRID-2-2026-11-01: decompiled with the new durable
artifacts/workbench/ghidra_scripts/DecompAt.java. SVGGrid::drawGrid (0x10cabc8)
is renderBackground -> createListButtons (0x10ca924) -> createScrollBar ->
update. createListButtons loops +0x1dc rows x +0x1e0 cols, calls
getButtonPosition and then makeButton/addButtonItem; getTotalNumberOfRows is
ceil(items/+0x1e0). SVGGridButton::renderBackground (0x10ccad0) resizes its
surface to the button window and renders the button SVG as a 3-slice
(left/right masks stretched vertically, mRowM stretched horizontally), so the
button window is exactly the getButtonPosition rect. Vendor assets for these
widgets are in artifacts/ui-assets: gridButton_fa.png 236x354, myapps_animated
320x180 (matches mRowM 320x180), app art 240x135/320x180. The runtime
contradiction stands: renderBackground's per-cell writes leave +0x1fc =
rowPos.x - cell.x and +0x200 = cell.x1 - rowPos.x1 (last cell: -1015/+1005 for
the portal), while a fresh grid gives the expected col*310/310. drawGrid calls
createListButtons after renderBackground, so static order does not explain the
vendor result; the RectangleContainer may return renderer-scaled rowPos. The
grid must not be rendered with an assumed inset; resolve with the vendor object
state (not while the set is in use) or the on-screen portal. commonCreateStep
(0x10cac10) sets the column count before drawGrid and SVGGridButton::create
(0x10ccdcc) uses the rect unchanged, so the last-cell fields really would put
columns 0..3 at negative x; nothing resets them. Working hypothesis: the
full-screen portal is broken or unused on this model (DialogNavigator only
reaches it through a portal navigation message), so do not port it as parity
without observing the vendor screen. SubLauncherDialog is instead a
SettingsDialog (SVG 189) created by LauncherDialog::showSubLauncher;
SettingsDialog is an AnyUIRefreshMessageFullScreenDialog (widget 175) with no
constructor window offset, so the p0/03 settings capture is not the plain
DialogSubLauncher listBox. The tested layout
now also exposes renderBackground's cell rect and the DialogFullScreenPortal
chrome plan (oa_vgrid_cell, oa_portal_plan_init).

TV-USE-2026-11-01: the owner reported the set showing HDMI1 after the idle test
window; return to view-only until a new idle window. Before that report one
DIAL KeyMenu (1048) was sent while both fb layers captured BLANK; it returned
201 and no layer change was captured. No further keys or wake attempts were
made. Vendor PIDs 1785/1967 were running.

SOURCE-SELECT-2026-11-01: the vendor source list ("Bronlijst") is a
PopUpSelectionDialog created by DialogNavigator::doNavigateSourceMenuDialog
(0xd17b10) with SVG 185, DialogSourceSelection.svg: background 1920x1080,
main_rectangle (0,0,780,1080), listBox (18,136,750,933), dialogTitle
(54,47,695,60). The p0/06 screenshot matches this panel/title geometry; its
focused first row is at ~(20,147) with ~63 px rows at ~70 px pitch, and the
rows list TV/BACK AV/HDMI1..3/YPbPr/VGA-PC/Wireless Display/Audio video delen.
The row template and exact row height/pitch are not in the dialog resource;
they belong to the popup list row and remain undecoded. This is a real, used
screen (unlike the likely-dead full-screen portal) and is the better next UI
target once the TV is free. No implementation yet.

SOURCE-SELECT-IMPL-2026-11-01: mod_ui_vendor renders DialogSourceSelection.svg 185
as a real screen. Rail Select on the source icon opens the 780x1080 panel
(#2D1EBE), the 748x66 focus bar (#1994FE) at 18,152 with a 75 px pitch, and the
vendor's own text extracted by tools/extract-source-selection.py
(src_title/src_0..src_8, ten new OAI1 blobs). Up/Down move the bar, Exit
returns; focused-row text scales between the capture's 34 px and 28 px ink
sizes. tests/ui_sources.c checks the state and fills; make check 232 ok. Text is
the Dutch capture; localization and exact row-template focus metrics remain
open. On-TV run pending (owner allows fb1).

UI-ENGINE-PLAN-2026-11-01: owner direction: the whole UI engine must be its own
module so ui.omarchy can replace the skin after parity, with ui.vendor as the
known working fallback. Design in docs/ARCHITECTURE.md: ui.engine owns display/
assets/present/ack/input/screen dispatch and publishes ui.engine v1; ui.vendor
registers the current screens and keeps OA_SVC_PORTAL. Not implemented yet;
TODO has the acceptance gates.

CCACHE-2026-11-01: ccache 4.14.1 installed. The Makefile wraps the default host
CC and the arm/tv cross compilers automatically; an explicit CC= is untouched
and CCACHE_DISABLE=1 disables. Most module/test rules compile+link in one
-shared call and are uncacheable; splitting them is a TODO. Build-only runs can
use make -j$(nproc) all; check stays sequential.

SOURCE-SELECT-TV-2026-11-01: the source-selection screen ran on the real set
under the owner's fb1 permission while HDMI1 stayed on the video plane. Native
ARM host PID17592 staged in /tmp/oa-src-stage (mod_ui_vendor md5
3c1b1bd562be3fdd79dd9a8946fc6790), a test plat stub (mod_display requires the
service; the real plat would re-run the vendor HAL), and mod_display with
set_region/mirror/pan 0. The legacy p0/06 capture is R/B swapped: its panel
(45,30,190) and bar (25,148,254) are the resource colours #BE1E2D and #FE9419
with R/B exchanged. The screen now uses the resource palette (panel #BE1E2D,
bar #FE9419, focused ink #7E000A, white unfocused rows). tvshot fb1 matched the
swap-corrected p0/06 panel (0,0,780,1080) with RMSE 181.535/65535 (0.28%) and
AE 61.7/842400 (0.0073%); flat colours exact. fb1 was backed up (16,588,800
bytes, yoffset1080) and restored (bytes 16588800, offset 0,1080); staging
removed; no openaurora left. src_0..src_8 and src_*_f are the vendor ink.
Evidence: artifacts/analysis/source-selection-2026-11-01/. The live RGBA-asset
-> BGRA-fb1 -> tvshot-BGRA path is consistent; the error was importing a legacy
swapped capture, not the render path.

UI-ENGINE-SPLIT-2026-11-01: mod_ui_engine publishes ui.engine v1 and now owns
display/alpha discovery and rebinding, lazy OAI1 assets (bounded cache), draw
ops, present/async receipts and the readiness receipt. It emits ui/ready when it
binds or rebinds a display; subscriber callbacks run in their own owner context,
so skin timers stay skin-owned. mod_ui_vendor is the vendor skin: it holds the
engine service (not display), keeps the portal/source screens, devctl and
OA_SVC_PORTAL, calls reset_ready on start and repaints on ui/ready. Every UI
test and tests/recovery.py load ui_engine before ui_vendor; full make check 232 ok.
The vendor skin is the known working fallback. Still pending: move key/screen
dispatch into the engine, rename the DSO/module to ui_vendor, add a
config/control-plane skin selection and write ui_omarchy against ui.engine.
The split also ran on fb1 with plat,display,ui_engine,ui_vendor (PID21135,
mod_ui_engine md5 d831bd64..., mod_ui_vendor 8056eb04...) and produced a
byte-identical capture to the pre-split screen (sha256 8f34f218...); fb1 was
restored (16588800 bytes, offset 0,1080), staging removed, no helper left.
Evidence in artifacts/analysis/source-selection-2026-11-01/.

UI-SKIN-SEAM-2026-11-01: ui.engine now subscribes OA_TOPIC_KEY and owns the
ui.fps repaint timer; skin enter/paint/key callbacks are posted to the skin's
owner token, so actions and timers stay skin-owned. register_skin/unregister_skin
plus ui.skin select the active skin. mod_ui_fb was renamed to ui_vendor (dir,
file, descriptor, tests, boot config, scene-module-client). ui_omarchy is a
skeleton skin (dark shell, accent rail, placeholder tiles, its own key handler)
with module ui_omarchy v0.1. tests/ui_skin switches vendor->omarchy->vendor by
unload/load with no rebuild; full make check 233 ok. The renamed ui_vendor also
ran on fb1 (PID24069, md5 283b5201...; engine 69470d50...) and produced the same
source-screen sha256 8f34f218...; fb1 restored, staging removed. Still open:
control-plane fallback loading when the selected skin fails and the real
OmarchyTV screens; the vendor skin remains the fallback.

SETTINGS-SCREEN-2026-11-01: p0/03 ("Beeld") is the SubLauncherDialog picture-
settings overlay, not a generic settings list. SubLauncherDialog::
initialiseFields (0xee3615) dispatches item type 2 to
initialisePictureSettingsShortcuts (0xee0ed0); that function builds the top
SettingItems and the category shortcuts. Resources: DialogSubLauncher.svg (189)
listBox (189,255,1774,222); DialogSettings_fullscreen.svg (177) and
DialogSettings.svg (175) are vertical panels with listBox (16/20,170/171,750,
826/895), bottomText, warningText; DialogSettings_tab.svg (179)
main_rectangle (0,162,780,918), listBox (20,170,750,826), dolbyVisionIcon;
DialogTabMenu.svg (191) tabs picture/sound/network/installation/system at
x=11,163,316,467,619, y=104,150x58, dialogTitle (57,5,634,90), glyph
(38,24,60,60). SettingHorizontalListBoxFA (467): selectionIndicator
(0,0,240,140), rowPos/mRowM (278,90,170,106), mRowL/R (225/329,90,10,140);
SettingHorizontalListBoxRowFA (471): mRowL/M/R (0/50/202,0,50/151/50,155).
SettingListBoxFA (475): rowPos/mRowM (244,178,75,70), mTop/mBot pieces;
SettingListBoxRowFA (479): mRowL/M/R (18/54/178,61,33/120/33,66) #FE9419.
SettingsDialog::createSettingsList (0xd5692d) creates the list from the
dialog's "listBox" description; setListBoxHorizontal (0xd56ebd) calls
SVGListBoxBase::makeHorizontalListBox. Row templates: SettingItemsListBoxRowItems
(460) is an 813x66 row (mRowM, text1 (11,-16,382,50), button (429,-17,348,64),
selectionbox/checkbox/slidebar/progressbar); its _sublauncher variant (464) is a
240x140 tile (mRowM (10,-140,240,140), button (10,-140,246,140), text1
(10,-134,240,54), banner (10,-170,960,180)); SettingListBoxRowSelected (483) is
a 296x71 #F7941E row. Still unresolved: whether p0/03's bottom row is the
launcher app row showing sub-launcher shortcuts and the top tiles are the
SubLauncherDialog settings list, or all of it is one SettingsDialog; the dialog
popup anchor/window offset and the SettingItemsListBox item placement on the
horizontal list are not decoded.

What ships is explicitly the captured state, not that interaction: ui_vendor
SCREEN_SETTINGS=3 paints three R/B-corrected p0/03 bands (settings_rail
0,180,176,660; settings_top 0,240,1920,180; settings_cat 0,440,1920,260 with
the "Beeld" caption) over background (13,14,14). ui.screen=settings and
Select on rail 4 enter it; Exit/Menu return to the portal. It is static: no
navigation, per-category lists or localization. tests/ui_settings.c passes,
and a real fb1 run (PID26424, mod_ui_vendor md5 524d58bf...) is pixel-identical
to the swap-corrected p0/03 over the whole 1920x1080 (0 differing pixels, max
channel delta 0, identical sha256 13125757...); fb1 was backed up/restored
(16588800 bytes, offset 0,1080) and staging removed. Evidence:
artifacts/analysis/settings-2026-11-01/.

SETTINGS-PANEL-2026-11-01: artifacts/protocol/shot-settings.png (Oct 30, before
the R/B correction) is the vendor SettingsDialog picture tab: a 780x1080 panel
with "Instellingen", the paintbrush glyph, Beeld/Geluid tabs and the rows
Modus Natuurlijk, Contrast 95, Helderheid 50, Scherpte 50, Kleur 60,
Energiebesparing Uit, Beeld zoomen Auto, Virtual HDR Aan, Geavanceerde
instellinge. Its (45,30,190) is #BE1E2D swapped. Rows use
SettingItemsListBoxRowItems (460) at a 65..66 px pitch; tabs are the
DialogSettings_tab (179)/DialogTabMenu (191) family. ui_vendor now has
SCREEN_SETTINGS_LIST=4 (settings_panel 780x1080 at 0,0), entered by Select on
the p0/03 quick tiles or ui.screen=settings_list; Exit returns to the tiles,
Exit again to the portal. The panel area is opaque; the rest of the OSD is
cleared transparent (clear_rgba 0,0,0,0) so the video stays visible. The
capture's black right side is an empty canvas, not a painted backdrop: the
dialog's full-screen "background" record is named and named backgrounds are
descriptions, not drawn (UI-TRANSPARENCY-2026-11-01). Raw fb1 confirms alpha 0
at (1000,500) and (900,900), alpha 255 at (100,500) BGRA 45,30,190,255. The
first run's opaque black clear was corrected. tests/ui_settings_panel.c covers
the flow and tests/ui_settings.c the tile entry. A real fb1 run (PID30540,
mod_ui_vendor md5 c12f800f..., panel asset 0979dbf2...) is pixel-identical to
the corrected capture over 1920x1080 (0/2,073,600 differing, max delta 0,
sha256 cf4a2296...); fb1 backed up/restored (16588800 bytes, offset 0,1080),
staging removed. Row focus selection now exists as a reconstruction, see
SETTINGS-ROWS-2026-11-01; the panel capture remains the unfocused reference.
Evidence: artifacts/analysis/settings-panel-2026-11-01/.

SETTINGS-ROWS-2026-11-01: SCREEN_SETTINGS_LIST now has Up/Down row selection
(sel, -1 none) at the captured 70 px pitch: FA overlay settings_focus_N 750x66
blitted at (20, 183+70*N), row 6 ("Beeld zoomen", grey/disabled in the capture)
skipped, clamped at both ends, ui.sel=N preselects for lab captures, Select
only logs (no value editing), Exit returns to the quick tiles. FA evidence:
state mapping 0=UFA/1=FA/2=UFI/3=FI from SettingItemsListBox (0xd518f1) and
makeRow (0xd5072d); SettingListBoxRowFA 479 is the #FE9419 66 px 3-slice and
SVGListBoxRow::renderBackground (0x10bec09) stretches it horizontally
(HorizontalMaskScaleTransform); settingListTextboxFA 488 / ButtonFA 496 /
SelectionBoxFA 504 use #7E000A textPos (UFA 489/497/506 are white).
tools/render-settings-focus.py reconstructs the overlays from the corrected
panel (recolor only white ink on the bg->white line; keep sliders/icons).
tests/ui_settings_rows.c covers selection/skip/clamp/Exit; make check 236 ok.
Real fb1 run (PID32567, mod_ui_vendor b82ddbe2..., focus overlay e92ee007...)
matches the reconstructed reference exactly (0/2,073,600, sha256 86b66c00...);
raw fb1 alpha 0 at (1000,500), BGRA 25,148,254,255 (#FE9419) at (100,500),
45,30,190,255 panel at (24,185); fb1 restored, staging removed. This verifies
the pipeline, not a vendor focused-row capture: bar centering/row rect and
focused slider/button graphics are inferred; value editing, tabs, scrolling,
localization and native font/text integration remain open. UI-FONTS below
corrects the earlier FreeType assumption. Evidence:
artifacts/analysis/settings-focus-2026-11-01/.

SETTINGS-FOCUS-LIVE-2026-11-02: row selection + live text + ui.theme composed
on fb1 (PID12364, mod_ui_vendor 41eea1bc..., engine e307de66..., theme
47d7579a...; ui.screen=settings_list, ui.text=1, ui.sel=4). Capture sha256
ade07e09... differs from the live unfocused capture only inside the row-4 bar
band (x20..769, y463..528; 48,584 px); bar BGRA 25,148,254,255, alpha 0 outside
the panel. fb1 restored (16588800 bytes, offset 0,1080), staging removed, no
helper left. Evidence: same directory, tv-fb1-focused-row-4-live-text.png.

SETTINGS-EDIT-LIVE-2026-11-02: lab slider editing (NOT parity) verified live.
CORRECTION 2026-11-02 (adversarial review): the first capture's digits were
the focus overlay's own glyphs, not the edited value — live text was painted
under an opaque 750x66 band. Paint order fixed (flat bar + focused ink);
verified by fixed runs ("49" = 283 px spanning x660..703, "7" = 121 px
spanning x660..679, same origin). Bar frame now firmware-derived
(listBox+insets → Y0 186, pitch 70): fb1 run (mod_ui_vendor eb3768ca...)
shows the fill at exactly y256..321 for sel=1. Old 33c719a1 capture
superseded. Shadow store only, no DB writes; range 0..100 invented, step 1
matches the firmware default. fb1 restored each run (16588800 bytes,
offset 0,1080), staging removed, no helper left. Evidence:
artifacts/analysis/settings-edit-2026-11-01/.

Firmware before experiments; instructions before inferred Ghidra signatures.
No telemetry/advertising in any form. All other TV features remain parity scope.
Vendor animations, transitions and UI/UX effects are included, not yet accepted.
Measured 32bpp OSD storage is BGRA; OAI1/blit inputs are RGBA and screenshot PNGs
are converted RGB. Keep each boundary explicit; older captures may be swapped.
Follow-up audit corrected tvshot's RGB565 raw decoder and legacy splash's BGRA
pixel writer. Synthetic capture tests and strict C in-memory pixel checks pass;
no TV read/deployment or native/recovery binary rebuild occurred for this audit.
Use -Werror -pedantic; edit with apply_patch; use tools/tvssh.sh for authorized reads.

[Findings](FINDINGS.md) consolidates the OSD/PWM/input corrections.
[TODO](TODO.md) owns unfinished work; [HANDOFF](HANDOFF.md) gives exact RE entry points.
Document cleanup changed local documentation and explanatory source comments;
no executable behavior, binaries or TV state changed. Raw logs were preserved,
with six previously temporary DRM traces copied into the analysis directory.

Module base/stages + skin hot-switch, 2026-11-06: 36 installed modules
categorised hardware12/middleware11/utilities2/UI11. Core is the base platform
(10: plat display panel ir audio source power tuner settings image_decode), not
a TV; distribution stages are tv15/av19/ui31 (functional TV)/dev34/full36, with
generated per-stage autoload and `stage-bundle`/`install-stage`/`cold-bundle-core`
(`module-categories` prints all). The startup parser now accepts 64 autoload
names and 511-byte config values (was 16/191); tests/autoload.cjs covers a
40-name list. Skins hot-switch through `api->control("skin <name>")`: a request
from a skin callback is queued in skin_pending and oa_skin_pump runs it after
posts/scheduler/batch/timers unwind; ui_omarchy and ui_diag demo key240 and
tests/skin_switch_ipc.cjs switches omarchy->diag->omarchy on the real engine +
fake display. The "stuck make" was config truncation plus a test that did not
kill its child on assertion failure; both fixed and stale test hosts killed.
Full suite passes. MODULE-CONSOLIDATION, SKIN-SWITCH. Hardware/display
acceptance remains pending.

PANEL-PWM-WORKER-2026-11-16: the last documented AGENT-REVIEW-2 MEDIUM is
fixed. `common/pwm_worker.c` runs the blocking `Hal_Pwm_Open/Set` path on a
bounded FIFO worker behind default-off `panel.async_set`; `mod_panel` publishes
`panel.async` v1 and `panel-async-state` reports pending/completed/failed, with
the worker joined on quiesce/stop. `check-pwm-worker` and
`check-panel-async-ipc` pass, the full host suite is green and the TV
`mod_panel.so` builds. The host build has no vendor HAL, so host completions
are -ENOTSUP and no percent change is claimed; visible dimming and TV reload
acceptance remain open. On-TV work is still blocked while the TV is in use
(HANDOFF) and needs an explicit owner-authorized window.

QEMU-STATEFUL-IO-2026-11-16: `tests/fake_tv_io.c` has an opt-in `OA_TV_IO_STATE`
model (default permissive logging) that tracks GPIO pin levels and PWM
channel/frequency/duty from the recovered ioctl fields. `tools/qemu-panel-state-check.sh`
/ `make check-qemu-panel-state` runs the real ARM platform/panel under qemu and
asserts GPIO 110=1/111=0, PWM channel0/30000 Hz/duty 1000→499 (50% via the
recovered curve)→1000 and power/PWM/backlight order. This is a decoded-ioctl
simulation, not register/panel/brightness proof; IIC/SPI stateful models and
on-TV acceptance remain open (TV in use per HANDOFF).

QEMU-IIC-SPI-STATE-2026-11-16: the opt-in `OA_TV_IO_STATE` model (default
permissive) now also decodes the recovered IIC `0x707` i2c_rdwr payload and SPI
`0x8018531e` request. `tools/qemu-iic-spi-state-check.sh` /
`make check-qemu-iic-spi-state` runs the real libNDAL3 Hal_Iic_Init/Read/Write
and the project SPI transport under qemu, asserting address 0x34 read data
0xa5.. and SPI offset16/size4 data 0x10/0x11. Real ioctls and deterministic
model data only; no controller, chip register or electrical bus effect.
I2C/SPI hardware, VIN/V4L2 formats, on-TV acceptance and stock parity remain
open (TV in use per HANDOFF).

EARPHONE-WIRING-2026-11-16: the recovered GPIO117 detector is wired into
`mod_source` behind default-off `source.earphone=1` (optional
`source.earphone_board_type`). A worker polls every 100 ms using the DEV GPIO
provider and records events under a mutex; a 100 ms loop timer emits
`OA_TOPIC_EARPHONE` with plugin 1/0. No host API is called off-loop and no
event-17 audio routing is invented. `check-earphone` and the fake-service
`source_path` test pass, full suite rc=0, ARM `mod_source.so` 190e09fe... builds.
Live GPIO ownership and a physical jack test remain open (TV in standby).

QEMU-COLD-DISPLAY-2026-11-16: `fake_fb_preload.c` has opt-in
`OA_FAKE_FB_ZERO_VAR=1` and `FBIOPUT_VSCREENINFO` handling. `tools/qemu-cold-display-check.sh`
/ `make check-qemu-cold-display` runs real ARM `mod_display` with
`display.cold_init=1` and asserts the shipped 1920x1080/2-frame template repair,
region and pan; `qemu-fb-real-check.sh` (valid initial var, full snapshot) still
passes. Ioctl-boundary simulation only; no cold boot, scanout or TV acceptance.

ROW-POSITION-2026-11-16, corrected 2026-11-17: `EASIRect::EASIRect`
@0x009a8004 packs two EASIPoints as {p1.x,p1.y,p2.x,p2.y}.
`common/row_position.c` models the three instruction-recovered branches of
`SVGListBoxBase::getRowPosition` @0x010bbaa8 with an injected base-rect query.
Correction: in the `+0xe8 == 0` branch the horizontal origin cancels
(`-0x204` then `+p1.x`), so `p2.x = (rect_x1-rect_x0) - 0x208` and the row step
is y-only; the first model wrongly added the step. `calculateHeight`
@0x010bb7ec is the writer of +0x1f4/+0x1fc/+0x200/+0x20c (from renderBackground);
+0x1f8/+0x204/+0x208/+0x210 have no writer in this build outside constructor
zeroing. `check-row-position` and the full host suite pass (rc=0); the old
expression now fails the corrected test (exit 134). The helper stays pure and
unwired; no stock-UI parity claim. Evidence in
artifacts/analysis/ui-row-origin-2026-11-16/.

2026-12-19 perf + timezone/weather: comp pass batches quad verts
(one glBufferData per flush; mesh quads flush first to preserve order)
on top of the vsync swap-interval build — mod_display 336675b4…
deployed via stop/reload/start-batch, scene-gles-mesa passes (probe
fixture normals aligned to production nz<0 convention, 961eef9d).
Boot mitigations deployed earlier are now committed: gate sync
bounded (oa-boot-gate.sh 60dbe28c…), feeder IPC open alarm-bounded
with run-aurora timeout wrapper (oa-wdtfeed 78b50de8… /
run-aurora.sh 949ef949…), takeover preflight warn-continue in boot
mode + append-across-boots logs (takeover-full.sh 31269d09…).
Settings gains a Timezone row (18 rows; Auto = GeoIP zone else
Europe/Amsterdam, or a fixed list incl. UTC/London/Berlin/US/Asia/
Sydney) persisted in /conf/oa_timezone and applied live via
setenv+tzset (mod_ui_omarchy 9848f3cd…). The boot hook exports TZ
(override -> GeoIP -> Europe/Amsterdam) and writes
/buffer/oa-geo.txt; its GeoIP parse uses ip-api JSON by key — the
/line/ format ignores requested field order (city first), found by
live test on the TV (hook 107ba15c… in /conf/remotelf/aurora.elf and
the /buffer copy). Weather widget defaults to Heiloo
(52.6069/4.7247) with GeoIP override (lua 44f4bec7…) and its cache
invalidates when coordinates change; on-panel verified Zoetermeer
9° clear. Lua reload needs ui_omarchy stopped first (it holds
ui.lua). Manifest 124/124 verified in two connections; bootfail=0.
Limits: the hook TZ/GeoIP path executes at next cold boot (snippet
verified live on TV; no reboot burned for the test), and the
Timezone row's on-panel capture was not completed — the set slept
mid-capture and the owner was watching HDMI2; row rendering/cycling
is host-verified (check-ui-skin, row count updated to 18).

2026-12-19 bar clock +1h: epoch biased by exactly the zone offset
(TV epoch = true +3601s; RTC held an other-convention wall time,
hwclock -s loaded it biased, the year>=2020 shortcut skipped NTP
and hwclock -w cemented it each boot). Fixed live with ntpd -q
(stepped -3600.876s; epoch then equals host to the second) +
hwclock -w (s/-w round-trip diff=0; RTC holds local wall).
oa-keepalive.sh time_sync now NTP-corrects unconditionally once
per boot (default-route gated so the hook --once pass cannot
stall; stamp only on NTP success so the loop retries offline) —
deployed cc77eec1… via rename-over (running instance unaffected;
new code from next boot), manifest 124/124 x2. A stock failsafe
boot could re-bias the RTC; the next native boot NTP-corrects it.

2026-12-19 boot black screen (~15s perceived): measured with core
tick logs + new tlog phase echoes (hook/takeover, /proc/uptime):
kernel->core-start 23.24s, first paint 25.17s. Dominant costs were
takeover's fixed kill sleeps (2+2+2+1+1=8s even with no stock
processes) and per-pid tr-fork cmdline scans in stock_list/
kill_stock (0.89s each; pid_alive's -s test on /proc/PID/cmdline
always fails since procfs reports size 0, so stock_list's cmdline
section was dead but still paid the scan). Fixes: polls replace
sleeps (TERM grace preserved while actually alive; stable-set
exit for TERM-ignoring survivors), one grep -l over cmdline files
(0.02s; gating preserved per call site — kill_stock ungated as
before, stock_list keeps its pid_alive gate), nambroker sleep 1
-> socket poll, hook GeoIP backgrounded with a bounded
default-route wait (was: sync wget up to 5s, and in practice it
never wrote the file at boot because DHCP had not finished).
Verified over two reboots: stock-kill phase 7.63s->1.97s,
kernel->core 23.24s->12.36s, ->first paint 25.17s->14.39s,
intro 34.13s->23.37s; gate cleared both boots (bootfail=0).
Deployed takeover-full.sh 71af0bb3…, hook a2851d23… (both
copies), manifest 124/124. GeoIP route-wait snippet verified
live; boot-path file refresh still unverified (defaults
Heiloo/Europe-Amsterdam cover; owner confirmed Zoetermeer via
persisted file). Remaining black: kernel/PreInit->hook ~5s
(signed chain) + hook/takeover/core ~9s, then the deliberate
~9s boot-screen phase (visual). A true pre-core still splash
was NOT done: plane-55 scanout is DP-decoder-fed (introplay:
dumb-fb content irrelevant, SETPLANE only keeps the window), so
a still needs fabricated MFC descriptors — the path that broke
introplay twice; enabling the fb1 OSD plane pre-core (legacy
bootsplash negative result, BOOTSPLASH-2026-10-30) stays open.

2026-12-19 boot splash shipped (oa-splash) + firmware bootlogo
found broken: owner recalled firmware bootsplash code — rc.local
-> nvt_bootlogo.sh -> PreInit.ko + bootlogo binary, but bootlogo
reads a kernel-held args string via /dev/ntklogo ioctl 0x4001b410
(chrdev 255:0, built into ker0/ker1) and ignores argv; the string
has -s 1048576 vs the 1572864-byte mtd15 logo, so JPEG parse fails
and it never displays (live-verified; disasm in
artifacts/analysis/bootlogo-2026-12-19/). Native oa-splash
(private GEM 0xc0106440/MAP_DUMB/ADDFB2 XR24, plane_enable +
SETPLANE plane 60 CRTC 26 — ENOSPC rc yet visually commits,
owner-confirmed quadrants then wordmark) is spawned by the hook
waiter on /tmp/ntkdriver_completed, takeover skips mute/sweep for
it, ui_omarchy splash_stop kills it at first paint; self-bound
50s, /conf/no_splash disables. Iterated over boots #3-#10 (each
failure mode degraded to plain black, gate cleared every time):
#10 splash 6.35->17.36s monotonic, ui_omarchy TERM at first paint,
intro playing, home capture healthy. Remaining black 0-6.35s is
xboot/kernel/PreInit (firmware logo broken above). Deployed
oa-splash 14eb899c..., ui_omarchy 1f8bd2d3..., hook c731d43c...
(both copies), takeover ca516d52...; manifest 125/125. Report:
BOOTSPLASH-FIRMWARE-2026-12-19.

2026-12-19 splash handoff follow-ups (boots #11-#17): owner saw a
short black at splash->boot-screen handover. No-unbind pidfile
release + 1 s grace (#11), 100 ms plane re-asserts (#12/#13, rc
never flipped) and fb1 dual-write (#14) did not remove it: the
blank tracks plat's cold SetPanel (DE 0->2160 resync, required).
Early-SetPanel experiment (#15, owner-approved): splash issued
NDAL SetPanel at 6.6 s (42 ms) + marker, plat skipped its call ->
panel permanently black that boot (DrmInit later evidently
resets DE expecting SetPanel after it; vidcap truncated to
22 rows). Rolled back via /conf/no_splash + reboot (#16 picture
back, #17 splash in #14 form byte-identical b4eef596...; plat
91ef8643... keeps dormant marker-skip, never written now).
Remaining black: 0-6.9 s (xboot/kernel) + ~2 s SetPanel resync.
Final deployed: oa-splash b4eef596..., ui_omarchy 64d2fac2...
(pidfile release), plat 91ef8643...; manifest 125/125, gate
clear #17. Details in BOOTSPLASH-FIRMWARE report handoff section.

2026-12-19 splash earlier start (#18-#20): hook waiter now polls
/dev/dri/card0 (was ntkdriver_completed marker) and the tool
dropped its enumeration pre-gate (plane 60/CRTC 26 constants,
alloc retry, re-assert loop commits when ready): commit at
6.09 s monotonic (#20, was 7.15 s). Floor is DRM init at ~5.4 s
plus alloc/render. Firmware DT path fully mapped: GET handler
reads /proc/device-tree/bootlogo_param_info/bootlogoargs live
(of_get_property @ker1 0xc03693f0); no setter exists. Deployed
oa-splash 452cb782..., hook 8f46526f... (both copies); manifest
125/125, gate clear #20.

2026-12-19 plat-init timing (#21/#22, owner query): per-step
logs pinpoint Hal_Video_DrmInit(1) as the intermittently
~3.003 s step in plat common_init (everything else ms).
Decompile (hal-video-drminit/drmopen logs in analysis dir):
DrmInit retries _hal_video_drm_open 500x10ms; the helper
returns -1 only on open64(/dev/dri/card0) failure, so the 3 s
is ~300 failed opens, per-process — splash-side prewarm (#22,
itself 3.026 s) did not speed core's own call (still 3.004 s).
Prewarm removed (splash byte-identical 452cb782... again);
plat keeps per-step timing logs. Other plat steps cannot move
pre-core (broker starts ~11 s; NDAL state per-process).
Takeover keepalive scan grep-based (exec supervisor 11.90 s).
Deployed plat 3af5f8c9..., takeover 6d7a60b5...; manifest
125/125, gate clear #21/#22.

2026-12-19 splash fd-close (#23): holder experiments proved a
held O_RDWR card0 fd (zero ioctls) makes any other
Hal_Video_DrmInit pay the ~3 s open-retry; the splash's held fd
was taxing core plat. Splash now closes its DRM fd right after
commit (fb survives via plane binding) and drops re-asserts
(keep fb1 writes only): core drminit 3003 ms -> 3 ms, SetPanel
12.26 s. Owner visual #23: wordmark ~5.5 s, ~3 s black
(SetPanel TCON resync + EGL modeset — panel-level floor), then
boot screen. Deployed oa-splash 9f4f9daf...; manifest 125/125,
gate clear #23.

2026-12-19 Chromecast assessment (owner query): full Cast
receiver on the TV is blocked by device authentication, not by
code. Senders require an AuthResponse: peer-cert signature by a
genuine Cast device private key + chain to Google's Cast root CA
(Penman 2025-03-22; vibecast/go-cast both require mined material
from a real device, peer certs valid <=48h refreshed via a
rooted Gen1 signing oracle). No Cast receiver exists in stock
firmware libs. Owner's Nvidia Shield is stock: locked keystore
keys are non-exportable, and Shield is not Miracast-compatible
(no Cast->Miracast bridge). Practical Cast endpoint today is the
Shield itself via its HDMI input. Revisit only with a rootable
Gen1 donor + manifest-refresh service; Miracast + DIAL remain
the TV's casting paths.

2026-12-19 Lua widget ports (owner query re OmarchyTV apps):
upstream piermark/omarchytv @556a9d95 plugin system is
contract-only (PLUGINS.md design); shipped built-ins
(menu/workspaces/clock/network/inputs/settings) already have
native equivalents here, and the one concrete widget spec
(weather bar) was already ported. Added to lua/omarchy.lua:
5-day forecast lines in the weather pane (detail view shows
all; home clips), world-clock lines in the clock pane
(London/New York/Tokyo from UTC epoch, DST approximated by
month), and a BBC World RSS news pane rotating into the
weather slot 30 s every 150 s (3-pane cap; plain-http feed
verified reachable from TV). check-ui-lua passes; deployed
lua 873530dd... via lua reload chain, manifest 125/125. Visual
check pending owner glance (set was in use on HDMI2).

2026-12-19 Lua modular split (Step 1 of approved app work):
restricted dofile in lua_skin sandbox (same-dir .lua only, no
load/loadfile/require; fetched data still cannot become code).
omarchy.lua split into widgets/weather.lua + widgets/news.lua
(returning fetch/pane tables), main keeps system/clock panes +
rotation; widget calls wrapped in pcall (owner suggestion) so
one bad widget cannot abort the paint hook. Host check-ui-lua
adapted (staging copies widgets/, sandbox contract asserts
updated). Deployed mod_lua 2955688e... + lua tree; note: module
RELOAD of lua fails candidate validation (dofile nil in swap
path + state-size cancel) — fresh boot loads clean; reload
script-only path works. Manifest 127/127, gate clear. Visual
pane check still pending owner glance at home.

2026-12-19 ui_omarchy reload state (v9 blob): transient nav
(screen/zone/focus/bar/app/settings focus, logo-menu state,
external-watch flags) now snapshots in m_save/m_quiesce and
restores in m_start, so module reloads resume where the user
left off instead of resetting to HOME. V8 migration preserves
theme_idx; sanitize clamps all nav fields. stream_stop added to
m_stop teardown. Verified on-TV: reload while watching HDMI2
restored external-watch state (Avatar uninterrupted in
capture); gate clear. Deployed ui_omarchy ff767c35...; manifest
131/131. Note: an unplanned reboot (#25, ~19:27, no crash lines
in logs — known hourly watchdog pattern or owner power cycle)
landed clean with bootfail=0.

2026-12-19 Lua app Step 2 (pane actions + stream playback):
pane lines gain optional action="play:<url>" (cap OA_LUA_PANES
3->6; home still shows first 3); Widgets detail OK dispatches
play: to stream_play (stops miracast/intro/saver, selects
source type 29 to free plane 55, spawns oa-stream with clean
fds + LD_PRELOAD librt/libnpc + ALSA_CONFIG_PATH — required
or esplayer Audio_Initial asserts gst_audio_decoder, proven
live). Back stops playback and restores previous source;
natural EOS reaps via nosignal path. oa-stream adapts
oa-miracast's demux/esplayer core to file/http/HLS-TS input
(wget subprocess fetch; https best-effort). widgets/iptv.lua
parses M3U (URL from oa.state.iptv_url or
/buffer/openaurora/iptv.url); drawer IPTV tile via
oa-iptv.sh wrapper (app_launch.enable=1 in coldfull, takes
effect next boot). Verified off-screen per WAF constraint:
TS + HLS demux and silent-AAC feeding (500 frames) with decode
disabled (no panel takeover); full UI playback visual check
still pending owner drive (Widgets -> iptv -> channel).
Deployed oa-stream 7c1ecf43..., ui_omarchy 938ee70d...,
mod_lua 63f86346...; manifest 131/131; check-ui-lua/skin pass;
symbol audit incl. new binary OK (max GLIBC_2.17 vs TV 2.23).

2026-12-19 generalized render targets + off-screen shot:
paint/present boundary now targets explicitly — display v5
render_to(PANEL|MEMORY), ui.engine v4 present_to(PANEL|
VIRTUAL), ui_omarchy paint_frame(c,target,rgba,size) threading
PANEL/VIRTUAL/NONE(record-only) through every branch. VIRTUAL
renders the recorded canvas into the comp FBO on the EGL worker
and reads top-down RGBA back with no swap (comp_front untouched,
panel unchanged); the NONE target preserves the boot-fade
underlay semantics. Shot trigger: /tmp/oa-shot (line1 output
path under /tmp, line2 optional key ids PRESS+RELEASE via
skin_key_ex; refuses power/volume/channel/saver/skin-switch
keys, boot/saver/stream/miracast/intro states, and keys while an
external source shows). Nav+settings snapshot/restore around
the sequence. Verified on-TV under WAF (wife on HDMI2): hot
reloads (display b7e455c4, engine 2b9c7080, omarchy 7d3fd4b2)
left Avatar uninterrupted in captures; zero-key shot returned
a fully transparent external frame (all alpha 0); key shot
while external refused+logged; manifest 131/131; host
check-ui-skin/lua/display/saver/settings/nav pass. Key-driven
UI capture still needs one owner-present run with the panel on
the UI. Note: owner saw the bootsplash wordmark flash briefly
in the upper-left quadrant on HDMI2 around the display reload
— no reboot (core pid unchanged, gate clean, no splash process
ran). Quadrant = reload region reset (1920x1080 dest until
set_region); content = stale fb1 page: oa-splash dual-writes
its wordmark into both fb1 pages every 500 ms during the boot
hold, and a page present paths never write keeps it
indefinitely. Fixed in mod_display fb_clear (962d51ea):
transparent clear on layer open and stop-close (invisible over
HDMI), opaque-black only on suspend closes (keep_scene, to
cover the scaler per display_resume_frame contract). Splash
rebakes every 500 ms so boot splash is unaffected; the deploy
reload itself could flash once (old stop path), later reloads
clean. Verified: check-display pass, shot re-verified after
reload, Avatar uninterrupted, manifest 131/131.

2026-12-19 virtual framebuffer over MCP: oa-mcpd gains
tv_vcapture (single off-screen frame as PNG image content,
optional pre-keys) and tv_vvideo (timer-driven multi-frame
grab to /buffer/oa-vvid.raw, kept for fetch+remux; frames/
fps/w trigger tokens, 40 MB storage cap, nearest-neighbour
downscale in ui_omarchy, .part+rename completion). Shot
trigger now also accepts /buffer/ paths; zero-key captures
allowed while saver runs (prime video subject). Verified
live via curl JSON-RPC to :8741 under WAF: tools/list shows
both tools, still returns PNG (transparent external frame),
keys-while-external refusal surfaces the ui_omarchy log line,
video returns stats (6 frames 640x360 fetched+remux-checked),
Avatar uninterrupted in panel captures throughout. Deployed
oa-mcpd 077fd1dd, ui_omarchy 3ed07b20; manifest 131/131.
Documented for agents in the openaurora skill (TV access
toolkit). Environments cache tools/list per session — new
sessions pick the tools up. Pending owner-present: key-driven
UI capture and a saver animation grab.

2026-12-19 any-framebuffer capture: tv_vcapture gains
source=virtual|screen|input|fb0..fb9 (vidcap composite/scaler
frames, or raw visible pages read directly from /dev/fbN at
native res, 32bpp + RGB565); tv_vvideo gains source=virtual|
fbN (fb loop in oa-mcpd, screen/input refused with hint).
fb0 quirk: fix.line_length reports 0 on this driver — tight
stride fallback + diagnostics in failure text. Verified live
under WAF: screen/input show the HDMI frame, fb1 reads the
transparent OSD page, fb0/fb2/fb3/fb4 read (black pages —
scaler doesn't stage through fb0; use input for scaler
content), fb1 video grab stats correct, Avatar uninterrupted.
Deployed oa-mcpd 354c5ff4; manifest 131/131.

2026-12-19 codebase audit pass (rest of tree): full host
suite run found one today-regression — scene_display's
positional oa_display_iface initializer missed the new v5
fields (-Werror=missing-field-initializers); converted to
designated initializers (same fix in tests/recovery_fixture).
core/control.c: the tree's only strcpy pair (already
length-guarded) replaced with bounded memcpy per secure-
coding rules. Broad host subset passes (223 checks); the
only full-suite failure is pre-existing plat_audio host-link
(gs32Ndp_PQ_fd DT_TEXTREL, identical on clean HEAD — not a
regression, left for a separate look). Audited and left
alone: comp_hash already bounded (<=5KB sampled), texture
cache scans trivial vs GL cost, ui_vendor (fallback skin,
high churn/low value), oa-mockdev (not deployed). New core
04fd3add installed to the TV tree + manifest updated, but
NOT relaunched under WAF — running core stays pid from the
previous build until the next reboot activates it.

2026-12-19 refactor/format pass over today's code: oa-mcpd
PNG emission deduped into result_png_image (virtual still no
longer hand-rolls b64/JSON), make_png_fmt hoists the row
scratch malloc out of the scanline loop (+NULL guard);
clang-format applied to lines changed today in scene_gles,
display, ui_engine, ui_omarchy, oa-mcpd (vs 77850166 base,
reflow only). Redeployed oa-mcpd 0a677f41, mod_display
3199ab13, mod_ui_engine 90341bfb, mod_ui_omarchy 369395db via
hot reloads; host ui-skin/lua/display/saver + mcpd build
pass, ARM audit OK, vcapture (virtual/screen/fb1) + vvideo
(fb1/virtual) smoke OK, Avatar uninterrupted, manifest
131/131.

2026-12-19 Lua scripting expansion (toward all-components-scriptable):
aurora.query allowlist widened to every handler-audited pure-getter verb
(source/audio/amp/cec/clock/display/panel/plat/profile/settings/theme/
ticker/video-mute states etc.); new oa.every(ms,fn) periodic timer
(re-arms on success, drops on error/suspend/reload); live REPL eval —
50 ms pump polls /tmp/oa-lua-eval, runs in the live state at
ui.lua.control>=1 with print capture + model rollback on error,
publishes /tmp/oa-lua-eval.out atomically; exposed as MCP tv_lua_eval.
Also fixed a pre-existing bug: install_api overwrote the aurora.mode
function with an integer field, so aurora.mode() always errored.
Coldfull sets ui.lua.control=1 (activates at next reboot — core caches
config at start; live gate ERR path verified end-to-end via MCP).
omarchy.lua polls source-state/audio-state every 5 s into its system
pane (locals, arms on first paint). Host check-ui-lua covers every/
eval/allowlist additions. Deployed oa-mcpd d1fdfe19, mod_lua
742e271b (clang-formatted), omarchy.lua 4a3babd8, coldfull fcfe2d6e; Avatar
uninterrupted; manifest 131/131. Mode 2 (deferred commands) remains
off in deployed config pending owner decision. Follow-up same
day: scripts/apps also get oa.host() (cpu_pct delta tenths,
mem total/avail + used tenths, load hundredths, uptime_s,
disk_root/buffer tenths; -1 unavailable; cheap procfs/statvfs
reads in lua_skin.c). omarchy.lua system pane now prefers
oa.host() values (cpu/disk lines added) with manual /proc
parsing as fallback, refreshed by the existing 5 s aur poll.
Host check-ui-lua covers oa.host(); deployed mod_lua
a1039f01 + omarchy.lua 6fb50f6d hot (lua started clean, no
error lines), Avatar uninterrupted, manifest 131/131.
Live host-stats smoke rides the post-reboot TODO item.

2026-12-19 poller batch 2 done: runtime msleep→interruptible
patches extended to MHL/VD (2 sites)/VBI (6 sites)/UART get_cmd
in ntkdriver, TCON task in PreInit, CI timer in ntkndpci
(direct-BL where no PLT stub exists). Every vendor poller is now
S-state except _NerveMTask_ (already TASK_INTERRUPTIBLE by API;
D via vendor __kthread_sleep path — documented exception).
Loadavg 19.3 → 2.68 (1-min) settling ~2; zero new oopses; panel
uninterrupted. Also cleared 4 stuck oa-stream test processes
(D/do_exit since the 19:50 direct tests, SIGKILL completed
exit). All patches runtime-only (lost at reboot); persistence
via takeover reapply is the open TODO decision. Own kernel
helpers: all 7 rebuilt with Bootlin GCC 5.4 + PLT objcopy step
(2017.05 tarball in workbench; tree prep adds PHYS_OFFSET
0x02800000 + FUNCTION_TRACER for the 0x200 layout) and verified
insmod/probe/rmmod on-TV; six deployed helpers updated in place,
manifest 131/131.

2026-12-19 PQ poller batch 1 + own kernel modules: runtime
msleep→msleep_interruptible patches extended to OS_SHL helper
(SRC trio/KADC/SCLR), _TVADC_TaskRoutine, _WDT_Task sites — all
flipped D→S; loadavg 19.3 → 7.9 (1-min, settling ~7-8 with 7
vendor pollers left: Nerve/TCON in PreInit, UART/MHL/VD/VBI/
KER_CI_timer in ntkdriver). Also SIGKILLed 4 stuck oa-stream
test processes (D/do_exit since 19:50 tests, −4 load). All seven
own kernel helpers rebuilt with Bootlin GCC 5.4 (tarball restored
to workbench; tree prep +PHYS_OFFSET 0x02800000 +FUNCTION_TRACER
for the 0x200 layout) and verified insmod/probe/rmmod on-TV with
zero new oopses; six deployed helpers updated in place
(peekpoke d9a3cf44, scan e50c0cd8, trace 6f928f9b, drmmaster
867d88b4, dummap 2ad6b633, viu 424a7035; oa-mem f788a652 tested
from staging only). Manifest 131/131. Details in
PQ-MPFW-WAITQUEUE report addenda; persistence of runtime patches
across reboot still an open decision (TODO). Vendor cleanup
assessment same evening: system ~99% idle, only our stack in
userspace; debug shells (DRV_DBG_UART, PQ_SHELL_DBG_TA) already
S/~0 CPU and SIGSTOP cannot stop mid-loop kthreads — left
running; refcount-0 modules (cifs/fusion) declined (autoload
risk vs ~0 benefit). _NerveMTask_
resolved same evening: it was a never-started kthread (creator
never wakes it; utime=stime=0 forever, Anderson@ UDP 5555/5050
discovery agent dormant by design). Added OA_VIU_CALL_WAKE_TASK
to oa-viu (kthread-only wake_up_process by pid, finder via
kallsyms), rebuilt/redeployed oa-viu (cac79849), woke pid 1369:
thread function returned immediately (null PTSOCK handle) and
the task exited cleanly — gone from /proc, loadavg settled
0.93 (runnable floor), zero new oopses, panel uninterrupted.
Manifest 131/131 (tz43). Persistence then wired same evening:
the three pq-msleep patch scripts moved to tools/boot/ (bundle +
manifest), takeover-full.sh reapplies them after the fb wipe
(timeout-wrapped, non-fatal) and wakes _NerveMTask_ after oa-viu
load; idempotent skip verified live. Takes effect at next reboot
(loadavg should start at the ~1 floor); manifest 134/134 (tz44).

2026-12-23 network-mode + suspend-contract deployment STAGED
LOCALLY, not deployed (owner: TV live, hold). Stage dir
/tmp/opencode/netmode-stage (2.4 MB, manifest verified,
max GLIBC 2.17): core 8fbc6ec6, oa-mcpd 93583bcd (explicitly
rebuilt — not in `all`; stale-copy trap caught by strings
audit), mod_power 646bf885, mod_panel 1ffde38f,
mod_ui_omarchy 09915130, mod_app_launch 73a5a00b,
mod_plat 6e3fc0a4. TV current hashes read-only confirmed
(core b1eda5fa, oa-mcpd d1fdfe19, power b05b8a8e, panel
237fecce, ui_omarchy a9f1fe14, app_launch 82e95dbf, plat
5c46f897) — all 7 differ. Commits ec34de87, 68202208,
36f8eec1, 9875000c pushed. Deploy plan + rollback in
stage STAGE-README.md; gate power.network_mode stays 0
until on-TV test passes (NETWORK-MODE-DESIGN report).
Host deploy script openaurora/tools/boot/deploy-netmode.sh
(also copied into the stage dir): dry-run default, --execute
required; backs up current TV files+manifest+conf to
~/tv-backups/netmode-<ts>/ on this host verified against
TV-reported hashes, installs staged set with per-hop hash
checks, --rollback re-installs a backup. Dry-run deploy and
rollback both rc=0 locally; not executed against the TV.
Delta-only revision: per-file hash diff vs TV gates backup/
upload/install in both directions (identical skipped, no-diff
exits untouched); never reboots unless --reboot forced,
--restart-oa uses supervise reload-suite instead. Dry-runs
verified: full deploy diff (7), identical rollback (no-op),
single-file rollback (mod_power only).

2026-12-23 network-mode + suspend-contract DEPLOYED and on-TV
tested (owner-present). Deployed: core 8fbc6ec6, oa-mcpd
93583bcd, mod_power e512a100 (rebuilt with -pthread -ldl after
on-TV --check caught undefined pthread/dl symbols — Makefile
rule fixed), mod_panel 1ffde38f, mod_ui_omarchy 09915130,
mod_app_launch 73a5a00b, mod_plat 6e3fc0a4; TV manifest fully
verified, --check PASSED. Host backups
~/tv-backups/netmode-20261223-200531 + …-200833.
Incidents: (1) streamed install mode 600 stripped core +x ->
exec 127 at reload-suite -> watchdog reboot -> gate stock
(oa_fail=1); recovered chmod 755 + oa_fail:=0 + reboot -f
(stock ignores plain reboot); script now chmods 755/644.
(2) conf append lost under reboot -f without sync — append+sync;
core parses conf at start, gate changes need core relaunch.
Gate power.network_mode=1 live (synced in TV coldfull conf).
Tests PASS: x10 entry/exit (owner saw panel cycle), ssh/
telnet/ping/MCP live in mode, key/WoL/ssh wakes, RAM standby
+ WoL same-boot resume (boot_id unchanged) with correct
picture. Details: NETWORK-MODE-DESIGN-2026-12-23.md.

2026-12-23 PASSIVE suspend-contract assertion test landed
(tests/passive_suspend.c, `make check-passive-suspend` wired
into check): settings/service_db/channels/epg/i18n/
audio_curve each in a fresh host assert zero owned timers
after start and unchanged counts across suspend/resume —
all pass. Daemon audit same day: userspace all ours except
init, owner-kept dropbear, stock udhcpc under our
oa-udhcpc.sh wrappers; no stock aurora/appmgr/privserver.
Owner constraint: avoid reboots; work offline/host-side.

2026-12-23 DHCP takeover verified complete: oa-keepalive
already drives our oa-dhcp (init-reboot REQUEST + bound
script) for acquire/renew; no stock udhcpc process runs.
The two lingering `oa-udhcpc.sh bound` shells were our own
script's linkstat fifo writers blocked in open() (no reader
in native mode, ppid=1 orphans). Fixed: timeout-guarded fifo
write (timeout -t 1), deployed (956d4cba, manifest line
updated; only TV-local coldfull.conf diverges from bundle
manifest, by design), orphans killed. Live renew forced via
expiry-file manipulation (no reboot): keepalive re-ACKed
same IP 192.168.178.87, new expiry +864000s, routes/DNS/info
refreshed, ssh uninterrupted, no new lingering shells
afterwards. Remaining stock userspace: init + dropbear only.

2026-12-23 dropbear moved into the bundle (owner lifted the
keep-exception for management by explicit decision). Facts:
the /conf/remotelf/dropbear binary was already our self-built
dropbear 2024.86 static ARM (sha256 058e7446…, source
artifacts/workbench/dropbear-2024.86) — provenance ours; only
the location/management was remotelf. Moved: binary +
hostkey copies now in /buffer/openaurora/ (keys cp'd TV-side,
never left the set), oa-keepalive DROPBEAR/HK_* prefer bundle
paths with remotelf fallback, Makefile bundle target
hash-pinned (058e7446) and included in bundle+manifest.
Live-tested without reboot: alt-port 2222 key-auth OK with
bundle binary/key; keepalive redeployed via tmp+mv and
restarted (pid 22140); old :22 listener killed, ours
relaunched from /buffer/openaurora/dropbear (pid 22212)
within one loop; RSA/ED25519 host fingerprints unchanged
(AMbpLKVU…, /iTyV5rs…). TV manifest updated (oa-keepalive.sh
6ee99599 + dropbear line); only TV-local coldfull.conf
diverges from bundle manifest, by design. Backup of previous
keepalive: ~/tv-backups/oa-keepalive-pre-dropbear-move.sh.
Remaining stock userspace after this: init only.

2026-12-23 PID1-replacement investigation: BLOCKED by the
signed RO rootfs. Kernel cmdline: root=/dev/ubiblock0_0
rootfstype=squashfs ro, init=/init -> bin/busybox (PID1 =
busybox init; /etc/inittab 92B: sysinit=/etc/rc.local +
respawn cttyhack login, no login process observed live).
Only PID1 can execve itself and busybox init never does;
bind mounts can't affect the already-parsing PID1; kexec/
pid-ns tricks violate the signed-chain rule or are cosmetic.
Replacing /init or busybox means patching signed fs0/ap0 —
prohibited by standing owner rule (AGENTS.md recovery
section) and impossible to re-sign. PID1's live role in
native mode is vestigial: ran rc.local sysinit (stock
bring-up incl. our /conf boot hook diversion to supervise)
and reaps orphans. Full userspace audit 2026-12-23: PID1
init is the sole stock-named process; all other daemons
ours. Literal PID1 replacement needs an owner decision to
amend the signed-chain constraint (brick risk, USB recovery
only) — not attempted.

2026-12-23 owner decision on the above: "if the binary is
signed, we don't touch it" — PID1 busybox init on the signed
RO rootfs is a permanent accepted exception (like the signed
chain itself). Takeover is complete within that constraint:
every daemon that can be ours without patching signed
artifacts is ours; PID1 only ran the sysinit rc.local whose
path diverts into our /conf hook -> oa-supervise, and reaps
orphans. Do not revisit PID1 replacement unless the owner
explicitly reopens the signed-chain rule.

2026-12-23 dropbear now serves SFTP/scp: rebuilt our
dropbear 2024.86 static musl with localoptions.h
SFTPSERVER_PATH=/buffer/openaurora/sftp-server (6cdd4c39,
pre-SFTP build kept as dropbear.pre-sftp-058e7446) +
OpenSSH portable 9.9p2 sftp-server static musl (432d2028,
built against static OpenSSL 3.0.15, LIBS=-latomic) in the
bundle. Makefile pins both hashes and includes them in
bundle+manifest. Live-tested: alt-port 2222 sftp put/get +
scp upload OK; promoted to bundle dropbear, listener
restarted by keepalive (pid 26232), port-22 sftp get (4.3MB
log) + scp download verified, ED25519 fingerprint unchanged.
Legacy scp -O then also closed: dropbear rebuilt with
DEFAULT_ROOT_PATH/DEFAULT_PATH=/buffer/openaurora:/usr/bin:/bin
(e295565c; 6cdd4c39 kept as dropbear.pre-path-6cdd4c39) +
OpenSSH scp static musl in bundle (240cab23). Live-tested:
scp -O upload+download OK on :22, fingerprint unchanged.
TV manifest updated (only TV-local coldfull.conf diverges,
by design).

2026-12-25 STBC resume-wedge mitigation deployed: pattern
quantified (2/5 suspends lost in kernel resume, watchdog
reboot recovery; report STBC-RESUME-WEDGE-2026-12-25).
oa-wdtfeed beats are now alarm-bounded (5s write timeout,
close+reopen on wedge) and the MCU watchdog window raised
10s->30s at all launch sites. Deployed oa-wdtfeed 33450e16
+ takeover-full/run-aurora/oa-service-restart scripts
(backups ~/tv-backups/wdtfix-20261225/); feeder restarted
live at 30s; first post-fix suspend+WoL cycle resumed
same-boot clean. UPDATE 2026-12-27: drain patch REVERTED
permanently — discriminating test (fresh boot, orig insn,
reapply removed): cycle#1 IR resume OK, cycle#2 reboot,
identical to patched behaviour. Cycle-2 wedge is
pre-existing kernel state (first resume after boot always
works; second suspend always loses, per oa-full segments
SRS/SRS/SR). Patch neither caused nor cured it; removed
from boot loop repo+TV (script kept for reference).
Feeder bounded-write mitigation retained. Live /proc/kallsyms saved to
artifacts/workbench/kernel/kallsyms-live.txt (VA base
0x80000000; ipc_send_and_wait_reply @0x803c7470) for the
continuing offline RE if losses persist — those wedge
before userspace runs, feeder fix cannot help them.
Resume black-rectangle artifact (top-left quadrant ~2s,
owner-visible): unlocked scaler window during relock gap
after display first frame. Fixed in mod_source (8e05400c,
deployed+activated): m_suspend hides video plane, watcher
re-shows post-relock. Owner visual confirm pending next
natural resume. Also: oa-mcpd found dead after one
same-boot resume (manually restarted; root cause TBD).
