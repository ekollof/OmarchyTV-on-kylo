#!/bin/sh
exec qemu-arm-static -L /tmp/opencode/tvroot /home/ekollof/Work/tvhack/openaurora/build-tv-v3/oa-nambroker "$@"
