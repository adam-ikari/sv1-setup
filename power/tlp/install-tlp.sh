#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# Hand SV1 power management over to TLP:
#   - install tlp (Fedora/Bazzite), mask power-profiles-daemon and tuned/tuned-ppd
#   - install the SV1 TLP drop-in (platform profile on AC/BAT)
#   - switch sv1-fan-curve to PROFILE_SOURCE=tlp so the fan curve and the EC
#     power mode (28W unlock) follow TLP instead of the masked PPD
#
#   sudo ./install-tlp.sh            # full takeover
#   sudo ./install-tlp.sh --keep-ppd # only add TLP + the SV1 fan source
#   sudo ./install-tlp.sh --rollback # undo the takeover and restore PPD/tuned
set -euo pipefail

if [[ ${EUID} -ne 0 ]]; then
    exec sudo -- "$0" "$@"
fi

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
FAN_CONF=/etc/sv1-fan-curve.conf
TLP_DROPIN=/etc/tlp.d/50-sv1.conf
KEEP_PPD=0
ROLLBACK=0

for arg in "$@"; do
    case "$arg" in
        --keep-ppd) KEEP_PPD=1 ;;
        --rollback) ROLLBACK=1 ;;
        *)
            echo "用法: $0 [--keep-ppd|--rollback]" >&2
            exit 2
            ;;
    esac
done

set_fan_conf() { # key value
    if grep -q "^$1=" "$FAN_CONF" 2>/dev/null; then
        sed -i "s|^$1=.*|$1=$2|" "$FAN_CONF"
    else
        printf '%s=%s\n' "$1" "$2" >> "$FAN_CONF"
    fi
}

if [[ $ROLLBACK -eq 1 ]]; then
    echo "== 回滚：恢复 PPD/tuned，移除 TLP drop-in =="
    systemctl disable --now tlp.service tlp.socket 2>/dev/null || true
    rm -f "$TLP_DROPIN"
    systemctl unmask power-profiles-daemon.service tuned.service tuned-ppd.service 2>/dev/null || true
    set_fan_conf PROFILE_SOURCE panafanpwr
    set_fan_conf SYNC_POWER_MODE 0
    systemctl try-restart sv1-fan-curve.service 2>/dev/null || true
    echo "完成。PPD/tuned 已恢复，TLP 已停用。"
    exit 0
fi

echo "== 安装 TLP =="
if command -v dnf >/dev/null 2>&1; then
    dnf install -y tlp tlp-rdw
elif command -v rpm-ostree >/dev/null 2>&1; then
    rpm-ostree install tlp tlp-rdw
    echo "注意：rpm-ostree 需要重启（或 rpm-ostree apply-live）后 TLP 才可用。"
else
    echo "没有 dnf/rpm-ostree：请先手动安装 TLP。" >&2
    exit 1
fi

if [[ $KEEP_PPD -eq 0 ]]; then
    echo "== 让 TLP 接管：mask power-profiles-daemon / tuned / tuned-ppd =="
    # TLP and PPD/tuned write the same CPU knobs; running both is undefined.
    systemctl mask --now power-profiles-daemon.service 2>/dev/null || true
    systemctl mask --now tuned.service 2>/dev/null || true
    systemctl mask --now tuned-ppd.service 2>/dev/null || true
else
    echo "== --keep-ppd：保留 PPD/tuned（TLP 与它们会抢同一批值） =="
fi

echo "== 写入 TLP drop-in =="
install -Dm644 "$HERE/50-sv1.conf" "$TLP_DROPIN"

echo "== 启用 TLP =="
systemctl enable --now tlp.service
tlp start

echo "== sv1-fan-curve 改为跟随 TLP =="
if [[ -f "$FAN_CONF" ]]; then
    set_fan_conf PROFILE_SOURCE tlp
    set_fan_conf SYNC_POWER_MODE 1
    systemctl try-restart sv1-fan-curve.service 2>/dev/null || true
else
    echo "缺少 $FAN_CONF：先安装 bazzite-sv1-tweaks。" >&2
    exit 1
fi

echo
echo "== 完成 =="
tlp-stat -s | sed -n '1,12p'
echo "查看平台档位: cat /sys/firmware/acpi/platform_profile"
echo "查看风扇跟随: systemctl status sv1-fan-curve --no-pager"
echo "回滚: sudo $0 --rollback"
