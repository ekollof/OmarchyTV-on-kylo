#!/usr/bin/env python3
"""Offline Omarchy UI drive under qemu-arm-static (no TV, no fbdev).

Stages the acceptance bundle + mod_sim_display, boots the real ARM
openaurora core under qemu with a minimal config (sim_display +
ui_engine + ui_omarchy), injects keys via the `emit-key` control
command (internal RC ids: Up=20 Left=21 Right=22 Down=19 OK=53
Exit=10 Menu=48), captures presented frames (raw 1920x1080 RGBA),
and converts the last frame to PNG when PIL is available.

Usage: qemu-omarchy-drive.py [--stage DIR] [--keys 22,22,20,...]
       [--hold-ms N] [--keep-frame-prefix]
Env: OA_QEMU_STAGE, OA_QEMU_KEYS, OA_QEMU_HOLD_MS.
Exit 0 iff at least one frame was captured and the host exited cleanly.
"""
import argparse, os, shutil, socket, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))  # openaurora/
REPO = os.path.dirname(ROOT)
BUNDLE = os.path.join(ROOT, "build-tv-v3/acceptance-replacement")
HOST = os.path.join(ROOT, "build-tv-v3/openaurora")
ROOTFS = os.path.join(REPO, "artifacts/workbench/rootfs/root")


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
    a = ap.parse_args()
    if not os.path.exists(HOST):
        sys.exit(f"missing core binary {HOST}")
    stage(a.stage)
    sock = os.path.join(a.stage, "control")
    framep = os.path.join(a.stage, "frame")
    env = dict(os.environ, OA_NAV_CAPTURE=framep)
    logf = open(os.path.join(a.stage, "log"), "w")
    p = subprocess.Popen(
        ["qemu-arm-static", "-L", ROOTFS, HOST,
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
    print("stage:", a.stage)
    return rc


if __name__ == "__main__":
    sys.exit(main())
