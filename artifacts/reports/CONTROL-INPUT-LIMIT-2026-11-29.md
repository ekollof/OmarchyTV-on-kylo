# Control-socket input limit and 11-row channel-ingest regression — 2026-11-29

Status: current
Last verified: 2026-11-29
Evidence class: host (real Unix-socket IPC) + ARM build; no TV contact.

## Defect

`core/control.c` used `struct input { char buf[512]; }` for both the Unix
control socket and stdin. The `channel-ingest` handler already decoded into an
8192-byte XML buffer, but a full hex-encoded list needs twice that many command
characters, so the advertised path was unreachable for more than a few rows.
The 2026-11-29 parity run observed this directly: an 11-row payload returned
`error: command too long or contains NUL` and left the previous one-row list
in place.

## Fix

Added `CONTROL_INPUT_MAX (2 * 8192 + 64)` and changed `struct input.buf` to that
size. The extra 64 bytes cover the command token and newline. The existing
`next_command` behavior is preserved: an overlong or NUL-containing line is
discarded atomically and never executed as a tail command.

## Regression evidence

`tests/channels_ipc.cjs` now sends an 11-row ACTIVECHANNELLIST (the p0/04 names)
through the real Unix socket and asserts:

- `channel-ingest <hex>` -> `ok channels 11`;
- `channel-state` -> `mode runtime count 11`;
- `channel-list` includes `row rsn=11 handle=11 name=ZDF`.

The fixture asserts its hex command exceeds 512 bytes. A temporary isolated
host built with the old 512-byte buffer was run against the same test and
failed with `error: command too long or contains NUL` (expected `ok channels
11`); the corrected build passes. `tests/control_transport.c` now exercises
the new max-minus-one valid command and an overlong line at the new boundary,
while retaining the NUL-line and pipelined-command checks.

Verification:

```
ok channels IPC: runtime XML order, replacement guards, clear and reload
ok control transport: ... overlong/NUL lines rejected whole; max-minus-one works
full host make check: rc=0
ARM openaurora SHA256: 578e5a0409a24ec0973038e3ba85bb881fa6353517519c681fda8eb3e13d6840
```

No TV state was changed. The next parity window can retry the 11-row runtime
ingest; the separate runtime ATV-marker mapping gap remains.
