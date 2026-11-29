#!/bin/sh
# Host-only regression for mapped-DSO replacement. No TV, network, display or
# module loading: inode/hash/mode and fail-closed behavior are the contract.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
installer=$root/tools/boot/atomic-install-module.sh
tmp=$(mktemp -d "${TMPDIR:-/tmp}/oa-atomic-module.XXXXXX")
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
mkdir -p "$tmp/modules"
target=$tmp/modules/mod_test.so
candidate=$tmp/mod_test.candidate.so
printf 'old mapped image\n' >"$target"
chmod 755 "$target"
old_inode=$(stat -c %i "$target")
old_hash=$(sha256sum "$target" | awk '{print $1}')
printf 'new unmapped image\n' >"$candidate"
new_hash=$(sha256sum "$candidate" | awk '{print $1}')

out=$(sh "$installer" "$candidate" "$target")
new_inode=$(stat -c %i "$target")
[ "$old_inode" != "$new_inode" ]
[ "$(sha256sum "$target" | awk '{print $1}')" = "$new_hash" ]
[ "$(stat -c %a "$target")" = 755 ]
[ "$(sha256sum "$candidate" | awk '{print $1}')" = "$new_hash" ]
if find "$tmp/modules" -maxdepth 1 -name '.mod_test.so.new.*' | grep -q .; then
    echo "temporary module file was not removed" >&2
    exit 1
fi
printf '%s\n' "$out" | grep -q "inode $old_inode -> $new_inode"
echo "ok atomic module install: same-directory rename preserves bytes/mode and changes inode"

# The exact live failure was an in-place overwrite with identical bytes. The
# safe path must still replace the directory entry, not rewrite the old inode.
printf 'same mapped bytes\n' >"$target"
same_candidate=$tmp/mod_test.same.so
cp "$target" "$same_candidate"
same_inode=$(stat -c %i "$target")
sh "$installer" "$same_candidate" "$target" >/dev/null
[ "$(stat -c %i "$target")" != "$same_inode" ]
cmp "$same_candidate" "$target"
echo "ok atomic module install: identical-byte replacement still changes the mapped inode"

# Every rejected input must leave the mapped target untouched.
before_inode=$(stat -c %i "$target")
before_hash=$(sha256sum "$target" | awk '{print $1}')
if sh "$installer" "$tmp/missing.so" "$target" >/dev/null 2>&1; then
    echo "missing candidate was accepted" >&2
    exit 1
fi
[ "$(stat -c %i "$target")" = "$before_inode" ]
[ "$(sha256sum "$target" | awk '{print $1}')" = "$before_hash" ]
printf 'not a module\n' >"$tmp/not-a-module"
if sh "$installer" "$candidate" "$tmp/not-a-module" >/dev/null 2>&1; then
    echo "non-.so target was accepted" >&2
    exit 1
fi
ln -s "$target" "$tmp/module-link.so"
if sh "$installer" "$candidate" "$tmp/module-link.so" >/dev/null 2>&1; then
    echo "symlink target was accepted" >&2
    exit 1
fi
ln -s "$candidate" "$tmp/candidate-link.so"
if sh "$installer" "$tmp/candidate-link.so" "$target" >/dev/null 2>&1; then
    echo "symlink candidate was accepted" >&2
    exit 1
fi
[ "$(stat -c %i "$target")" = "$before_inode" ]
[ "$(sha256sum "$target" | awk '{print $1}')" = "$before_hash" ]
echo "ok atomic module install: missing/non-.so/symlink inputs fail without touching the target"

# Keep the original hash live in the test so an accidental in-place rewrite is
# distinguishable from a legitimate candidate replacement.
[ "$old_hash" != "$new_hash" ]
echo "all atomic module install tests passed"
