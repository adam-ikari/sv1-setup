---
id: sv1-gnome-support-matrix
title: "SV1 GNOME 支持矩阵：痛点按系统分类"
category: project
status: active
tags: [gnome, support-matrix, sv1]
created: "2026-12-23T11:20:15"
updated: "2026-12-23T13:01:28"
---

<!-- compiled_truth -->
# SV1 GNOME 支持矩阵：痛点按系统分类

2026-12-23 整理。判断依据是代码与文档；本机 DMI 为 AZW SER，不是 SV1 笔记本，
标「需真机」的项在这里无法验证，验收步骤见 [[sv1-real-hardware-pending]] 与 CHECKLIST.md。

## 1. 输入（触摸板/键盘）

- 痛点：圆形触摸板的环形滚动手势不支持；GNOME 设置项不全。
- 现状：已实现。环形滚动判定在 `daemon/sv1-touchpad.c`（持续、弯曲、达到弧度的手势才触发，
  触发期间冻结指针），双指拖动由 `wheelpad/` 的补丁提供；设置定义在
  `config/sv1-settings.c`（触摸板共 10 项：enabled、two-finger-drag、drag-speed、
  sensitivity、ring-inner、invert、two-finger-scroll、device、debug、keyboard.jp106）。
- 前端：KDE KCM 有独立页；GNOME 页（`gnome/src/main.c`）只显示其中 5 项
  （enabled、two-finger-drag、drag-speed、sensitivity、ring-inner），invert、
  two-finger-scroll、device、debug 没有控件。
- 缺口：GNOME 页覆盖不全；环形滚动的手感（触发阈值、速度）需真机调。
- 本机可做：把剩余设置补进 GNOME 页并跑容器自检。需真机：手势手感与误触。

## 2. 生物识别（红外人脸）

- 痛点：GNOME 侧几乎不可用。
- 现状：`authface/` 提供 face-auth / face-enroll / face-auth-gtk，PAM 已接 `sudo` 与 KDE 锁屏，
  SDDM 登录界面和 GDM 都未配置（CHECKLIST 已列）。
- 缺口：GDM 登录/解锁的 PAM 接入；GNOME 页只有一个「打开人脸设置」按钮。
- 本机可做：PAM 配置与文档。需真机：红外相机识别率。

## 3. 电源与散热（含 28W TDP）

- 痛点：电源管理粗糙、边界条件反直觉；28W 需要解锁。用户决定：风扇管理接入 TLP，
  电源管理由 TLP 接管。
- 现状：
  - `power/panafanpwr/` v0.4 经 acpi_call 写 EC，支持 power-profiles-daemon 与 tuned-ppd。
    28W 解锁在 EC 电源模式里：`perf` = SEFM/SEPL 0x00（功耗墙解锁、DPTF 关闭），`eco` = 0x01。
  - TLP 接管已做代码层：`power/tlp/50-sv1.conf`（AC=performance、电池=low-power）、
    `power/tlp/install-tlp.sh`（装 TLP、mask PPD/tuned、写 drop-in、切来源、可 `--rollback`）。
  - `runtime/fan-curve` 新增 `PROFILE_SOURCE=tlp`：读 platform_profile（没有就读 AC 状态）
    选风扇曲线；`SYNC_POWER_MODE=1` 时通过 panafanpwrd socket 同步 EC 电源模式（perf/eco）。
- 需要接受：mask PPD 后 GNOME/KDE 的电源档位开关会消失。TLP 不管 SV1 的 EC 风扇，
  风扇仍由 sv1-fan-curve 控制，只是跟随 TLP 的档位。
- 本机可验证：`cargo test -p sv1-fan-curve`（13 项，含 TLP 映射）、`bash -n install-tlp.sh`。
- 需真机：platform_profile 是否存在、28W 实测、风扇曲线、回滚后桌面开关恢复。
  见 `power/tlp/README.md` 的验收清单。

## 4. CPU 调度（不公平调度）

- 痛点：默认不是非公平调度。
- 现状：`bazzite-tuning` 已有共享设置表、CLI（apply/status/toml）、GNOME 页与 KDE KCM，
  但 apply 要手动跑，Bazzite 默认仍是 EEVDF。
- 缺口：没有自动生效机制（开机/登录自动 apply 或发行版默认 scx_loader 配置）。
- 本机可做：设计并实现自动 apply（systemd 或默认配置），容器可验证；
  真机只需确认 `/sys/kernel/sched_ext/root/ops` 为 scx_lavd。

## 5. 桌面集成（设置页放哪里）

- KDE：KCM 可注册进系统设置，已做（`bazzite-tuning/kcm/`）。
- GNOME：gnome-control-center 没有第三方面板接口（GNOME 明确只接受发行版补丁）。
  调研过的可注册面板：
  - ALT Linux **Tuner**：插件式控制中心（Tuner.Addin，编译成共享库），GNOME 风格，
    但 Fedora/Bazzite 仓库里没有，需要自己打包。
  - elementary **Switchboard**：插件式设置面板，同样不在 Fedora 仓库。
  - **GNOME Tweaks**：不可注册，只是独立应用。
- 结论：不引入第三方控制中心。GNOME 上保留独立 Adw 应用（已做）；
  若要多一个系统入口，可做 GNOME Shell 扩展（Quick Settings + 偏好窗口），这是官方支持的扩展路径。


## Timeline

- time: 2026-12-23T11:20:15
  kind: decision
  summary: "Created this page: SV1 GNOME 支持矩阵：痛点按系统分类"
  source: created via brain create-page
  affects: [sv1-gnome-support-matrix]

- time: 2026-12-23T11:24:13
  kind: decision
  summary: Rewrote compiled_truth to the new best understanding
  source: user pain points 2026-12-23
  affects: [sv1-gnome-support-matrix]

- time: 2026-12-23T13:01:28
  kind: decision
  summary: Rewrote compiled_truth to the new best understanding
  source: "sv1-worker 2026-12-23: TLP 接管"
  affects: [sv1-gnome-support-matrix]
