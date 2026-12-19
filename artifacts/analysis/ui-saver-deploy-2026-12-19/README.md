# Saver deployment evidence

Status: current
Last verified: 2026-12-19
Evidence class: on-TV

Canonical scope, procedure, hashes and remaining limits:
[UI-SAVER-REVIEW](../../reports/UI-SAVER-REVIEW-2026-12-19.md).

- `manifest.before.sha256`: installed manifest before deployment (three stale entries).
- `manifest.after.sha256`: exact deployed manifest (124/124 verified).
- `runtime-after.log`: final module states, installed hashes and active saver reload/dismissal log.
- `home.png`: native home after display/UI reload.
- `saver-part0.png`: theme-0 procedural effects after activation.
- `saver-mesh.png`: globe behind the animated wordmark and clock.
- `saver-reloaded.png`: visible saver after active provider reload.
- `home-restored.png`: home after Exit2 dismissal.

PNGs were generated with the maintained host MCP `tv_capture`; BGRA conversion
is already applied. These are framebuffer captures, not a video/cadence or
independent observer acceptance record. No vendor firmware binaries are included.
