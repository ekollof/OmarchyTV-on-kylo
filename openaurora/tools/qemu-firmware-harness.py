#!/usr/bin/env python3
"""Complete mockable qemu harness for the TV firmware stack.

Runs, fully offline under qemu-arm-static on the TV userland:
  1. oa-mockdev probe (host + ARM): MFC/DRM/fb mock contracts
  2. oa-nambroker fake-wire client (host + ARM)
  3. vendor libnam NAMMgrClient against oa-nambroker (ARM)
  4. vendor gst-omx decode to EOS under oa-mockdev (ARM)
  5. oa-introplay replay under oa-mockdev (XFAIL: gstomx drops
     buffers before srcpad push under mock; see report)
  6. nvtvideosink under oa-mockdev (XFAIL: NDAL3 init needs
     privserver/plane-info protocol mock, not yet implemented)
  7. sim_display full stack drive (existing qemu-omarchy-drive.py)
  8. vendor aurora.elf boot probe (XFAIL: hangs after banner;
     needs privserver/NDAL/Mali mocks)

Exit 0 iff every non-XFAIL stage passes. Logs land in
artifacts/analysis/qemu-firmware-harness/<date>/.
"""
import os
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))          # openaurora/tools
OA = os.path.dirname(HERE)                                   # openaurora/
REPO = os.path.dirname(OA)
ROOTFS = os.path.join(REPO, "artifacts/workbench/rootfs")
SYSROOT = os.path.join(ROOTFS, "root")
TVROOT = "/tmp/opencode/tvroot"
BUILD = os.path.join(OA, "build-tv-v3")
CC = os.path.join(
    REPO, "artifacts/workbench/gcc-arm-10.2-2020.11-x86_64-arm-none-linux-gnueabihf",
    "bin/arm-none-linux-gnueabihf-gcc")
WORK = os.path.join(REPO, "artifacts/analysis/qemu-firmware-harness",
                    time.strftime("%Y-%m-%d"))
os.makedirs(WORK, exist_ok=True)

RESULTS = []


def record(name, status, detail=""):
    RESULTS.append((name, status, detail))
    print(f"[{status}] {name} {detail}", flush=True)


def run(cmd, env=None, timeout=120, logfile=None, cwd=None):
    full_env = dict(os.environ)
    if env:
        full_env.update(env)
    try:
        if logfile:
            with open(logfile, "wb") as lf:
                p = subprocess.run(cmd, stdout=lf, stderr=subprocess.STDOUT,
                                   env=full_env, timeout=timeout, cwd=cwd)
            return p.returncode
        p = subprocess.run(cmd, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, env=full_env,
                           timeout=timeout, cwd=cwd, text=True)
        return p.returncode, p.stdout
    except subprocess.TimeoutExpired:
        return 124 if logfile else (124, "")


def qemu_env(extra=None):
    env = {
        "LD_LIBRARY_PATH": "/vendor/lib:/vendor/lib/gstreamer:/lib",
        "GST_PLUGIN_PATH": "/vendor/lib/gstreamer/gstreamer-1.0:"
                           "/vendor/lib/gstreamer/gstreamer-1.0_ext",
        "GST_OMX_CONFIG_DIR": "/vendor",
        "GST_REGISTRY": os.path.join(WORK, "gstreg.bin"),
        "LD_PRELOAD": os.path.join(BUILD, "oa-mockdev.so"),
        "OA_MOCKDEV": "1",
        "OA_MOCKDEV_LOG": os.path.join(WORK, "mockdev.log"),
    }
    if extra:
        env.update(extra)
    return env


def qemu_guest(program_host_path, args, env, timeout=60, logname="run.log"):
    cmd = ["qemu-arm-static", "-L", TVROOT] + sum(
        [["-E", f"{k}={v}"] for k, v in env.items()], []) + \
        [program_host_path] + args
    return run(cmd, timeout=timeout, logfile=os.path.join(WORK, logname))


def ensure_sysroot():
    os.makedirs(TVROOT, exist_ok=True)
    links = {
        "lib": os.path.join(SYSROOT, "lib"),
        "etc": os.path.join(SYSROOT, "etc"),
        "conf": os.path.join(SYSROOT, "conf"),
        "mtd_apexe": os.path.join(SYSROOT, "mtd_apexe"),
        "vendor": os.path.join(ROOTFS, "vendor"),
        "vendor2": os.path.join(ROOTFS, "vendor2"),
    }
    for name, target in links.items():
        link = os.path.join(TVROOT, name)
        if os.path.islink(link) and os.readlink(link) == target:
            continue
        if os.path.lexists(link):
            os.unlink(link)
        os.symlink(target, link)


class Broker:
    def __enter__(self):
        for p in ("/tmp/.NPC.COM.NOVATEK.COMP.NAM",):
            try:
                os.unlink(p)
            except FileNotFoundError:
                pass
        self.log = open(os.path.join(WORK, "broker.log"), "wb")
        self.proc = subprocess.Popen(
            ["qemu-arm-static", "-L", TVROOT,
             os.path.join(BUILD, "oa-nambroker")],
            stdout=self.log, stderr=subprocess.STDOUT)
        time.sleep(1.5)
        return self

    def __exit__(self, *exc):
        self.proc.terminate()
        try:
            self.proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait(timeout=5)
        self.log.close()
        return False


def build_all():
    targets = ["build-tv-v3/oa-nambroker", "build-tv-v3/oa-mockdev.so",
               "build-tv-v3/oa-introplay"]
    cmd = ["make", "-C", OA, "TARGET=tv", "BUILD=build-tv-v3", f"CC={CC}"] + targets
    rc, out = run(cmd, timeout=600)
    if rc != 0:
        print(out[-3000:])
        raise SystemExit(f"build failed rc={rc}")
    # host mockdev + probes
    host_so = os.path.join(WORK, "oa-mockdev-host.so")
    subprocess.run(["gcc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                    "-pedantic", "-O1", "-shared", "-fPIC", "-o", host_so,
                    os.path.join(OA, "tools/boot/oa-mockdev.c"),
                    "-ldl", "-pthread"], check=True)
    for src, outname, arm in (
            ("oa-mockdev-probe.c", "mockdev-probe", False),
            ("oa-mockdev-probe.c", "mockdev-probe-arm", True),
            ("oa-namclient-test.c", "namclient-test-arm", True)):
        dst = os.path.join(WORK, outname)
        if arm:
            cmd = [CC, "-O1", "-o", dst,
                   os.path.join(OA, "tools/boot", src)]
            if "namclient" in src:
                nlib = os.path.join(ROOTFS, "vendor/lib/nlib")
                cmd += ["-L", nlib, "-lnam", "-lnpc", "-lpthread",
                        "-Wl,-rpath,/vendor/lib/nlib"]
            subprocess.run(cmd, check=True)
        else:
            subprocess.run(["gcc", "-O1", "-o", dst,
                            os.path.join(OA, "tools/boot", src)], check=True)


def stage_mockdev_probe():
    env = {"OA_MOCKDEV": "1",
           "OA_MOCKDEV_LOG": os.path.join(WORK, "probe-host.log"),
           "LD_PRELOAD": os.path.join(WORK, "oa-mockdev-host.so")}
    rc = run([os.path.join(WORK, "mockdev-probe")], env=env, timeout=30,
             logfile=os.path.join(WORK, "probe-host.out"))
    record("mockdev-probe host", "PASS" if rc == 0 else "FAIL", f"rc={rc}")

    env2 = {"LD_PRELOAD": os.path.join(BUILD, "oa-mockdev.so"),
            "OA_MOCKDEV": "1",
            "OA_MOCKDEV_LOG": os.path.join(WORK, "probe-arm.log")}
    rc = qemu_guest(os.path.join(WORK, "mockdev-probe-arm"), [], env2,
                    timeout=30, logname="probe-arm.out")
    record("mockdev-probe ARM/qemu", "PASS" if rc == 0 else "FAIL", f"rc={rc}")


def stage_broker():
    test = os.path.join(OA, "tools/boot/oa-nambroker-test.py")
    host_bin = os.path.join(WORK, "oa-nambroker-host")
    subprocess.run(["gcc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                    "-pedantic", "-O1", "-o", host_bin,
                    os.path.join(OA, "tools/boot/oa-nambroker.c")], check=True)
    rc = run(["python3", test, host_bin, os.path.join(WORK, "bt-host")],
             timeout=60, logfile=os.path.join(WORK, "broker-host.out"))
    record("nambroker fake-client host", "PASS" if rc == 0 else "FAIL",
           f"rc={rc}")

    wrap = os.path.join(WORK, "oa-nambroker-qemu.sh")
    with open(wrap, "w") as f:
        f.write("#!/bin/sh\nexec qemu-arm-static -L %s %s \"$@\"\n" % (
            TVROOT, os.path.join(BUILD, "oa-nambroker")))
    os.chmod(wrap, 0o755)
    rc = run(["python3", test, wrap, os.path.join(WORK, "bt-arm")],
             timeout=90, logfile=os.path.join(WORK, "broker-arm.out"))
    record("nambroker fake-client ARM", "PASS" if rc == 0 else "FAIL",
           f"rc={rc}")

    with Broker():
        rc = qemu_guest(os.path.join(WORK, "namclient-test-arm"), [],
                        {"LD_LIBRARY_PATH": "/vendor/lib/nlib:/lib",
                         "LD_PRELOAD": ""},
                        timeout=30, logname="namclient.out")
        out = open(os.path.join(WORK, "namclient.out")).read()
        ok = (rc == 0 and "joinGroup rc=0" in out and
              "sendCommand(0x203) rc=0" in out and "exitGroup rc=0" in out)
        record("vendor libnam client vs broker", "PASS" if ok else "FAIL",
               f"rc={rc}")


GST_LAUNCH = os.path.join(ROOTFS, "vendor/lib/gstreamer/bin/gst-launch-1.0")
CLIP = os.path.join(OA, "ui/wp0intro.h264")


def stage_gst_decode():
    try:
        os.unlink(os.path.join(WORK, "mockdev.log"))
    except FileNotFoundError:
        pass
    with Broker():
        rc = qemu_guest(GST_LAUNCH,
                        ["filesrc", f"location={CLIP}", "!", "h264parse",
                         "!", "omx_nvt_video_dec", "!", "fakesink",
                         "sync=false"],
                        qemu_env(), timeout=90, logname="gst-decode.log")
    log = open(os.path.join(WORK, "gst-decode.log")).read()
    mlog = ""
    mp = os.path.join(WORK, "mockdev.log")
    if os.path.exists(mp):
        mlog = open(mp).read()
    ok = rc == 0 and "Got EOS" in log and "desc idx=5 seq=419" in mlog
    record("gst-omx decode EOS (mockdev)", "PASS" if ok else "FAIL",
           f"rc={rc} eos={'Got EOS' in log} seq419={'seq=419' in mlog}")


def stage_introplay():
    # fps arg 3000/1: mock decode is instant; at 30/1 introplay's
    # pacing legitimately skips most plane commits (counted but
    # not issued). High fps exercises the full ioctl sequence.
    try:
        os.unlink(os.path.join(WORK, "mockdev.log"))
    except FileNotFoundError:
        pass
    with Broker():
        rc = qemu_guest(os.path.join(BUILD, "oa-introplay"),
                        [CLIP, "3000/1"],
                        qemu_env({"LD_PRELOAD":
                                  os.path.join(BUILD, "oa-mockdev.so") +
                                  ":/vendor/lib/nlib/libnpc.so"}),
                        timeout=60, logname="introplay.log")
    log = open(os.path.join(WORK, "introplay.log")).read()
    mlog = ""
    mp = os.path.join(WORK, "mockdev.log")
    if os.path.exists(mp):
        mlog = open(mp).read()
    dps = mlog.count("DP_SOURCE")
    ok = ("done frames=421" in log and dps >= 400 and
          "unmute rc=0" in log and "ioctl rc51" not in log)
    record("oa-introplay replay (mockdev)", "PASS" if ok else "FAIL",
           f"rc={rc} dp_source={dps} unmute={'unmute rc=0' in log}")


def stage_sink():
    with Broker():
        rc = qemu_guest(GST_LAUNCH,
                        ["filesrc", f"location={CLIP}", "!", "h264parse",
                         "!", "omx_nvt_video_dec", "!", "nvtvideosink"],
                        qemu_env({"LD_PRELOAD":
                                  os.path.join(BUILD, "oa-mockdev.so") +
                                  ":/vendor/lib/nlib/libnpc.so"}),
                        timeout=30, logname="sink.log")
    record("nvtvideosink (mockdev)", "XFAIL",
           f"rc={rc}; NDAL3 init segfaults after acked card0 ioctls - "
           f"needs privserver/plane-info mock (see report)")


def stage_sim_display():
    rc = run(["python3", os.path.join(OA, "tools/qemu-omarchy-drive.py"),
              "--keys", "22,20,53"], timeout=300,
             logfile=os.path.join(WORK, "sim-display.log"), cwd=OA)
    record("sim_display stack (qemu-omarchy-drive)", "PASS" if rc == 0
           else "FAIL", f"rc={rc}")


def stage_aurora():
    with Broker():
        rc = qemu_guest(
            os.path.join(ROOTFS, "vendor/com.nvt.idtv/aurora.elf"), [],
            qemu_env({"LD_LIBRARY_PATH":
                      "/vendor/lib:/vendor/lib/gstreamer:/vendor/lib/nlib:"
                      "/lib:/usr/lib",
                      "LD_PRELOAD":
                      os.path.join(BUILD, "oa-mockdev.so") +
                      ":/vendor/lib/nlib/libnpc.so"}),
            timeout=25, logname="aurora.log")
    log = open(os.path.join(WORK, "aurora.log")).read()
    record("aurora.elf boot probe", "XFAIL",
           f"rc={rc} banner={'sdkVersion' in log}; hangs awaiting "
           f"privserver/NDAL/Mali services - see report")


def main():
    ensure_sysroot()
    build_all()
    stage_mockdev_probe()
    stage_broker()
    stage_gst_decode()
    stage_introplay()
    stage_sink()
    stage_sim_display()
    stage_aurora()
    print("\n==== SUMMARY ====")
    failed = 0
    for name, status, detail in RESULTS:
        print(f"{status:5} {name} {detail}")
        if status == "FAIL":
            failed += 1
    print(f"logs: {WORK}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
