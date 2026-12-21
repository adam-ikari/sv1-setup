# 测试说明

## 默认

```bash
./tests/run-all.sh
```

不需要 root、不需要容器，几分钟内跑完：

| 检查 | 证明什么 |
|---|---|
| `daemon` | 触摸板环形滚动 selftest、事件过滤、inotify 配置重载（含实际应用新值） |
| `config` | 共享设置库：键表、校验、ini 读写、原子写、no-op 不写盘 |
| `check-dry.sh` | 键名、默认值和标签只在 `config/sv1-settings.c` 定义 |
| `check-systemd-units.sh` | 全部 unit 通过 `systemd-analyze verify` 且都被 spec 打包 |
| `check-rpm-dry-run.sh` | source tarball + `%prep` 可跑，spec 定义两个二进制包 |
| `smoke-audio.sh` | 路由判定（Speaker 开、耳机/HDMI/蓝牙关）、filter 图结构、udev notifier |
| `smoke-gnome.sh` | GTK 页构建、Xvfb 窗口、desktop 入口真正启动、控件自测 |
| `check-gnome-install.sh` | spec 的 GNOME `%files` 与 meson install 路径一致 |
| `smoke-kde.sh` | 有 Qt6 就编译 KCM；否则校验已构建 RPM 里的 KCM 产物 |

`exit 77` 表示跳过，不是失败。

## Opt-in 容器检查

需要 docker、能访问 Fedora 仓库，以及 `output/` 里已构建的 RPM：

```bash
./image/build.sh rpm          # 或在有 docker 的机器上跑 packaging/build-rpm-in-container.sh
export SV1_CONTAINER_SMOKE=1
./tests/run-all.sh
```

| 脚本 | 证明什么 |
|---|---|
| `smoke-container-gnome.sh` | 在目标发行版家族里 `meson` 编译 GTK 页（默认 `fedora:43`，`SV1_CONTAINER_IMAGE` 可换） |
| `smoke-rpm-install.sh` | 干净容器安装 `sv1-setup-gnome`，`rpm -V` 后从打包的 desktop 入口启动 |
| `smoke-rpm-install-main.sh` | 干净容器安装主包，检查 `%post` 对 PAM/模型路径的改动与音频 unit |

容器检查会拉镜像并安装依赖，耗时几分钟，所以默认不跑。

最近一次全量（含容器）结果记录在 [`RESULTS.md`](RESULTS.md)。

## 需要真机

音频路由门控、耳机/HDMI 插拔、SELinux 只能在 SV1 硬件上确认，见
[`audio/HARDWARE-CHECKLIST.md`](../audio/HARDWARE-CHECKLIST.md)。
