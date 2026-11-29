#!/bin/sh
# Atomically replace one staged .so without truncating the inode a running
# dlopen() mapping may still reference. Upload the candidate to a different,
# unmapped pathname first; never use `cat > modules/name.so` on a live bundle.
#
#   atomic-install-module.sh <candidate> <target.so>
#
# Both paths must be regular files. The temporary file is created beside the
# target so rename(2) stays on one filesystem. The old mapping remains valid;
# this does not make oa_module_reload transactional or provide rollback.
set -eu

if [ "$#" -ne 2 ]; then
    echo "usage: $0 <candidate> <target.so>" >&2
    exit 2
fi
source_file=$1
target=$2

[ -f "$source_file" ] && [ ! -L "$source_file" ] || {
    echo "atomic install: candidate is not a regular file: $source_file" >&2
    exit 2
}
[ -f "$target" ] && [ ! -L "$target" ] || {
    echo "atomic install: target is not a regular file: $target" >&2
    exit 2
}
case "$target" in
    *.so) ;;
    *) echo "atomic install: target must end in .so: $target" >&2; exit 2 ;;
esac
for command_name in sha256sum mktemp cp chmod mv stat; do
    command -v "$command_name" >/dev/null 2>&1 || {
        echo "atomic install: missing command: $command_name" >&2
        exit 2
    }
done

target_dir=$(dirname "$target")
target_base=$(basename "$target")
target_mode=$(stat -c %a "$target")
old_inode=$(stat -c %i "$target")
source_sum=$(sha256sum "$source_file")
source_hash=${source_sum%% *}
tmp=$(mktemp "$target_dir/.$target_base.new.XXXXXX")
cleanup()
{
    rm -f "$tmp"
}
trap cleanup EXIT
trap 'cleanup; exit 1' HUP INT TERM

cp "$source_file" "$tmp"
chmod "$target_mode" "$tmp"
tmp_sum=$(sha256sum "$tmp")
tmp_hash=${tmp_sum%% *}
[ "$source_hash" = "$tmp_hash" ] || {
    echo "atomic install: candidate copy hash mismatch" >&2
    exit 1
}

[ -f "$target" ] && [ ! -L "$target" ] || {
    echo "atomic install: target changed while copying" >&2
    exit 1
}
[ "$(stat -c %i "$target")" = "$old_inode" ] || {
    echo "atomic install: target inode changed while copying" >&2
    exit 1
}
mv -f "$tmp" "$target"
trap - EXIT HUP INT TERM
installed_sum=$(sha256sum "$target")
installed_hash=${installed_sum%% *}
new_inode=$(stat -c %i "$target")
[ "$source_hash" = "$installed_hash" ] || {
    echo "atomic install: installed hash mismatch" >&2
    exit 1
}
[ "$old_inode" != "$new_inode" ] || {
    echo "atomic install: target inode did not change" >&2
    exit 1
}
printf 'atomic install: %s inode %s -> %s sha256 %s\n' \
    "$target" "$old_inode" "$new_inode" "$installed_hash"
