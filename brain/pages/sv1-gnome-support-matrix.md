---
id: sv1-gnome-support-matrix
title: "SV1 GNOME 支持矩阵：痛点按系统分类"
category: project
status: active
tags: [gnome, support-matrix, sv1]
created: "2026-12-23T11:20:15"
updated: "2026-12-23T11:24:13"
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

- 痛点：电源管理粗糙、边界条件反直觉；28W 需要解锁。
- 现状：`power/panafanpwr/` v0.4 经 acpi_call 写 EC，同时支持 power-profiles-daemon
  与 tuned-ppd（GNOME 默认 PPD、KDE 用 tuned-ppd）。28W 解锁就在 EC 电源模式里：
  `perf` = SEFM/SEPL 0x00（power limits unlocked, DPTF disabled），
  `eco` = 0x01；`power/panafanpwr/conf/panafanpwrd.conf` 把 balanced 配成
  `power_mode = perf` + quiet 风扇。`runtime/` 的 bazzite-power-state 在合盖、插拔电源、
  外接屏变化时重新求值。
- 缺口：没有 SV1 专用的电源/风扇界面（KCM 与 GNOME 页都没有），只能跟桌面电源档位走；
  28W 是否真正生效、风扇曲线边界（50°C/95°C、皮肤温度）都需要真机测（CHECKLIST §7）。
- 本机可做：给 GNOME/KDE 加一个只读状态页（当前档位、power_mode、风扇）。需真机：功耗墙与温度。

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
