#!/bin/sh
# Install CommonML (cml, stdlib, runtime) into PREFIX (default: ~/.local).
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
cd "$root"

prefix=${PREFIX:-"$HOME/.local"}
bin_dir="$prefix/bin"
share_dir="$prefix/share/commonml"

if [ ! -x "$root/build/native/cml" ] || [ ! -f "$root/build/native/runtime.o" ]; then
    "$root/bootstrap-native"
fi

mkdir -p "$bin_dir" "$share_dir/runtime" "$share_dir/stdlib"
cp "$root/build/native/cml" "$bin_dir/cml"
chmod 755 "$bin_dir/cml"
cp "$root/build/native/runtime.o" "$share_dir/runtime.o"
cp "$root/runtime/cml_rt.c" "$root/runtime/cml_rt.h" "$share_dir/runtime/"
cp "$root"/stdlib/*.cml "$share_dir/stdlib/"
cp "$root"/*.cml "$share_dir/"

echo "Installed cml to $bin_dir/cml"
echo "Installed runtime and stdlib to $share_dir"
case ":$PATH:" in
    *":$bin_dir:"*) echo "Ready: run 'cml new my_app' from any directory." ;;
    *) echo "Add '$bin_dir' to your PATH to invoke 'cml' globally." ;;
esac
