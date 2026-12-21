# 测试结果记录

## 2026-12-21 · 全量（含容器）

命令：`SV1_CONTAINER_SMOKE=1 ./tests/run-all.sh`

结果：**passed=12 skipped=0 failed=0**，exit 0。运行时的 commit：`0a6f6bf`。

环境：Ubuntu 22.04 主机（GTK 4.6 / Adw 1.1、无 Qt6/KF6），容器检查用 docker + `registry.fedoraproject.org/fedora:43`。

| 检查 | 结果 |
|---|---|
| touchpad daemon | PASS |
| shared settings | PASS |
| DRY | PASS |
| systemd units（15 个） | PASS |
| RPM dry run | PASS |
| audio driver | PASS |
| GNOME smoke（窗口 + desktop 入口 + 控件） | PASS |
| GNOME install paths | PASS |
| KDE smoke（RPM 内 KCM 产物） | PASS |
| container GNOME build（Fedora 43） | PASS |
| installed RPM launch（GNOME 子包） | PASS |
| installed main RPM（%post、音频 unit） | PASS |

被测 RPM 的 sha256：

```
9c35f21fa891b3015373fa7aab1411433a8fda68fa988053fa96908532d6c08b  bazzite-sv1-tweaks-1.0.0-33.fc43.x86_64.rpm
40f98b002d0125b210c94454aec5e68f8f6892390a393dcdb5c23ccfbb2af6a0  sv1-setup-gnome-1.0.0-33.fc43.x86_64.rpm
```

注意：容器运行只证明软件侧与打包；音频路由门控在真机上的行为仍需按
[`audio/HARDWARE-CHECKLIST.md`](../audio/HARDWARE-CHECKLIST.md) 验证。
