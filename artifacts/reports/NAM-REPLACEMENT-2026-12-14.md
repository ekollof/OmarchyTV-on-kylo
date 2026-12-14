# NAM manager replacement (oa-nambroker)

Status: current
Last verified: 2026-12-14
Evidence class: firmware (Ghidra, instruction-checked wire/dispatch) +
host (fake-client test) + qemu (ARM broker on TV userland; ARM vendor
libnam client against broker). No on-TV broker deployment yet.

## Scope

Replace the appmgr process's NAM manager-server role with our own
broker so the takeover has complete control of NAM: apps can register
and be queried, and nothing respawns the vendor browser (omi_worker)
or other apps. OMX activation is *not* part of this: `libomxnvtvideodec.so`
(MD5 `12ad0837…`) and `libgstomx.so` (MD5 `64888748…`) contain no
LIBNAM/NPC symbols and no `.NPC.` strings (nm/strings), consistent
with cold decode succeeding with appmgr frozen on-TV.

## Firmware architecture (recovered)

Binaries (rootfs extract):

| file | MD5 | role |
|---|---|---|
| `vendor/lib/nlib/libnpc.so` | `54754953…` | NPCSocket wire transport, NPCParam |
| `vendor/lib/nlib/libnam.so` | `0e8dcc4d…` | NAMMgr/App Client+Server classes, LIBNAM_* APIs |
| `vendor/com.nvt.appmgr/com.nvt.appmgr` | `038c0f1c…` | thin loader: parses `--applist=`, dlopens libappmgr, calls AMMGR_Init/Main/SetAppList/Input |
| `vendor/com.nvt.appmgr/libappmgr.so` | `413930d9…` | AM_Class app-lifecycle logic behind the mgr event callback |

Ghidra projects: `ghidra_libnpc` (LibNpc), `ghidra_libnam` (libnam),
`ghidra_appmgr` (libappmgr.so), `ghidra_appmgrbin` (AppmgrBin, added
2026-12-14), `ghidra_gstomx`.

- `NAMMgrServer` (libnam @0x4f9b35ec) hosts the manager socket
  `COM.NOVATEK.COMP.NAM`; its single callback (this+0x4c) receives
  event ids 0..0x15 from `onTransact` cases. Instances are also
  created per joined app (joinApps) bound to
  `COM.NOVATEK.COMP.NAM<pid>` (pid appended with **no separator**;
  on-TV socket `/tmp/.NPC.COM.NOVATEK.COMP.NAM1792` under stock).
- `NAMAppServer` (app-side server in each app process) dispatches
  transact codes 1 (command, async semaphore queue), 2 (getParameter),
  3 (setParameter) to callbacks at +0x4c/+0x50/+0x54.
- `LIBNAM_MGR_*` C API is *in-process* (constructs/finds the local
  NAMMgrServer, forwards via NAMAppClient to apps); external apps use
  `LIBNAM_APP_*` (NAMMgrClient join/exit/sendCommand + local
  NAMAppServer). `NAMMgrClient::sendCommand` maps `_EN_LIBNAM_ACMD`
  values to transact codes (e.g. 0x106→13 blob, 0x203→17 int).
- Registry: 100 slots keyed by pid (`findApps`/`findFreeApps`);
  join replaces a same-pid entry; exit returns -1 when not found.

## Wire format (libnpc, instruction-verified)

- Unix stream, **one transact per connection** (client connects per
  call; server worker: recv → onTransact → send → close).
- Header 16 B: `{u32 pid, u32 0x35670889, u32 code/result, u32 size}`.
  `socket_send_data` @0x4d796dbc writes it (pid=getpid());
  `socket_recv_data` @0x4d7971f8 reads it, checks magic, sets
  `*code_io = header[2]`.
- NPCParam (`libnpc` @0x4d792c00..): `{u8* data, u32 writePos,
  u32 capacity, u32 readPos, u32 ext}`. **No tags or length prefixes**:
  `writeInt32` appends 4 B LE; `writeCString` appends bytes+NUL;
  every field advances the cursor by `align4(n)`; reads mirror this
  (`readCString` scans for NUL then aligns). Payload size = writePos.
- Client path: `NVT_NPC_DATA_PATH` env override else `/tmp/.NPC.` +
  service name; `NPCSocket::asClient` polls `access()` (250 ms) until
  the path exists (timeout 0 = forever), so merely constructing a
  NAMMgrClient can block until its server path appears.
- Server `asServer` (@0x4d793634): bind/listen(20)/chmod 0777,
  acceptor (`srvctx_serve_master`) queues sockets to workers
  (`srvctx_serve_worker` @0x4d7968bc).

## Manager dispatch (NAMMgrServer::onTransact)

| code | reads | vendor behaviour | broker |
|---|---|---|---|
| 1 | cstring name, int32 pid | joinApps; cb event 0 result returned | register/replace, bind per-app listener, 0 (-1 if full) |
| 2 | cstring, int32 pid | cb event 1 gate, then exitApps | remove entry (-1 if unknown) |
| 5 | int32, int32, cstring | cb event 4 | ack 0 |
| 6 | int32×4, blob | findApps(pid)→signalCookie(cookie) in-process | ack 0 |
| 11 | cstring, cstring | cb event 9; 16 B reply on success | 16 zero bytes, 0 |
| 13 | blob struct | cb event 11 | ack 0 |
| 14/15 | int32, int32 | cb events 12/13 | ack 0 |
| 16 | cstring | cb event 14; 0x31 B reply | 0x32 zero bytes, 0 |
| 17/18 | int32 | cb events 15/16 | ack 0 |
| 19/20/21 | blob struct | cb events 17/18/19 | ack 0 |
| 23-equiv 0x17 | int32 | cb event 21; 0x600 B reply | 0x600 zeros, 0 |
| 22 (0x16) | int32, cstring | cb event 20 | ack 0 |

Deliberate deviation: AM_Class lifecycle events (spawn/switch/kill/
draw/key…) are not reproduced — the broker never spawns apps. This
is the point of the replacement.

## Implementation

`openaurora/tools/boot/oa-nambroker.c` (+ Makefile rule
`$(BUILD)/oa-nambroker`, not yet in the bundle), C11, no vendor libs,
single-threaded poll loop (manager ops are non-blocking; the vendor
blocking-wait case is app-side code 1, not manager codes).
`--path`/`--app-prefix` default to the vendor names. GLIBC trap
found and fixed: cross-header `fcntl` pulls `fcntl@@GLIBC_2.28`
(TV libc is 2.23); listeners stay blocking with one accept per poll
wakeup — final ARM binary needs only GLIBC_2.4 (readelf-verified).

## Verification (2026-12-14)

- Host: `oa-nambroker-test.py` fake wire client, 17 checks ALL OK
  (join/per-app bind/code6/code11/code16/code23/code5/code22/code13/
  unknown/bad-magic/exit×2/rejoin/clean SIGTERM).
- ARM under qemu on TV userland (`qemu-arm-static -L rootfs/root`):
  same suite ALL OK.
- Vendor interop: ARM C probe linked to vendor `libnam.so`+`libnpc.so`
  (asm-labelled NAMMgrClient symbols) under qemu against the ARM
  broker: ctor ok, `joinGroup rc=0`, `sendCommand(0x203) rc=0`,
  `exitGroup rc=0` (broker log shows join/exit with client pid).

## Supplant design (not yet integrated/tested on TV)

1. Takeover start (already freezes appmgr): start `oa-nambroker`
   after the freeze; it unlinks and binds `COMP.NAM`. New vendor
   clients then reach the broker; per-app paths bind at join.
2. Restore: stop broker (unlinks path), then **SIGKILL the frozen
   appmgr** so init respawns it and it rebinds. Thaw alone is
   insufficient: the thawed vendor server still listens on its
   (now unlinked) socket and `asServer` refuses to rebind an
   existing path, so the manager path would stay dead. The
   kill→respawn→rebind step needs one supervised on-TV window to
   confirm (init respawn was observed historically).
3. Watch the gap: client construction polls for the path, so the
   freeze→bind window only delays clients; keep it short.

## Open

- Takeover integration + on-TV supplant test (gated window).
- AM event fidelity if any future consumer needs codes 11/16/23
  payloads beyond ack/zeros.
- Mock hardware layer for full offline runs (`oa-mockdev`
  LD_PRELOAD for /dev/video10 + /dev/dri/card0 + /dev/fb1, memory
  display backend) — next slice, per owner direction 2026-12-14.
