# SV1-setup 检查清单

适用于 Bazzite(KDE Plasma 6 与 GNOME 两个版本)的 Panasonic Let's Note CF-SV1。建议重启后按顺序检查。

## 1. 系统层与版本

- [ ] `rpm-ostree status` 显示 `bazzite-sv1-tweaks-1.0.0-32.fc43`（或更高版本）。
- [ ] GNOME 版: `rpm -q sv1-setup-gnome` 有输出（KDE 版不需要这个子包）。
- [ ] 旧的 `sv1-touchpad` 分层已移除。
- [ ] 系统升级或重启后设置仍然保留。

```bash
rpm-ostree status
```

## 2. 后台服务

- [ ] `sv1-fan-curve.service`：`active`
- [ ] `jp106-remap.service`：`active`
- [ ] `sv1-acpi-call.service`：`active`
- [ ] `sv1-wakeup.service`：`active`
- [ ] `panafanpwrd-ppd.service`：`active`
- [ ] 用户服务 `wheelpad.service`：`active`
- [ ] 用户路径服务 `sv1-config-sync.path`：`active`

```bash
systemctl is-active sv1-fan-curve jp106-remap sv1-acpi-call sv1-wakeup panafanpwrd-ppd
systemctl --user is-active wheelpad sv1-config-sync.path
```

异常时查看日志：

```bash
journalctl -u sv1-fan-curve -u jp106-remap -b --no-pager
journalctl --user -u wheelpad -b --no-pager
```

## 3. 触摸板

- [ ] 单指沿圆形触摸板边缘绕圈可以滚动页面。
- [ ] 正常单指指针移动流畅，不会意外触发滚动。
- [ ] 双指轻触仍为右键。
- [ ] 双指滚动已关闭，不会和双指拖动冲突。
- [ ] 双指拖动可以平滑移动窗口。
- [ ] 三指/四指手势仍然可用。
- [ ] 外接鼠标不受影响。

若 wheelpad 日志有手势记录但指针不动，通常是虚拟指针设备失效：

```bash
systemctl --user restart wheelpad.service
```

## 4. 桌面设置模块（KDE / GNOME）

- [ ] KDE: 系统设置 → 输入设备 →「触摸板环形滚动」存在。
- [ ] KDE: 环形灵敏度、双指拖动开关/速度可调，修改后立即生效。
- [ ] KDE: 系统设置 → 键盘 →「SV1 内置键盘」存在。
- [ ] GNOME: 应用网格 →「SV1 设置」能打开（`sv1-setup-gtk`）。
- [ ] 两个桌面读写同一份配置: 在一边改灵敏度，另一边重新打开后显示相同值。

如果页面缺失或文字未更新：

```bash
rm -rf ~/.cache/systemsettings/qmlcache
systemctl --user restart plasma-systemsettings.service 2>/dev/null || true
```

## 5. 内置键盘 JIS 106 映射

先确认代理在运行、虚拟键盘已创建：

```bash
systemctl is-active jp106-remap
grep -i 'Name="JP106 Keyboard Map"' /proc/bus/input/devices
journalctl -u jp106-remap -b --no-pager | tail -20
```

- [ ] `jp106-remap` 为 `active`，且 `/proc/bus/input/devices` 中有 `JP106 Keyboard Map`。
- [ ] `¥` 输出 `$`
- [ ] `Shift + ¥` 输出 `|`
- [ ] `\` 输出 `\`，`Shift + \` 输出 `_`
- [ ] `;` 输出 `;`，`Shift + ;` 输出 `+`
- [ ] `@` 输出 `@`，`Shift + @` 输出反引号 `` ` ``
- [ ] `Shift + 7` 输出 `'`
- [ ] `Shift + 0` 输出 `0`
- [ ] `Shift + -` 输出 `=`
- [ ] 半角/全角键切换输入法（Ctrl+Space）
- [ ] 無変換 → PageUp
- [ ] 変換 → PageDown
- [ ] かな → 语音输入键
- [ ] 先松开 Shift 后松开 ¥，不会卡住虚拟 Shift
- [ ] USB/蓝牙外接键盘完全不受影响

## 6. 内置扬声器音效

- [ ] KDE 声音设置或 GNOME「SV1 设置」里有「内置扬声器音效增强」开关。
- [ ] 开关打开、输出为内置扬声器时，状态行显示「生效: 内置扬声器」。
- [ ] 插上耳机后状态行变为「未生效」，耳机声音不带 EQ。
- [ ] HDMI 输出时同样不生效。
- [ ] 关闭开关后效果链停用，耳机与扬声器都不受影响。

真机细节（SELinux、耳机/HDMI 的实际 route 名）见 [`audio/HARDWARE-CHECKLIST.md`](audio/HARDWARE-CHECKLIST.md)。

## 7. 三档电源与风扇

### 平衡档

- [ ] CPU 使用 `balance_power`，SV1 的 28W 限制已解锁。
- [ ] 风扇低噪，核心/皮肤低于 50°C 时约 10%。
- [ ] 温度升高后风扇平滑提升，不会固定转速。

### 性能档

- [ ] CPU 使用 `performance`，功耗上限全开。
- [ ] 风扇曲线更激进，高负载下能及时降温。

### 省电档

- [ ] 整体进入低功耗模式。
- [ ] 风扇交回固件静音曲线，不强制固定转速。

### 温度安全

- [ ] 空闲时没有明显风扇噪音。
- [ ] 高负载下没有因风扇不转导致过热降频。
- [ ] 有效温度同时考虑 CPU 核心和皮肤传感器。
- [ ] 核心温度接近 95°C 时风扇拉到 100%。

```bash
panafanpwr status
systemctl status sv1-fan-curve --no-pager
cat /etc/sv1-fan-curve.conf
```

### 事件触发重算

判定逻辑不改；合盖、插拔电源、外接屏变化时只重新求值一次。

- [ ] `/usr/local/bin/bazzite-power-state` 指向 `/usr/bin/bazzite-power-state`。
- [ ] 合盖/开盖、插拔电源、接入/移除外接屏后，`/var/lib/bazzite-power/state` 的修改时间会更新。

```bash
ls -l /usr/local/bin/bazzite-power-state
stat -c '%y %n' /var/lib/bazzite-power/state
```

### 睡眠与唤醒

这台机器的固件只把盖子（LID0）暴露为 ACPI 唤醒源，而且开/合共用同一条 GPE，无法只保留“开盖唤醒”。为避免「菜单睡眠 → 合盖 → 被唤醒 → 放进包里过热」：

- [ ] `LID0` 唤醒为 `disabled`。
- [ ] 内置键盘 `serio0` 唤醒为 `enabled`。
- [ ] 所有 USB 设备和 xHCI 控制器唤醒为 `disabled`。
- [ ] 菜单 → 睡眠 → 合盖，机器保持睡眠，不会被合盖唤醒。
- [ ] 开盖后按一次内置键盘任意键即可唤醒。
- [ ] 醒着时合盖会正常进入睡眠。

```bash
cat /sys/bus/platform/devices/PNP0C0D:00/power/wakeup
cat /sys/bus/serio/devices/serio0/power/wakeup
for d in /sys/bus/usb/devices/*/power/wakeup; do cat "$d"; done
systemctl status sv1-wakeup --no-pager
```

电源键与插电在 s2idle 下不是有效唤醒源（固件未注册 `_PRW`），按固件限制处理，不修改固件。

## 7. Windows Hello / authFace

首次使用必须先在「SV1 人脸识别」里录入，否则 PAM 会直接回退到密码。当前只接入了锁屏（PAM 服务 `kde`）和 `sudo`；SDDM 登录界面（PAM 服务 `sddm`）未配置。

```bash
grep -n 'face-auth' /etc/pam.d/sudo /etc/pam.d/kde
```

- [ ] 两条 PAM 规则都指向 `/usr/bin/face-auth`。
- [ ] 系统设置 →「安全与隐私」→「SV1 人脸识别」存在。
- [ ] 该页能显示当前用户，并提供「录入 / 重新录入」「测试识别」「高级设置」。
- [ ] 应用菜单仍能搜索到 **Face Authentication Settings**（高级设置用的独立 GTK 应用）。
- [ ] GUI 能看到红外摄像头预览。
- [ ] GUI 的 Enroll / Improve Matching / Test 可用。
- [ ] `sudo` 可以通过人脸认证。
- [ ] 锁屏可以通过人脸认证。
- [ ] 密码认证仍然可用。
- [ ] 摄像头可见光和红外灯正常工作。
- [ ] 录入新用户或更新人脸数据后认证仍正常。

```bash
sudo -k && sudo true
face-auth --verify chenzhaodi
```

备份文件：

- `/etc/pam.d/sudo.face-auth.bak`
- `/etc/pam.d/kde.face-auth.bak`

## 8. 性能基线

- [ ] `sv1-fan-curve` 每分钟 CPU 时间约 0.07 秒或更低。
- [ ] 配置没有变化时，`sv1-sync-config` 不重启 wheelpad、不重写 TOML。
- [ ] 键盘代理没有丢键，连续输入正常。

```bash
systemd-cgtop -b | grep -E 'sv1-fan|jp106'
```

## 9. 回滚

如果新版本异常，可以在 GRUB 中选择上一个 OSTree 部署：

```bash
rpm-ostree status
```

确认上一个部署正常后，可固定回滚：

```bash
rpm-ostree rollback
```

authFace 卸载脚本：

```bash
sudo /tmp/opencode/authFace/uninstall.sh
```

> `/tmp` 中的脚本可能被系统清理；长期保留请复制到安全目录。
