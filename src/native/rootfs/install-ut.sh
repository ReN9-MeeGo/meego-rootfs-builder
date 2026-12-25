#!/bin/bash
# Copy the rootfs to an Ubuntu Touch phone, unpack it as ~/meego-arm64 and add
# ~/meego-arm64-run. Nothing else on the phone changes. Usage: install-ut.sh [USER@]HOST
set -euo pipefail
phone=${1:?usage: install-ut.sh [USER@]HOST}
here=$(cd "$(dirname "$0")" && pwd); top=$(cd "$here/../../.." && pwd)
T=${T:-$HOME/MeeGo/meego-arm64-home/rootfs/meego-arm64-home-titan2-elite.tar.gz}
ssh "$phone" 'set -e; [ ! -e meego-arm64 ] || { echo "~/meego-arm64 exists, move it away first" >&2; exit 1; }
    free=$(df --output=avail -m . | tail -1); [ "$free" -gt 3000 ] || { echo "only $free MB free" >&2; exit 1; }'
# Unpacked under another name, so a broken transfer never looks complete.
ssh "$phone" 'mkdir -p meego-arm64.part && tar xz -C meego-arm64.part --exclude="./dev/*" && chmod u+w meego-arm64.part && mv meego-arm64.part meego-arm64' < "$T"
ssh "$phone" 'mkdir -p meego-arm64-host && tar x -C meego-arm64-host' < <(tar c -C "$top/scripts" meego-ut-run -C "$top/ut-host" .)
ssh "$phone" 'cat > meego-arm64-run; chmod +x meego-arm64-run' <<'E'
#!/bin/sh
# Start or stop MeeGo with the native home app: meego-arm64-run [comp|full|soft|stop]
# comp (default) = GL compositor, full = everything on the GPU, soft = no GPU.
case ${1:-comp} in
stop) exec systemctl --user stop meego ;;
soft) GPU= ;;
comp|full) GPU=${1:-comp} ;;
*) echo "usage: $0 [comp|full|soft|stop]" >&2; exit 2 ;;
esac
systemctl --user is-active -q meego && { echo "a MeeGo session already runs; stop it first: $0 stop" >&2; exit 1; }
systemctl --user reset-failed meego 2>/dev/null
[ -x "$HOME/Xwayland-kbase" ] && [ -d "$HOME/mesa-kbase-csf" ] || GPU=
exec systemd-run --user --unit=meego --collect --setenv=MEEGO_ROOT="$HOME/meego-arm64" \
    --setenv=MEEGO_GPU="$GPU" "$HOME/meego-arm64-host/meego-ut-run"
E
echo "Installed. On the phone: ~/meego-arm64-run, and ~/meego-arm64-run stop"
