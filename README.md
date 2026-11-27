# SV1 圆形触摸板滚动（Bazzite / KDE Plasma 6）

让松下 Let's Note CF-SV1 的圆形触摸板支持「沿边缘画圈滚动」，并能在 KDE 系统设置里调节灵敏度。正常指针移动、双指轻触右键都保留；双指滚动改为「双指拖动窗口」（手指滑动时移动指针下的窗口，轻触仍是右键）。

## 实际方案

libinput 1.32 已为 CF-SV1 添加了 `ModelCircularTouchpad` quirk，但 KDE/KWin 目前不会把它的原生 circular scrolling 转换成滚动。因此使用针对这台机器编写的开源守护进程：

- **[wheelpad-go](https://github.com/kuroiko0429/wheelpad-go)**（MIT，作者 kuroiko）：接管真实触摸板，把普通输入原样转发到虚拟触摸板 `LetsNote-Virtual-Pad`，环形滚动通过虚拟滚轮 `LetsNote-Virtual-Wheel` 发出。
  - 本机使用 `wheelpad/two-finger-drag.patch` 增加了双指拖动窗口：双指按下并滑动时通过虚拟指针 `LetsNote-Virtual-Drag` 发出左键按下 + 相对移动；位移很小则仍按轻触处理（右键）。可在系统设置里开关，并调节拖动速度（50 = 原速）。`wheelpad/setup.sh` 会自动应用该补丁。
- 本仓库的系统分层提供：
  - `udev/70-sv1-touchpad.rules`：给登录用户读真实触摸板的权限（wheelpad-go 需要），并标记虚拟触摸板为内置触摸板；
  - KDE 设置模块（系统设置 → 输入设备 → 触摸板环形滚动）：只保留开关和灵敏度/环形半径；
  - `sv1-config-sync`：把设置里的灵敏度换算后写入 wheelpad-go 的 TOML 配置并重启服务，实现即时生效。

早期自带的 C 代理守护进程已被 `wheelpad.service` 取代，服务处于 masked 状态，保留仅为升级回滚用。

## 已部署内容（当前机器）

| 文件 | 作用 |
| --- | --- |
| `~/.local/bin/wheelpad-go` | 从源码构建的守护进程二进制 |
| `~/.config/wheelpad/config.toml` | 中心 (264,264)、deadzone 195、灵敏度（弧度）、惯性 |
| `~/.config/systemd/user/wheelpad.service` | 登录时自动启动 |
| `~/.config/systemd/user/sv1-config-sync.{path,service}` | 监视 `~/.config/sv1touchpadrc`，同步灵敏度 |
| 系统分层中的 `70-sv1-touchpad.rules` | 触摸板 uaccess 权限（必须） |
| 系统分层中的 KCM | 在系统设置中调灵敏度 |

## 灵敏度如何生效

系统设置滑杆 0–100 → 每格 30°–4° → 换算为弧度写入 `config.toml` 的 `sensitivity`；「双指拖动窗口」开关和「拖动速度」也会写入 `[gesture]`，随后自动重启 `wheelpad.service` 即时生效。

直接改文件也可以：

```bash
# 例如改为 70
sed -i 's/^Sensitivity=.*/Sensitivity=70/' ~/.config/sv1touchpadrc
# 约 2 秒后自动同步
grep '^sensitivity' ~/.config/wheelpad/config.toml
```

配置放在用户 home 是因为服务和设置模块都以普通用户运行，每个用户可以有自己的偏好；不需要提权，也不影响其他用户。

## 安装到系统分层

```bash
cd ~/project/sv1-setup
./image/build.sh rpm
sudo rpm-ostree install ./output/sv1-touchpad-1.0.0-10*.rpm
sudo systemctl reboot
```

然后部署 wheelpad-go（无需 root）：

```bash
./wheelpad/setup.sh
```

完整镜像层：`./image/build.sh image` → 推送仓库 → `rpm-ostree rebase ostree-unverified-registry:<仓库>`。

## CPU 电源管理（SV1 专属）

上游 [panafanpwr](https://sr.ht/~szern/panafanpwr/) v0.4（GPL-3.0-or-later，源码已随仓库放在 `power/panafanpwr/`，保留原作者版权与 LICENSE，构建不依赖网络；详见其中的 `NOTICE.md`）：

- 通过 `acpi_call` 写 EC，切换 SV1 的 `perf`（解除 DPTF 约 10W 限制）/`eco` 电源模式；
- 控制风扇曲线 `quiet` / `cool`；
- 跟随 tuned-ppd / power-profiles-daemon 的 `performance` / `balanced` / `power-saver`；
- 配套 `acpi_call` 内核模块按当前内核头文件在本机编译。

`acpi_call` 不需要每次内核升级手动重编：启动时 `sv1-acpi-call.service` 会按当前内核自动编译并缓存到 `/var/lib/sv1-acpi-call/<内核版本>/`（镜像里也带了一份当前内核的预编译模块作后备），随后加载模块，panafanpwrd 再跟随 tuned-ppd 的电源配置。构建前运行 `power/build-power.sh` 生成 `power/stage.tar.gz`（已 gitignore），然后按上面的 `./image/build.sh rpm` 构建即可。

安装后重启，验证：

```bash
panafanpwr status
sudo modprobe acpi_call && lsmod | grep acpi_call
```

## 合盖/电源状态裁决

`power/bazzite-power/` 存放两个脚本：`bazzite-power-state`（事件只触发重新求值，动作完全由 KDE `powerdevilrc` + 当前电源/盖/外接屏状态决定）和 `sync-kde-to-logind`（logind 对合盖一律 `ignore`，避免事件直判）。

系统升级若重置了 `/usr/local/bin`，运行：

```bash
./power/install-power-state.sh
```

盒盖/电源键唤醒保持在 `/etc/bazzite-power/wakeup-allowlist`（`PNP0C0D`、`PNP0C0C`），无需重复设置。

## 内核模块加载修复

RPM 自带的加载脚本可能用到陈旧缓存导致 `kernel mismatch`。仓库里提供按当前内核**每次重编译并加载**的版本：

```bash
./power/install-acpi-loader.sh
```

它会安装 `/var/lib/sv1-acpi-call/loader.sh`、两个 systemd drop-in，并设置 SELinux `bin_t` 标签。安装后 `panafanpwr status` 应能显示 `mode: perf/eco`、`fan: auto`。

## 常用命令

```bash
systemctl --user status wheelpad
journalctl --user -u wheelpad -f
systemctl --user restart wheelpad
sudo /usr/bin/sv1-touchpad --probe /dev/input/event3   # 校准中心/半径
```

## 回滚

```bash
systemctl --user disable --now wheelpad.service sv1-config-sync.path
sudo rpm-ostree uninstall sv1-touchpad && sudo systemctl reboot
```
