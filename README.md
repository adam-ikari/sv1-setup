# SV1 圆形触摸板滚动（Bazzite / KDE Plasma 6）

让松下 Let's Note CF-SV1 的圆形触摸板支持「沿边缘画圈滚动」，并能在 KDE 系统设置里调节灵敏度。正常指针移动、双指轻触右键都保留；双指滚动改为「双指拖动窗口」。

## 架构

全部组件都装进**系统分层**（RPM 层），不再依赖 home 目录里的部署：

- **[wheelpad-go](https://github.com/kuroiko0429/wheelpad-go)**（MIT，作者 kuroiko）：接管真实触摸板，把普通输入原样转发到 `LetsNote-Virtual-Pad`，环形滚动通过 `LetsNote-Virtual-Wheel` 发出，双指拖动通过 `LetsNote-Virtual-Drag` 发出。`wheelpad/two-finger-drag.patch` 是本机新增的双指拖动补丁。
- **KDE 设置模块**：系统设置 → 输入设备 →「触摸板环形滚动」（环形滚动、双指拖动与速度、灵敏度、环形半径）和「SV1 内置键盘」（JP106 映射开关），两个独立页面。
- **配置桥接**：`sv1-config-sync.path` 监视 `~/.config/sv1touchpadrc`，把设置换算后写入 `~/.config/wheelpad/config.toml` 并重启 `wheelpad.service`，即时生效。
- **常驻组件**：`sv1-fan-curve` 与 `sv1-sync-config` 是静态 Go 程序；`sv1-autobrightness` 是纯 std Rust 程序（内存安全，约 2.5 MB RSS）。都不启动外部命令；Go 的 D-Bus 依赖已 vendored，容器内构建无需联网。
- **电源管理**：上游 [panafanpwr](https://sr.ht/~szern/panafanpwr/) v0.4（GPL-3.0-or-later，源码 vendored 在 `power/panafanpwr/`，见 `NOTICE.md`）通过 `acpi_call` 写 EC，按 KDE/tuned-ppd 的电源配置切换 `perf`/`eco` 与风扇曲线。`acpi_call` 每次开机按当前内核从 `power/acpi_call-src/` 重编译，不产生内核版本相关的构建产物。

早期自带的 C 代理守护进程已从包中移除；`udev/70-sv1-touchpad.rules` 只保留给 wheelpad-go 读真实触摸板的 uaccess 权限。

## 安装到系统分层

```bash
cd ~/project/sv1-setup
./image/build.sh rpm                 # 容器内按目标系统构建 RPM（Go 依赖已 vendored，可离线）
sudo rpm-ostree install ./output/bazzite-sv1-tweaks-1.0.0-*.rpm
sudo systemctl reboot
```

完整镜像层：`./image/build.sh image` → 推送仓库 → `rpm-ostree rebase ostree-unverified-registry:<仓库>`。干净 clone 也可直接构建，不需要预先生成任何中间产物。

## 设置

系统设置里可调：

| 项目 | 说明 |
| --- | --- |
| 环形滚动 | 开关 |
| 双指拖动窗口 | 开关；双指按下滑动移动窗口，轻触仍是右键 |
| 拖动速度 | 50 = 原速 |
| 灵敏度 | 0–100，映射为 30°–4° 每格滚轮 |
| 环形起始半径 | 默认 55%，小于该半径不触发 |

配置在用户 home（`~/.config/sv1touchpadrc`、`~/.config/wheelpad/config.toml`），因为服务和设置模块都以普通用户运行，每个用户可有自己的偏好，不需要提权。

## 电源与睡眠

- `panafanpwr status` 显示 `mode: perf|eco`、`fan: auto|override:N`、`system_power_profile`。
- 合盖策略由 `power/bazzite-power/bazzite-power-state` **统一裁决**：udev/acpid 事件只触发重新求值，最终动作完全来自 KDE `powerdevilrc` + 当前电源/盖/外接屏状态；logind 对合盖一律 `ignore`，避免事件直判和双重挂起。
- 系统升级若重置了 `/usr/local/bin`，运行 `./power/install-power-state.sh` 恢复裁决脚本。该脚本也会重新设置 SELinux 规则：`/var/lib/sv1-acpi-call/*.ko` 必须是 `modules_object_t`（否则 systemd 服务加载模块会被 AVC 拒绝），`loader.sh` 必须是 `bin_t`。
- 盒盖/电源键唤醒在 `/etc/bazzite-power/wakeup-allowlist`（`PNP0C0D`、`PNP0C0C`），不会被 Bazzite 的 `limit-wakeup-sources.service` 误禁。

## 三档电源语义（SV1）

| 档位 | CPU (EPP) | 封装功耗 | 风扇 |
| --- | --- | --- | --- |
| 平衡（游戏/日常） | `balance_power`（适度限频，把功耗让给核显） | 解锁 28W | 温度曲线，10% 起步 |
| 性能（开发） | `performance`（全开） | 解锁 28W | 独立温度曲线，20% 起步 |
| 省电 | `power` | eco ~10W | 静音曲线 |

平衡档通过自定义 tuned 配置 `tuned/sv1-balanced-gaming` 实现（系统设置里仍显示「平衡」）。新装/升级后运行 `./tuned/install.sh` 安装该映射与配置。

## 风扇噪音校准

一次性用内置麦克风测量各档转速的噪音，给出建议上限（不会持续监听）：

```bash
sv1-fan-calibrate            # 直接显示内置测量结果
sv1-fan-calibrate --measure  # 在本机重新测量（安静环境）
```

内置结果：40%/60% ≈ -43.7 dB，80% ≈ -39.3 dB，100% ≈ -33.8 dB；按 -35 dB 阈值建议上限 80–90%。平衡模式默认 `eco` 功耗 + `cool` 风扇曲线（避免上游 `quiet` 曲线过热）。

## 温度→转速曲线

默认使用 **固件静音曲线**：平衡模式 = `eco` 功耗 + `quiet` 风扇曲线，空闲时风扇停转，负载时固件自动控制，且睡眠唤醒后自动恢复。这是最安静且温度安全的方案（同功耗下 `quiet` 比 `cool` 约高 10°C，但在 eco ~10W 限制下约 60°C）。

`sv1-fan-curve.service` 是按电源档位区分的温度曲线：平衡档最低 10% 后随温度升，性能档最低 20% 且更激进，省电档交回固件静音曲线。配置在 `/etc/sv1-fan-curve.conf`，重装/升级后运行 `./fan/install.sh` 恢复（含 SELinux 标签）。手动转速 ≤2% 会被 EC 忽略并视为「交回自动曲线」。

## 自动亮度

Plasma 6.8 的 PowerDevil 没有自动亮度功能，本包自带 `sv1-autobrightness.service`（纯 std Rust 守护进程，无 GC、无异步 runtime，约 2.5 MB RSS）：

- 读 ACPI 环境光传感器 `acpi-als`（屏幕上方），2 秒采样一次；
- 亮度输出独立以 20 Hz 插值，目标变化在 1.5 秒内 smoothstep 缓入缓出，稳定后不再写入；
- 手动拖亮度滑块或系统自动变暗时暂停 60 秒；屏幕空闲变暗期间完全不写入；
- 曲线、采样间隔、最低/最高亮度在 `/etc/sv1-autobrightness.conf` 配置；
- KDE 系统设置 → 显示与监视器 →「SV1 自动亮度」可开关并调最低/最高亮度。

## 常用命令

```bash
systemctl --user status wheelpad
journalctl --user -u wheelpad -f
panafanpwr status
systemctl status sv1-acpi-call.service panafanpwrd-ppd.service
sudo /usr/bin/sv1-touchpad --help       # 旧调试工具（已不参与运行）
make -C daemon check                    # 纯软件自测
```

## 回滚

```bash
sudo rpm-ostree uninstall bazzite-sv1-tweaks && sudo systemctl reboot
```

## 许可证

本仓库代码 MIT；内含 wheelpad-go（MIT）、panafanpwr（GPL-3.0-or-later）、acpi_call（GPL-3.0-or-later），原作者版权与 LICENSE 均保留。
