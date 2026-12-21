# 音频真机验证清单（SV1）

release 33 起，内置扬声器音效是 WirePlumber smart filter + `sv1-audio-route` 路由门控，EasyEffects 已删除。
本清单只覆盖需要在真机上确认的部分；软件侧测试见 `tests/smoke-audio.sh` 与 `tests/run-all.sh`。

前提：已安装 release 33，WirePlumber 在跑，`sv1-audio.path` 与 `sv1-audio-route.path` 已启用。

## 0. 状态

```bash
systemctl --user status sv1-audio.path sv1-audio-route.path sv1-audio-apply.service
cat "${XDG_RUNTIME_DIR}/sv1-audio/status"
pw-metadata -n filters
```

- [ ] 改一次开关或插拔一次耳机后，`status` 文件存在且是一行中文状态。
- [ ] `pw-metadata -n filters` 里能看到 `filter.smart.disabled`。

## 1. 内置扬声器

拔掉耳机、HDMI 和蓝牙，播放音乐：

- [ ] `status` 为 `生效: 内置扬声器 (...)`。
- [ ] `filter.smart.disabled` 为 `false`。
- [ ] 声音正常，无明显破音。
- [ ] 关闭设置页的开关 → `status` 变为 `未生效: 开关已关闭 (...)`，音效消失，声音仍正常。
- [ ] 再打开 → 恢复生效。

## 2. 耳机

插上耳机：

```bash
udevadm monitor --subsystem-match=sound   # 另开一个终端，插拔时看 change 事件
stat -c '%y %n' "${XDG_RUNTIME_DIR}/sv1-audio/route-changed"
```

- [ ] udev 有 sound change 事件。
- [ ] `route-changed` 的 mtime 更新。
- [ ] `status` 为 `未生效: ...`，括号里是实际的 route 名。
- [ ] `filter.smart.disabled` 为 `true`。
- [ ] 耳机声音正常，不带 EQ。
- [ ] 拔出耳机 → 自动恢复 `生效`。

## 3. HDMI

接 HDMI 输出并把默认输出切过去：

- [ ] `status` 为 `未生效: ...`。
- [ ] HDMI 声音正常。

## 4. 蓝牙 / USB

- [ ] 切到蓝牙或 USB 输出后 `status` 未生效，声音正常。

## 5. SELinux（最可能出问题的地方）

```bash
sudo ausearch -m AVC -ts recent | grep -i -E 'audio|udev'
journalctl -b | grep -i 'sv1-audio'
```

- [ ] `sv1-audio-notify` 在 `/run/user/*/sv1-audio` 下的 mkdir/touch/chown 没有被 AVC 拒绝。
- [ ] 若被拒绝：保存 AVC 原文，需要给 udev 域补一条写用户 runtime 目录的策略。

## 6. 两个桌面

- [ ] KDE 声音设置：只有「内置扬声器音效增强」一个开关 + 状态行，没有打开 EasyEffects 的按钮。
- [ ] GNOME「SV1 设置」：同样的一个开关 + 状态行。
- [ ] 在一边改开关，另一边重新打开后显示相同的值。

## 7. 失败时收集什么

```bash
pw-dump > /tmp/pw-dump.json
cat "${XDG_RUNTIME_DIR}/sv1-audio/status"
journalctl --user -u sv1-audio-apply -b --no-pager
systemctl --user cat sv1-audio-route.path sv1-audio.path
udevadm info -q property -p /sys/class/sound/card0
```

`pw-dump.json` 里默认 sink 的 `Route` 描述字符串是本机匹配的依据；SV1 真机上的实际名称（Speaker / Headphones / HDMI 的确切拼写）开发机无法得知，请把这些字符串贴回仓库，`sv1-audio-route` 的匹配规则据此收紧。
