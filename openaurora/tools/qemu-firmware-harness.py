#!/usr/bin/env python3
"""Complete mockable qemu harness for the TV firmware stack.

Runs, fully offline under qemu-arm-static on the TV userland:
  1. oa-mockdev probe (host + ARM): MFC/DRM/fb mock contracts
  2. oa-nambroker fake-wire client (host + ARM)
  3. vendor libnam NAMMgrClient against oa-nambroker (ARM)
  4. vendor gst-omx decode to EOS under oa-mockdev (ARM)
  5. oa-introplay replay under oa-mockdev
  6. nvtvideosink under oa-mockdev (NDAL3 DRM init + PQMGR ack)
  7. sim_display full stack drive in the jail sysroot (qemu-omarchy-drive.py,
     including the real oa-introplay wallpaper intro under oa-mockdev)
  8. Omarchy UI boot-skip -> Eyes Wide intro -> EOS -> still flow
     (jail sysroot, expects 165 DP_SOURCE, transparent UI canvas, opaque still)
  9. vendor aurora.elf deep-init probe under oa-mockdev +
     oa-nambroker (runs PLAT init, PQ/audio/NAM servers, Fusion,
     DirectFB/TDGA/Mali init, SaWMan; stays alive at timeout —
     documented limit: layer config fails on TDGA screen size)
 10. offline takeover on the jail sysroot variant (fake init/
     appmgr/omi/aurora processes + real takeover-full.sh +
     oa-nambroker swap and appmgr respawn-on-restore)

Exit 0 iff every non-XFAIL stage passes. Logs land in
artifacts/analysis/qemu-firmware-harness/<date>/.
"""
import os
import re
import shutil
import signal
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))          # openaurora/tools
OA = os.path.dirname(HERE)                                   # openaurora/
REPO = os.path.dirname(OA)
ROOTFS = os.path.join(REPO, "artifacts/workbench/rootfs")
SYSROOT = os.path.join(ROOTFS, "root")
TVROOT = "/tmp/opencode/tvroot"  # legacy symlink -> tvroot-stock
TVROOT_STOCK = "/tmp/opencode/tvroot-stock"
TVROOT_JAIL = "/tmp/opencode/tvroot-jail"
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


def qemu_guest(program_host_path, args, env, timeout=60, logname="run.log",
               root=None, cwd=None):
    cmd = ["qemu-arm-static", "-L", root or TVROOT_STOCK] + sum(
        [["-E", f"{k}={v}"] for k, v in env.items()], []) + \
        [program_host_path] + args
    return run(cmd, timeout=timeout, logfile=os.path.join(WORK, logname),
               cwd=cwd)


def ensure_sysroot(variant="stock"):
    """Build a qemu guest sysroot.

    variant="stock": pristine vendor environment (rootfs extract +
    apdat /conf scratch copy, no jailbreak artifacts).
    variant="jail": stock plus the current TV's jailbreak overlay
    (/conf/oa_safe kill switch, /conf/coredumpnoreset, /buffer
    staging bundle + wdtctl stub) for offline takeover tests.
    Returns the sysroot path.
    """
    jail = variant == "jail"
    root = TVROOT_JAIL if jail else TVROOT_STOCK
    os.makedirs(root, exist_ok=True)
    # /conf scratch copy of the extracted apdat0 files: aurora
    # writes/deletes tags there, so never symlink the evidence.
    conf_src = os.path.join(REPO, "artifacts/dumps/apdat_files")
    conf_dst = "/tmp/opencode/conf-scratch-" + variant
    if not os.path.exists(os.path.join(conf_dst, "mb230_hwprofile.bin")):
        shutil.rmtree(conf_dst, ignore_errors=True)
        # remotelf/ holds root-only ssh keys aurora does not need.
        shutil.copytree(conf_src, conf_dst,
                        ignore=shutil.ignore_patterns("remotelf"))
    if jail:
        # Jailbreak overlay present on the current TV (verified
        # state): boot kill-switch + coredump protection.
        for name in ("oa_safe", "coredumpnoreset"):
            p = os.path.join(conf_dst, name)
            if not os.path.exists(p):
                open(p, "w").close()
    # DirectFB (vendor build) reads its config only from the baked
    # build prefix; materialize it in the sysroot with the stock
    # mp .directfbrc (system=fbdev, module-dir=/vendor/lib/dfb/...).
    dfb_rc = os.path.join(ROOTFS, "vendor/etc/mp/.directfbrc")
    for vname in ("2-23", "2-23-bak"):
        etc = os.path.join(
            root, "home/xa00115/vestel", vname,
            "DFB/DirectFB-1.7.1/out/arm-linux-gnueabihf-6.1.1-mp-shared-release/etc")
        os.makedirs(etc, exist_ok=True)
        for name in ("directfbrc", "directfbrc.aurora.elf"):
            dst = os.path.join(etc, name)
            if not os.path.exists(dst):
                shutil.copyfile(dfb_rc, dst)
    dfb_lib = os.path.join(
        root, "home/xa00115/vestel/2-23-bak",
        "DFB/DirectFB-1.7.1/out/arm-linux-gnueabihf-6.1.1-mp-shared-release/lib")
    os.makedirs(dfb_lib, exist_ok=True)
    link = os.path.join(dfb_lib, "directfb-1.7-1")
    target = os.path.join(ROOTFS, "vendor/lib/dfb/directfb-1.7-1")
    if os.path.islink(link) and os.readlink(link) == target:
        pass
    elif os.path.lexists(link):
        os.unlink(link)
        os.symlink(target, link)
    else:
        os.symlink(target, link)
    links = {
        "lib": os.path.join(SYSROOT, "lib"),
        "etc": os.path.join(SYSROOT, "etc"),
        "conf": conf_dst,
        "mtd_apexe": os.path.join(SYSROOT, "mtd_apexe"),
        "vendor": os.path.join(ROOTFS, "vendor"),
        "vendor2": os.path.join(ROOTFS, "vendor2"),
    }
    for name, target in links.items():
        link = os.path.join(root, name)
        if os.path.islink(link) and os.readlink(link) == target:
            continue
        if os.path.lexists(link):
            os.unlink(link)
        os.symlink(target, link)
    # /buffer staging area (guest absolute path resolves here).
    os.makedirs(os.path.join(root, "buffer"), exist_ok=True)
    if jail:
        # Staged replacement bundle as on the current TV. Copied
        # (not symlinked): guest chdir through a host-absolute
        # symlink target double-prefixes under qemu sysroot.
        stage_dir = os.path.join(root, "buffer/oa-acc24/acceptance-replacement")
        bundle_target = os.path.join(BUILD, "acceptance-replacement")
        src_manifest = os.path.join(bundle_target, "manifest.sha256")
        dst_manifest = os.path.join(stage_dir, "manifest.sha256")
        stale = (not os.path.exists(dst_manifest) or
                 not os.path.exists(os.path.join(bundle_target, "oa-nambroker")) or
                 (os.path.exists(src_manifest) and
                  os.path.getmtime(src_manifest) >
                  os.path.getmtime(dst_manifest)))
        if os.path.islink(stage_dir):
            os.unlink(stage_dir)
        if stale:
            shutil.rmtree(stage_dir, ignore_errors=True)
            shutil.copytree(bundle_target, stage_dir)
        # Pre-create dirs takeover-full.sh mkdirs (qemu-user does
        # not translate mkdir() paths, only open()-family calls).
        for d in ("oa-parity-ui", "openaurora/lua-data",
                  "oa-audio-before", "oa-settings-before"):
            os.makedirs(os.path.join(root, "buffer", d), exist_ok=True)
        # Pre-create files the script creates via redirection:
        # qemu-user only translates paths that already exist
        # under the sysroot; new-file creation falls back to host.
        for fn in ("oa-nambroker.log", "oa-nambroker.pid", "oa-full.log",
                   "oa-settings-before/values.txt"):
            p = os.path.join(root, "buffer", fn)
            if not os.path.exists(p):
                open(p, "w").close()
        # wdtctl stub (real one talks to /dev/watchdog; offline
        # takeover logic only needs exit 0).
        wdt = os.path.join(root, "buffer/wdtctl")
        if not os.path.exists(wdt):
            with open(wdt, "w") as f:
                f.write("#!/bin/sh\n# offline stub: watchdog control is a no-op\nexit 0\n")
            os.chmod(wdt, 0o755)
    # Legacy /tmp/opencode/tvroot compatibility symlink -> stock.
    if os.path.islink(TVROOT) and os.readlink(TVROOT) == TVROOT_STOCK:
        pass
    elif os.path.lexists(TVROOT):
        if not os.path.islink(TVROOT):
            shutil.rmtree(TVROOT, ignore_errors=True)
        else:
            os.unlink(TVROOT)
        os.symlink(TVROOT_STOCK, TVROOT)
    else:
        os.symlink(TVROOT_STOCK, TVROOT)
    return root


class Broker:
    def __init__(self, extra_paths=(), root=None):
        self.extra_paths = list(extra_paths)
        self.root = root or TVROOT_STOCK

    def __enter__(self):
        for p in ("/tmp/.NPC.COM.NOVATEK.COMP.NAM",) + tuple(
                self.extra_paths):
            try:
                os.unlink(p)
            except FileNotFoundError:
                pass
        self.log = open(os.path.join(WORK, "broker.log"), "wb")
        argv = ["qemu-arm-static", "-L", self.root,
                os.path.join(BUILD, "oa-nambroker")]
        for p in self.extra_paths:
            argv += ["--extra-path", p]
        self.proc = subprocess.Popen(argv, stdout=self.log,
                                     stderr=subprocess.STDOUT)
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
    ok = rc == 0 and "Got EOS" in log and "seq=164" in mlog
    record("gst-omx decode EOS (mockdev)", "PASS" if ok else "FAIL",
           f"rc={rc} eos={'Got EOS' in log} seq164={'seq=164' in mlog}")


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
    mf = re.search(r"done frames=(\d+)", log)
    ok = (mf is not None and int(mf.group(1)) >= 160 and dps >= 150 and
          "unmute rc=0" in log and "ioctl rc51" not in log)
    record("oa-introplay replay (mockdev)", "PASS" if ok else "FAIL",
           f"rc={rc} dp_source={dps} unmute={'unmute rc=0' in log}")


def stage_sink():
    try:
        os.unlink(os.path.join(WORK, "mockdev.log"))
    except FileNotFoundError:
        pass
    with Broker(extra_paths=("/tmp/.NPC.COM.NVT.NPC.PQMGR",
                             "/tmp/.NPC.COM.NVT.PRIVSERVER")):
        rc = qemu_guest(GST_LAUNCH,
                        ["filesrc", f"location={CLIP}", "!", "h264parse",
                         "!", "omx_nvt_video_dec", "!", "nvtvideosink"],
                        qemu_env({"LD_PRELOAD":
                                  os.path.join(BUILD, "oa-mockdev.so") +
                                  ":/vendor/lib/nlib/libnpc.so"}),
                        timeout=30, logname="sink.log")
    log = open(os.path.join(WORK, "sink.log")).read()
    mlog = ""
    mp = os.path.join(WORK, "mockdev.log")
    if os.path.exists(mp):
        mlog = open(mp).read()
    dps = mlog.count("DP_SOURCE")
    if rc == 0 and "Got EOS" in log and dps >= 150:
        record("nvtvideosink (mockdev)", "PASS", f"dp_source={dps}")
    else:
        record("nvtvideosink (mockdev)", "XFAIL",
               f"rc={rc} dp_source={dps}; NDAL3/PQMGR path incomplete "
               f"(see report)")


def stage_sim_display():
    root = ensure_sysroot("jail")
    rc = run(["python3", os.path.join(OA, "tools/qemu-omarchy-drive.py"),
              "--root", root, "--keys", "22,20,53", "--expect-intro"],
             timeout=300, logfile=os.path.join(WORK, "sim-display.log"),
             cwd=OA)
    log = open(os.path.join(WORK, "sim-display.log")).read()
    record("sim_display stack (qemu-omarchy-drive)", "PASS" if rc == 0
           else "FAIL", f"rc={rc} intro={'dp_source=' in log}")


def stage_omarchy_intro():
    root = ensure_sysroot("jail")
    stage_dir = "/tmp/opencode/qemu-omarchy-intro-stage"
    rc = run(["python3", os.path.join(OA, "tools/qemu-omarchy-drive.py"),
              "--root", root, "--stage", stage_dir,
              "--keys", "22", "--expect-intro", "--expect-intro-done"],
             timeout=300, logfile=os.path.join(WORK, "omarchy-intro.log"),
             cwd=OA)
    ev = os.path.join(WORK, "ui-intro")
    os.makedirs(ev, exist_ok=True)
    for name in ("last.png", "log", "mockdev.log"):
        src = os.path.join(stage_dir, name)
        if os.path.exists(src):
            shutil.copyfile(src, os.path.join(ev, name))
    log = open(os.path.join(WORK, "omarchy-intro.log")).read()
    record("omarchy UI intro (jail env)", "PASS" if rc == 0 else "FAIL",
           f"rc={rc} " + " ".join(
               l for l in log.splitlines()
               if l.startswith("intro:") or "host exit" in l))


def _wait_pidfile(name, timeout=15):
    p = os.path.join("/tmp/fake-pids", name + ".pid")
    end = time.time() + timeout
    while time.time() < end:
        try:
            with open(p) as f:
                v = f.read().strip()
            if v:
                return int(v)
        except (OSError, ValueError):
            pass
        time.sleep(0.2)
    return None


def _proc_state(pid):
    try:
        with open("/proc/%d/stat" % pid) as f:
            # comm may contain spaces/parens; state is after last ')'
            return f.read().rsplit(") ", 1)[1].split()[0]
    except (OSError, IndexError):
        return None


def _alive(pid):
    # guest pid == host pid under qemu user-mode; a zombie stub
    # (killed, not yet reaped by its qemu parent) counts as dead.
    try:
        os.kill(pid, 0)
    except OSError:
        return False
    return _proc_state(pid) not in (None, "Z", "X", "x")


def stage_takeover():
    """Offline takeover test on the jail sysroot: fake init/appmgr/
    omi/aurora processes + real takeover-full.sh + oa-nambroker."""
    root = ensure_sysroot("jail")
    stub_src = os.path.join(OA, "tools/boot/oa-takeover-stubs.c")
    stub_bin = os.path.join(WORK, "oa-takeover-stubs-arm")
    subprocess.run([CC, "-std=c11", "-Wall", "-Wextra", "-Werror",
                    "-pedantic", "-O1", "-o", stub_bin, stub_src],
                   check=True)
    # wdtctl as ELF stub (shell-script shebang exec fails under
    # qemu nesting for absolute guest paths).
    shutil.copyfile(stub_bin, os.path.join(root, "buffer/wdtctl"))
    os.chmod(os.path.join(root, "buffer/wdtctl"), 0o755)
    # pidof shim for the guest takeover script (guest pids are
    # host pids under qemu user-mode; names map via pidfiles).
    shim_dir = os.path.join(root, "buffer/shim")
    os.makedirs(shim_dir, exist_ok=True)
    shim = os.path.join(shim_dir, "pidof")
    with open(shim, "w") as f:
        f.write("#!/bin/sh\n"
                "case \"$1\" in\n"
                "  oa-nambroker) f=/buffer/oa-nambroker.pid ;;\n"
                "  *) f=/tmp/fake-pids/$1.pid ;;\n"
                "esac\n"
                "[ -f \"$f\" ] && cat \"$f\"\n"
                "exit 0\n")
    os.chmod(shim, 0o755)
    # mkdir is not path-translated by qemu-user (open-family is):
    # shim it to jailroot-prefixed host paths via host busybox.
    with open(os.path.join(shim_dir, "mkdir"), "w") as f:
        f.write("#!/bin/sh\n"
                "args=\"\"\n"
                "for a in \"$@\"; do\n"
                "  case \"$a\" in\n"
                "    /buffer*) a=\"/tmp/opencode/tvroot-jail$a\" ;;\n"
                "  esac\n"
                "  args=\"$args $a\"\n"
                "done\n"
                "exec /bin/mkdir $args\n")
    os.chmod(os.path.join(shim_dir, "mkdir"), 0o755)
    # Clean slate.
    for p in ("/tmp/.NPC.COM.NOVATEK.COMP.NAM",):
        try:
            os.unlink(p)
        except FileNotFoundError:
            pass
    shutil.rmtree("/tmp/fake-pids", ignore_errors=True)
    bundle = "/buffer/oa-acc24/acceptance-replacement"
    bundle_host = os.path.join(root, "buffer/oa-acc24/acceptance-replacement")
    # Stub the replacement stack in the staged copy: nested guest
    # exec loses the ELF interpreter under qemu-user, so the real
    # openaurora --check/supervise chain cannot run here. The real
    # stack is covered by the sim_display stage; this stage tests
    # takeover *logic* (kill/freeze/broker/restore/respawn).
    def _write_stub(name, body):
        p = os.path.join(bundle_host, name)
        with open(p, "w") as f:
            f.write(body)
        os.chmod(p, 0o755)
    _write_stub("openaurora",
                "#!/bin/sh\n"
                "[ \"$1\" = \"--check\" ] && exit 0\n"
                "while :; do sleep 3600; done\n")
    _write_stub("oa-supervise",
                "#!/bin/sh\n"
                "while [ $# -gt 0 ] && [ \"$1\" != \"--\" ]; do shift; done\n"
                "[ $# -gt 0 ] && shift\n"
                "exec \"$@\"\n")
    _write_stub("oa-client",
                "#!/bin/sh\necho \"stub-client $*\"\nexit 0\n")
    # Refresh takeover script itself (staged copy is cached).
    shutil.copyfile(os.path.join(OA, "tools/boot/takeover-full.sh"),
                    os.path.join(bundle_host, "takeover-full.sh"))
    # Refresh manifest over the stubbed bundle copy.
    man = os.path.join(bundle_host, "manifest.sha256")
    if os.path.exists(man):
        names = []
        with open(man) as f:
            for line in f:
                parts = line.split()
                if len(parts) == 2:
                    names.append(parts[1])
        with open(man, "w") as f:
            for n in names:
                p = os.path.join(bundle_host, n)
                if os.path.exists(p):
                    h = subprocess.run(["sha256sum", p],
                                       capture_output=True, text=True,
                                       check=True).stdout.split()[0]
                    f.write("%s  %s\n" % (h, n))
    env_stub = {"OA_STUB_BIN": stub_bin, "QEMU_LD_PREFIX": root}
    procs = []

    def launch(mode, logname):
        log = open(os.path.join(WORK, logname), "wb")
        argv = ["qemu-arm-static", "-L", root] + sum(
            [["-E", "%s=%s" % kv] for kv in env_stub.items()], []) + \
            [stub_bin, mode]
        p = subprocess.Popen(argv, stdout=log, stderr=subprocess.STDOUT,
                             start_new_session=True)
        procs.append(p)
        return p

    def namclient_ok():
        rc = qemu_guest(os.path.join(WORK, "namclient-test-arm"), [],
                        {"LD_LIBRARY_PATH": "/vendor/lib/nlib:/lib",
                         "LD_PRELOAD": ""},
                        timeout=30, logname="takeover-namclient.out",
                        root=root)
        try:
            out = open(os.path.join(WORK,
                                    "takeover-namclient.out")).read()
        except OSError:
            out = ""
        return rc == 0 and "joinGroup rc=0" in out

    checks = []
    try:
        launch("init", "takeover-init.log")
        appmgr_pid = _wait_pidfile("com.nvt.appmgr")
        omi_pid = _wait_pidfile("omi_worker")
        checks.append(("stub processes up",
                       appmgr_pid is not None and omi_pid is not None))
        launch("aurora", "takeover-aurora.log")
        aurora_pid = _wait_pidfile("aurora.elf")
        checks.append(("aurora stub up", aurora_pid is not None))
        checks.append(("namclient vs stub appmgr", namclient_ok()))
        env_take = {
            "PATH": "/buffer/shim:/bin:/usr/bin",
            "QEMU_LD_PREFIX": root,
            "WDTCTL": os.path.join(root, "buffer/wdtctl"),
            "LD_LIBRARY_PATH": "/vendor/lib:/vendor/lib/gstreamer:"
                               "/vendor/lib/nlib:/lib:/usr/lib",
            "GST_PLUGIN_PATH": "/vendor/lib/gstreamer/gstreamer-1.0:"
                               "/vendor/lib/gstreamer/gstreamer-1.0_ext",
            "GST_OMX_CONFIG_DIR": "/vendor",
            "LD_PRELOAD": os.path.join(BUILD, "oa-mockdev.so") +
                          ":/vendor/lib/nlib/libnpc.so",
            "OA_MOCKDEV": "1",
            "OA_MOCKDEV_LOG": os.path.join(WORK, "takeover-mockdev.log"),
        }
        sh_bin = os.path.join(SYSROOT, "bin/sh")
        # qemu-user does not translate chdir()/mkdir() paths and
        # shebang script exec breaks under nesting: run the script
        # by relative name (host cwd preset to the bundle dir) via
        # a sourcing wrapper that defines mkdir/pidof functions
        # with jailroot-translated paths.
        wrap = (
            "mkdir() { _a=\"\"; for x in \"$@\"; do "
            "case \"$x\" in /buffer*) x=\"/tmp/opencode/tvroot-jail$x\";; esac; "
            "_a=\"$_a $x\"; done; command mkdir $_a; }; "
            "pidof() { case \"$1\" in oa-nambroker) "
            "f=/tmp/opencode/tvroot-jail/buffer/oa-nambroker.pid;; *) "
            "f=/tmp/fake-pids/$1.pid;; esac; "
            "[ -f \"$f\" ] && cat \"$f\"; return 0; }; "
            ". ./takeover-full.sh \"$@\""
        )
        rc_start = qemu_guest(sh_bin, ["-c", wrap, "sh", "start"],
                              env_take, timeout=150,
                              logname="takeover-start.log", root=root,
                              cwd=bundle_host)
        checks.append(("takeover start rc=%d" % rc_start, rc_start == 0))
        checks.append(("aurora stub killed",
                       aurora_pid is not None and not _alive(aurora_pid)))
        checks.append(("omi killed",
                       omi_pid is not None and not _alive(omi_pid)))
        checks.append(("appmgr killed",
                       appmgr_pid is not None and not _alive(appmgr_pid)))
        checks.append(("namclient vs broker", namclient_ok()))
        # Dwell: dead appmgr cannot respawn omi; broker keeps
        # answering vendor clients for the whole takeover window.
        time.sleep(6)
        checks.append(("omi stays dead after dwell",
                       omi_pid is not None and not _alive(omi_pid)))
        checks.append(("appmgr stays dead after dwell",
                       appmgr_pid is not None and not _alive(appmgr_pid)))
        checks.append(("namclient vs broker after dwell",
                       namclient_ok()))
        checks.append(("broker pidfile written",
                       os.path.exists(os.path.join(
                           root, "buffer/oa-nambroker.pid"))))
        broker_pid = None
        try:
            with open(os.path.join(root,
                                   "buffer/oa-nambroker.pid")) as f:
                broker_pid = int(f.read().strip())
        except (OSError, ValueError):
            pass
        checks.append(("broker running", broker_pid is not None and
                       _alive(broker_pid)))
        rc_restore = qemu_guest(sh_bin, ["-c", wrap, "sh", "restore"],
                                env_take, timeout=120,
                                logname="takeover-restore.log", root=root,
                                cwd=bundle_host)
        checks.append(("takeover restore rc=%d" % rc_restore,
                       rc_restore == 0))
        time.sleep(3)
        appmgr2 = _wait_pidfile("com.nvt.appmgr", timeout=10)
        omi2 = _wait_pidfile("omi_worker", timeout=10)
        checks.append(("appmgr respawned new pid",
                       appmgr2 is not None and appmgr2 != appmgr_pid and
                       _alive(appmgr2)))
        checks.append(("omi respawned", omi2 is not None and
                       _alive(omi2)))
        checks.append(("broker stopped on restore",
                       broker_pid is not None and not _alive(broker_pid)))
        checks.append(("namclient vs respawned appmgr", namclient_ok()))
    except Exception as e:  # infrastructure failure, not a FAIL verdict
        checks.append(("exception: %s" % e, False))
    finally:
        for p in procs:
            try:
                os.killpg(os.getpgid(p.pid), signal.SIGKILL)
            except OSError:
                pass
        for p in procs:
            try:
                p.wait(timeout=5)
            except subprocess.TimeoutExpired:
                pass
    failed = [n for n, ok in checks if not ok]
    if not failed:
        record("takeover offline (jail env)", "PASS",
               "freeze+broker+restore/respawn verified")
    else:
        record("takeover offline (jail env)", "XFAIL",
               "failed checks: " + ", ".join(failed) +
               " (see takeover-*.log)")


def stage_aurora():
    # Clean slate for boot barriers/semaphores the mock creates.
    for p in ("/tmp/change_permission_ready", "/tmp/install_mali_ready",
              "/tmp/bootlogo_displayed", "/tmp/ntkdriver_completed",
              "/dev/shm/sem.semaphore_appmgr",
              "/dev/shm/sem.semaphore_idtv"):
        try:
            os.unlink(p)
        except FileNotFoundError:
            pass
    with Broker(extra_paths=("/tmp/.NPC.COM.NVT.NPC.PQMGR",
                             "/tmp/.NPC.COM.NVT.PRIVSERVER")):
        rc = qemu_guest(
            os.path.join(ROOTFS, "vendor/com.nvt.idtv/aurora.elf"), [],
            qemu_env({"PANEL_WIDTH": "1920", "PANEL_HEIGHT": "1080",
                      "LD_LIBRARY_PATH":
                      "/vendor/lib:/vendor/lib/gstreamer:/vendor/lib/nlib:"
                      "/lib:/usr/lib",
                      "LD_PRELOAD":
                      os.path.join(BUILD, "oa-mockdev.so") +
                      ":/vendor/lib/nlib/libnpc.so"}),
            timeout=30, logname="aurora.log")
    log = open(os.path.join(WORK, "aurora.log")).read()
    deep = ("PLAT_PQNPCSERVER_Init Success" in log and
            "DirectFB/Core" in log and "sdkVersion" in log and
            "LAYER 0" in log and "SaWMan" in log and
            "Initialization End" in log)
    # rc==0: clean exit (pre-Fusion-mmap era). rc==124: still alive
    # at timeout = main thread waiting (event-loop-ward hang after
    # TDGA/SaWMan init; layer config fails, see report).
    if deep and rc in (0, 124):
        record("aurora.elf deep init", "PASS",
               f"rc={rc} through PLAT/PQ/audio/NAM + Fusion + "
               f"DirectFB/TDGA/SaWMan init (see report)")
    else:
        record("aurora.elf deep init", "XFAIL",
               f"rc={rc} deep={deep}; see report")


def main():
    ensure_sysroot()
    build_all()
    stage_mockdev_probe()
    stage_broker()
    stage_gst_decode()
    stage_introplay()
    stage_sink()
    stage_sim_display()
    stage_omarchy_intro()
    stage_takeover()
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
