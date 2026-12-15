#!/usr/bin/env python3
"""Offline Omarchy UI drive under qemu-arm-static (no TV, no fbdev).

Stages the acceptance bundle + mod_sim_display, boots the real ARM
openaurora core under qemu with a minimal config (sim_display +
ui_engine + ui_omarchy), injects keys via the `emit-key` control
command (internal RC ids: Up=20 Left=21 Right=22 Down=19 OK=53
Exit=10 Menu=48), captures presented frames (raw 1920x1080 RGBA),
and converts the last frame to PNG when PIL is available.

Usage: qemu-omarchy-drive.py [--stage DIR] [--keys 22,22,20,...]
       [--hold-ms N] [--keep-frame-prefix] [--root DIR]
       [--expect-intro] [--expect-intro-done]
Env: OA_QEMU_STAGE, OA_QEMU_KEYS, OA_QEMU_HOLD_MS, OA_QEMU_ROOT.
The wallpaper intro helper (oa-introplay) runs under the same qemu root
with oa-mockdev preloaded, so boot skip -> intro -> home is exercised
offline; --expect-intro(-done) asserts the UI transparent-canvas intro
and clean EOS/return to the still wallpaper.
Exit 0 iff at least one frame was captured and the host exited cleanly.
"""
import argparse, os, re, shutil, socket, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))  # openaurora/
REPO = os.path.dirname(ROOT)
BUNDLE = os.path.join(ROOT, "build-tv-v3/acceptance-replacement")
HOST = os.path.join(ROOT, "build-tv-v3/openaurora")
INTROPLAY = os.path.join(ROOT, "build-tv-v3/oa-introplay")
MOCKDEV = os.path.join(ROOT, "build-tv-v3/oa-mockdev.so")
ROOTFS = os.path.join(REPO, "artifacts/workbench/rootfs/root")
TVROOT_JAIL = "/tmp/opencode/tvroot-jail"
TVROOT_STOCK = "/tmp/opencode/tvroot-stock"


def has_vendor_libs(root):
    return os.path.exists(os.path.join(root, "vendor/lib/gstreamer"))


def pick_root(arg):
    if arg:
        return os.path.abspath(arg)
    env = os.environ.get("OA_QEMU_ROOT")
    if env:
        return os.path.abspath(env)
    for cand in (TVROOT_JAIL, TVROOT_STOCK):
        if has_vendor_libs(cand):
            return cand
    # Minimal symlink overlay matching ensure_sysroot(): the vendor
    # GStreamer/OMX libs live beside rootfs/root, not inside it.
    overlay = "/tmp/opencode/qemu-ui-root"
    if not has_vendor_libs(overlay):
        os.makedirs(overlay, exist_ok=True)
        for name in ("bin", "lib", "etc", "mtd_apexe", "usr", "sbin"):
            src = os.path.join(ROOTFS, name)
            dst = os.path.join(overlay, name)
            if os.path.exists(src) and not os.path.lexists(dst):
                os.symlink(src, dst)
        for name in ("vendor", "vendor2"):
            src = os.path.join(REPO, "artifacts/workbench/rootfs", name)
            dst = os.path.join(overlay, name)
            if os.path.exists(src) and not os.path.lexists(dst):
                os.symlink(src, dst)
    return overlay


def stage(stage_dir):
    if not os.path.isdir(BUNDLE):
        sys.exit(f"missing bundle {BUNDLE} (build full-replacement-bundle first)")
    sim = os.path.join(ROOT, "build-tv-v3/tests/mod_sim_display.so")
    if not os.path.exists(sim):
        r = subprocess.run(
            ["make", "TARGET=tv", "BUILD=build-tv-v3",
             "CC=../artifacts/workbench/gcc-arm-10.2-2020.11-x86_64-arm-none-linux-gnueabihf/bin/arm-none-linux-gnueabihf-gcc",
             "build-tv-v3/tests/mod_sim_display.so"],
            cwd=ROOT, capture_output=True, text=True)
        if r.returncode != 0:
            sys.exit("building mod_sim_display failed:\n" + r.stdout + r.stderr)
    if os.path.isdir(stage_dir):
        shutil.rmtree(stage_dir)
    os.makedirs(stage_dir)
    for name in ("modules", "ui", "menus", "lua"):
        src = os.path.join(BUNDLE, name)
        if os.path.isdir(src):
            shutil.copytree(src, os.path.join(stage_dir, name))
    shutil.copy(sim, os.path.join(stage_dir, "modules/mod_sim_display.so"))
    if not os.path.exists(INTROPLAY):
        sys.exit(f"missing {INTROPLAY} (build full-replacement-bundle first)")
    shutil.copy(INTROPLAY, os.path.join(stage_dir, "oa-introplay"))
    os.chmod(os.path.join(stage_dir, "oa-introplay"), 0o755)
    ui = os.path.join(stage_dir, "ui")
    conf = f"""ui.skin = omarchy
ui.dir = {ui}
ui.screen = home
ui.fps = 0
ui.ok_file = {stage_dir}/ready
ui.text = 1
ui.omarchy.font_index = {ui}/mono_font_index.txt
ui.omarchy.font_pack = {ui}/mono_font.bin
ui.omarchy.font = 1
ui.omarchy.title_font = 2
ui.omarchy.small_font = 0
ui_menu.file = {stage_dir}/menus/sub_launcher.json
display.width = 1920
display.height = 1080
"""
    with open(os.path.join(stage_dir, "config"), "w") as f:
        f.write(conf)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--stage", default=os.environ.get(
        "OA_QEMU_STAGE", "/tmp/opencode/qemu-omarchy-stage"))
    ap.add_argument("--keys", default=os.environ.get("OA_QEMU_KEYS", ""),
                    help="comma-separated internal RC key ids")
    ap.add_argument("--hold-ms", type=int,
                    default=int(os.environ.get("OA_QEMU_HOLD_MS", "350")))
    ap.add_argument("--keep-frame-prefix", action="store_true")
    ap.add_argument("--root", default=None,
                    help="qemu sysroot (default jail/stock tvroot if present, else rootfs)")
    ap.add_argument("--expect-intro", action="store_true",
                    help="require the wallpaper intro child/DRM plane ioctls")
    ap.add_argument("--expect-intro-done", action="store_true",
                    help="also require intro EOS, status=0 and opaque still wallpaper")
    a = ap.parse_args()
    if not os.path.exists(HOST):
        sys.exit(f"missing core binary {HOST}")
    if not os.path.exists(MOCKDEV):
        sys.exit(f"missing mock {MOCKDEV}")
    rootfs = pick_root(a.root)
    if not has_vendor_libs(rootfs):
        sys.exit(f"qemu root {rootfs} lacks vendor libs (run qemu-firmware-harness.py first)")
    stage(a.stage)
    sock = os.path.join(a.stage, "control")
    framep = os.path.join(a.stage, "frame")
    mocklog = os.path.join(a.stage, "mockdev.log")
    try:
        os.unlink(mocklog)
    except FileNotFoundError:
        pass
    env = dict(
        os.environ,
        OA_NAV_CAPTURE=framep,
        QEMU_LD_PREFIX=rootfs,
        OA_INTROPLAY=os.path.join(a.stage, "oa-introplay"),
        LD_PRELOAD=MOCKDEV,
        OA_MOCKDEV="1",
        OA_MOCKDEV_LOG=mocklog,
        LD_LIBRARY_PATH="/vendor/lib:/vendor/lib/gstreamer:/lib",
        GST_PLUGIN_PATH="/vendor/lib/gstreamer/gstreamer-1.0:"
                       "/vendor/lib/gstreamer/gstreamer-1.0_ext",
        GST_OMX_CONFIG_DIR="/vendor",
        GST_REGISTRY=os.path.join(a.stage, "gstreg.bin"),
    )
    logf = open(os.path.join(a.stage, "log"), "w")
    p = subprocess.Popen(
        ["qemu-arm-static", "-L", rootfs, HOST,
         "--modules", os.path.join(a.stage, "modules"),
         "--config", os.path.join(a.stage, "config"),
         "--sock", sock, "--log", "2"],
        env=env, stdout=logf, stderr=subprocess.STDOUT)
    rc = 1
    try:
        for _ in range(200):
            if os.path.exists(sock):
                break
            time.sleep(0.05)
        s = socket.socket(socket.AF_UNIX)
        s.settimeout(10)
        s.connect(sock)

        def cmd(text):
            s.sendall((text + "\n").encode())
            data = b""
            while not data.endswith(b"\n"):
                chunk = s.recv(4096)
                if not chunk:
                    break
                data += chunk
            return data.decode().strip()

        for m in ("sim_display", "ui_engine", "ui_omarchy"):
            for verb in ("load", "start"):
                r = cmd(f"{verb} {m}")
                assert r.startswith("ok"), (verb, m, r)
        for _ in range(100):
            if os.path.exists(framep + ".0"):
                break
            time.sleep(0.05)
        assert os.path.exists(framep + ".0"), "no initial frame"
        keys = [int(k) for k in a.keys.split(",") if k.strip()]
        for code in keys:
            r = cmd(f"emit-key {code}")
            assert r == "ok", (code, r)
            time.sleep(a.hold_ms / 1000.0)
        if keys:
            time.sleep(0.8)
        if a.expect_intro_done:
            # Wait for the helper EOS log line plus the 250ms done-watch
            # still repaint before quitting.
            deadline = time.time() + 25.0
            while time.time() < deadline:
                try:
                    txt = open(os.path.join(a.stage, "log")).read()
                except OSError:
                    txt = ""
                if "player done status=" in txt:
                    break
                time.sleep(0.1)
            time.sleep(0.8)
        print(cmd("quit"))
        s.close()
        rc = 0
    finally:
        try:
            p.wait(timeout=10)
        except subprocess.TimeoutExpired:
            p.kill()
            p.wait()
            rc = 1
        logf.close()
    frames = sorted(
        (f for f in os.listdir(a.stage)
         if f.startswith("frame.") and f[6:].isdigit()),
        key=lambda f: int(f[6:]))
    print(f"host exit {p.returncode}, frames {len(frames)}")
    try:
        ui_log = open(os.path.join(a.stage, "log")).read()
    except OSError:
        ui_log = ""
    try:
        mlog = open(mocklog).read()
    except OSError:
        mlog = ""
    dps = mlog.count("DP_SOURCE")
    alpha_stats = []
    for f in frames:
        try:
            data = open(os.path.join(a.stage, f), "rb").read()
        except OSError:
            continue
        a0 = data[3::4].count(0)
        a255 = len(data) // 4 - a0
        alpha_stats.append((f, a0, a255))
    transparent_ui = any(a0 > 0 and a255 > 0 for _, a0, a255 in alpha_stats)
    last_opaque = bool(alpha_stats) and alpha_stats[-1][1] == 0
    mdone = re.search(r"done frames=(\d+)", ui_log)
    print(f"intro: playing={'intro: playing' in ui_log} "
          f"start_failed={'intro: start failed' in ui_log} "
          f"dp_source={dps} transparent_ui={transparent_ui} "
          f"last_opaque={last_opaque} "
          f"done_frames={mdone.group(1) if mdone else '-'} "
          f"player_ok={'player done status=0 quit=0' in ui_log}")
    if a.expect_intro or a.expect_intro_done:
        if ("intro: playing" not in ui_log or dps <= 0 or
                not transparent_ui):
            print("ERROR: intro did not play through the UI", file=sys.stderr)
            rc = 1
    if a.expect_intro_done:
        if (not mdone or "player done status=0 quit=0" not in ui_log or
                not last_opaque):
            print("ERROR: intro did not finish cleanly / restore the still",
                  file=sys.stderr)
            rc = 1
    if frames and rc == 0:
        # Non-blank check: last frame must not be a single flat colour.
        data = open(os.path.join(a.stage, frames[-1]), "rb").read()
        if len(set(data[::4096])) > 1:
            try:
                from PIL import Image
                im = Image.frombytes("RGBA", (1920, 1080), data)
                im.save(os.path.join(a.stage, "last.png"))
                print("wrote last.png")
            except ImportError:
                print("last frame raw only (PIL missing)")
        else:
            print("ERROR: last frame is flat/blank", file=sys.stderr)
            rc = 1
    else:
        rc = 1
    if not a.keep_frame_prefix:
        for f in frames:
            try:
                os.unlink(os.path.join(a.stage, f))
            except OSError:
                pass
    print("stage:", a.stage)
    return rc


if __name__ == "__main__":
    sys.exit(main())
