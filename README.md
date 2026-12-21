# SV1 设置（Bazzite：KDE Plasma 6 / GNOME）

让松下 Let's Note CF-SV1 的圆形触摸板支持「沿边缘画圈滚动」，并能在 KDE 系统设置或 GNOME 的「SV1 设置」应用里调节。正常指针移动、双指轻触右键都保留；双指滚动改为「双指拖动窗口」。

## 架构

硬件与 KDE 组件装进**系统分层**（RPM 层），不再依赖 home 目录里的部署；GNOME 设置页目前从源码安装（见「安装」）。各组件：

- **[wheelpad-go](https://github.com/kuroiko0429/wheelpad-go)**（MIT，作者 kuroiko）：接管真实触摸板，把普通输入原样转发到 `LetsNote-Virtual-Pad`，环形滚动通过 `LetsNote-Virtual-Wheel` 发出，双指拖动通过 `LetsNote-Virtual-Drag` 发出。`wheelpad/two-finger-drag.patch` 是本机新增的双指拖动补丁。
- **KDE 设置模块**：系统设置 → 输入设备 →「触摸板环形滚动」（环形滚动、双指拖动与速度、灵敏度、环形半径）和「SV1 内置键盘」（JP106 映射开关），两个独立页面。
- **GNOME 设置页**：`sv1-setup-gtk`（GTK4 + libadwaita）直接读写同一批配置文件，入口是 `io.github.sv1setup.Sv1Setup.desktop`（应用网格里的「SV1 设置」）。
- **共享设置表**：键名、默认值、范围、校验和界面文案只在 `config/sv1-settings.c` 定义；KDE KCM、GNOME 页和 `sv1-touchpad` daemon 都链接它，不各写一份。
- **配置桥接**：`sv1-config-sync.path` 监视 `~/.config/sv1touchpadrc`，把设置换算后写入 `~/.config/wheelpad/config.toml` 并重启 `wheelpad.service`，即时生效。
- **自研运行时（Rust）**：风扇曲线、配置同步、键盘映射代理与开关、电源状态与 logind 镜像全部改为 Rust；`Cargo.lock` 固定依赖版本，容器内构建。上游 `wheelpad-go` 与 `panafanpwr` 保持原样。
- **电源管理**：上游 [panafanpwr](https://sr.ht/~szern/panafanpwr/) v0.4（GPL-3.0-or-later，源码 vendored 在 `power/panafanpwr/`，见 `NOTICE.md`）通过 `acpi_call` 写 EC，按 KDE/tuned-ppd 的电源配置切换 `perf`/`eco` 与风扇曲线。`acpi_call` 每次开机按当前内核从 `power/acpi_call-src/` 重编译，不产生内核版本相关的构建产物。

EasyEffects 与 authFace 也属于 SV1-setup 这一层的交付范围：EasyEffects 由本 RPM 声明为依赖，authFace 的 PAM、模型与用户数据与本层一起验证。

## 安装

### Bazzite KDE（RPM 分层）

```bash
cd ~/project/sv1-setup
./image/build.sh rpm                 # 容器内按目标系统构建 RPM（Cargo.lock 固定 Rust 依赖）
sudo rpm-ostree install ./output/bazzite-sv1-tweaks-1.0.0-*.rpm
sudo systemctl reboot
```

### Bazzite GNOME（RPM 子包）

同一次 `./image/build.sh rpm` 也会产出 `sv1-setup-gnome-1.0.0-*.rpm`：

```bash
sudo rpm-ostree install ./output/sv1-setup-gnome-1.0.0-*.rpm
sudo systemctl reboot
```

开发时也可以直接从源码装：

```bash
meson setup build-gnome
meson compile -C build-gnome
sudo meson install -C build-gnome   # 安装 sv1-setup-gtk 与 desktop 入口
```

Bazzite 的 KDE 与 GNOME 版共用这套系统分层；两个子包读写同一批配置文件，可以并存。

完整镜像层：`./image/build.sh image` → 推送仓库 → `rpm-ostree rebase ostree-unverified-registry:<仓库>`。干净 clone 也可直接构建，不需要预先生成任何中间产物。

## 使用

| 桌面 | 入口 |
|---|---|
| KDE | 系统设置 → 输入设备 →「触摸板环形滚动」「SV1 内置键盘」；声音 →「SV1 音效增强」；「人脸解锁」页 |
| Bazzite GNOME | 应用网格 →「SV1 设置」（`sv1-setup-gtk`） |

可调项：

| 项目 | 说明 |
| --- | --- |
| 环形滚动 | 开关 |
| 双指拖动窗口 | 开关；双指按下滑动移动窗口，轻触仍是右键 |
| 拖动速度 | 50 = 原速 |
| 灵敏度 | 0–100，映射为 30°–4° 每格滚轮 |
| 环形起始半径 | 默认 55%，小于该半径不触发 |

配置在用户 home（`~/.config/sv1touchpadrc`、`~/.config/sv1audiorc`、`~/.config/wheelpad/config.toml`），因为服务和设置模块都以普通用户运行，每个用户可有自己的偏好，不需要提权。改完由现有服务自动重载（`sv1-touchpad` 用 inotify 监听配置文件，`sv1-config-sync.path` 监听文件），不需要新的 D-Bus 服务。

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

## 内置扬声器音效

**推荐结论（待批准）**：EasyEffects 7.2.5 只能选输出节点，不能区分内置扬声器与耳机/HDMI，所以下一步改用 PipeWire/WirePlumber 的 smart filter + filter-chain，只挂在内置扬声器路径上，并删掉 EasyEffects。比较见 [`audio/PLAN-driver-vs-easyeffects.md`](audio/PLAN-driver-vs-easyeffects.md)，批准请求见 [`audio/APPROVAL-REQUEST.md`](audio/APPROVAL-REQUEST.md)。

当前实现：EasyEffects 作为分层包安装，SV1 预设 `SV1-Internal-Speakers` 由本包提供：

- 25 Hz 高通、ISO226 响度补偿（-14 LUFS 参考）；
- EQ：60 Hz +2 dB、250 Hz -1.5 dB、1.2 kHz +1 dB、3 kHz +2.5 dB、8 kHz +1 dB；
- 温和压缩（2:1，-20 dB）与 -1 dB 限制器。

系统设置 → 声音 →「SV1 音效增强」可开关开机自启并打开 EasyEffects 详细设置。预设位于 `/usr/share/easyeffects/output/sv1-setup/`，首次启动由 `sv1-easyeffects.service` 复制到用户配置。

驱动层替代方案（一页比较，提案未实施）：`audio/PLAN-driver-vs-easyeffects.md`。

如果声音仍偏小，可先调整增益：

```bash
wpctl set-volume @DEFAULT_AUDIO_SINK@ 0.75
amixer -c 0 sset Speaker 80
```

## 常用命令

```bash
systemctl --user status wheelpad
journalctl --user -u wheelpad -f
panafanpwr status
systemctl status sv1-acpi-call.service panafanpwrd-ppd.service
./daemon/sv1-touchpad --help          # 旧调试工具（不随包安装，已不参与运行）
make -C daemon check                    # 纯软件自测
./tests/run-all.sh                     # 共享设置库 + GNOME/KDE 冒烟 + DRY
```

## 回滚

```bash
sudo rpm-ostree uninstall bazzite-sv1-tweaks && sudo systemctl reboot
sudo rpm-ostree uninstall sv1-setup-gnome   # 只回 GNOME 设置页
sudo ninja -C build-gnome uninstall         # 只回从源码装的 GNOME 页
```

## 许可证

本仓库代码 MIT；内含 wheelpad-go（MIT）、panafanpwr（GPL-3.0-or-later）、acpi_call（GPL-3.0-or-later），原作者版权与 LICENSE 均保留。
