#!/bin/sh
# Provision an Artix x86_64 system (container or VM) as the pinned ClipCut build
# environment: every package comes from the dated archive snapshot in
# environment.lock, then the installed versions are verified.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
lock="$here/environment.lock"
snapshot=$(awk '$1 == "snapshot" { print $2 }' "$lock")
printf 'Server = https://archive.artixlinux.org/repos/%s/$repo/os/$arch\n' "$snapshot" > /etc/pacman.d/mirrorlist
# -yy refreshes to the snapshot; -uu allows downgrades to it.
pacman -Syyuu --noconfirm
pacman -S --noconfirm --needed $(awk '$1 == "package" { print $2 }' "$lock")
pacman -Scc --noconfirm >/dev/null 2>&1 || true
"$here/check-environment.sh"
