# SV1-setup 检查清单

适用于 Bazzite / KDE Plasma 6 的 Panasonic Let's Note CF-SV1。建议重启后按顺序检查。

## 1. 系统层与版本

- [ ] `rpm-ostree status` 显示 `bazzite-sv1-tweaks-1.0.0-15.fc43`（或更高版本）。
- [ ] 旧的 `sv1-touchpad` 分层已移除。
- [ ] 系统升级或重启后设置仍然保留。

```bash
rpm-ostree status
```

## 2. 后台服务

- [ ] `sv1-fan-curve.service`：`active`
- [ ] `sv1-autobrightness.service`：`active`
- [ ] `jp106-remap.service`：`active`
- [ ] `sv1-acpi-call.service`：`active`
- [ ] `panafanpwrd-ppd.service`：`active`
- [ ] 用户服务 `wheelpad.service`：`active`
- [ ] 用户路径服务 `sv1-config-sync.path`：`active`

```bash
systemctl is-active sv1-fan-curve sv1-autobrightness jp106-remap \
  sv1-acpi-call panafanpwrd-ppd
systemctl --user is-active wheelpad sv1-config-sync.path
```

异常时查看日志：

```bash
journalctl -u sv1-fan-curve -u sv1-autobrightness -u jp106-remap -b --no-pager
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

## 4. KDE 设置模块

- [ ] 系统设置 → 输入设备 →「触摸板环形滚动」存在。
- [ ] 环形灵敏度、双指拖动开关/速度可调，修改后立即生效。
- [ ] 系统设置 → 键盘 →「SV1 内置键盘」存在。
- [ ] 系统设置 → 显示与监视器 →「SV1 自动亮度」存在。
- [ ] 自动亮度开关、最低/最高亮度可调。

如果页面缺失或文字未更新：

```bash
rm -rf ~/.cache/systemsettings/qmlcache
systemctl --user restart plasma-systemsettings.service 2>/dev/null || true
```

## 5. 内置键盘 JIS 106 映射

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

## 6. 自动亮度

- [ ] 环境光传感器能被识别：

  ```bash
  for d in /sys/bus/iio/devices/iio:device*; do
    printf '%s ' "$d"; cat "$d/name"
  done
  ```

  应看到 `acpi-als`。

- [ ] 遮住屏幕上方传感器时亮度逐渐降低。
- [ ] 用手电筒照射时亮度逐渐升高。
- [ ] 变化平滑，没有明显跳变或闪烁。
- [ ] 传感器约 2 秒采样一次；亮度过渡约 1.5 秒。
- [ ] 手动拖亮度滑块后，自动亮度暂停约 60 秒。
- [ ] 屏幕空闲变暗/关闭时，自动亮度不抢回控制。
- [ ] 关闭 KCM 开关后，服务不再写亮度。
- [ ] 服务内存约 2.5 MB，CPU 接近空闲。

手动观察传感器：

```bash
watch -n 0.5 'for d in /sys/bus/iio/devices/iio:device*; do \
  [ "$(cat "$d/name")" = acpi-als ] && cat "$d/in_illuminance_raw"; done'
```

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

## 8. Windows Hello / authFace

- [ ] 应用菜单能搜索到 **Face Authentication Settings**（独立 GTK 应用，不在 KDE 系统设置内）。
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

## 9. 性能基线

- [ ] `sv1-fan-curve` 每分钟 CPU 时间约 0.07 秒或更低。
- [ ] `sv1-autobrightness` 每分钟 CPU 时间约 0.15 秒或更低。
- [ ] `sv1-autobrightness` RSS 约 2.5 MB。
- [ ] 配置没有变化时，`sv1-sync-config` 不重启 wheelpad、不重写 TOML。
- [ ] 键盘代理没有丢键，连续输入正常。

```bash
systemd-cgtop -b | grep -E 'sv1-fan|sv1-auto|jp106'
```

## 10. 回滚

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
