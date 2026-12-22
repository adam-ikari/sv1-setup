---
id: sv1-real-hardware-pending
title: "SV1 实机待办：唤醒源、合盖策略、28W TDP"
category: project
status: active
tags: [hardware, pending, sv1]
created: "2026-12-23T05:16:49"
updated: "2026-12-23T05:17:04"
---

<!-- compiled_truth -->
# SV1 实机待办：唤醒源、合盖策略、28W TDP

2026-12-22 记录：当前工作机 DMI 为 `AZW SER`，不是 SV1 笔记本（没有电池、盖子、EC），
这三项无法在本机执行，等 Quadra 安排真机后按 CHECKLIST.md 的验收项逐条跑。
已有实现与验收步骤都在 `CHECKLIST.md`，本页只记「为什么没做、等什么、怎么验」。

## 1. 唤醒源收窄

- 现状：`power/sv1-wakeup` + `sv1-wakeup.service`（含 sleep hook）负责设置。
- 固件限制：只有盖子 `LID0` 是 ACPI 唤醒源，且开/合共用一条 GPE，无法只保留开盖唤醒；
  因此策略是 `LID0=disabled`、内置键盘 `serio0=enabled`、USB/xHCI 全 disabled。
- 真机验收（CHECKLIST.md「睡眠与唤醒」）：
  - `cat /sys/bus/platform/devices/PNP0C0D:00/power/wakeup` → `disabled`
  - `cat /sys/bus/serio/devices/serio0/power/wakeup` → `enabled`
  - `for d in /sys/bus/usb/devices/*/power/wakeup; do cat "$d"; done` → 全 `disabled`
  - 菜单睡眠后合盖不再被唤醒；开盖后按键盘可唤醒；醒着合盖能正常睡眠。

## 2. 合盖/开盖策略

- 现状：电源状态由 `bazzite-power-state` 求值，合盖、插拔电源、外接屏变化时重算一次；
  `/var/lib/bazzite-power/state` 的 mtime 是事件证据。
- 真机验收：
  - `ls -l /usr/local/bin/bazzite-power-state` 指向 `/usr/bin/bazzite-power-state`
  - 合盖/开盖、插拔电源、接入/移除外接屏后 `stat -c '%y %n' /var/lib/bazzite-power/state` 会更新
  - logind 的 HandleLidSwitch* 与桌面电源设置一致（合盖睡眠；外接屏/扩展坞时的行为要单独确认）

## 3. 28W TDP

- 现状：panafanpwr 经 acpi_call 写 EC，平衡档要求 CPU `balance_power` 且 28W 限制已解锁。
- 真机验收（CHECKLIST.md「三档电源与风扇」）：
  - 平衡/性能/省电三档分别检查 `panafanpwr status`、`systemctl status sv1-fan-curve`
  - 高负载下看 package power 是否到 28W、温度与风扇是否跟随；不过热降频

## 需要的环境

- 真机 SV1，root 权限
- 每项跑前后的原始输出（命令 + 输出）作为验收证据，不能截图就给文本


## Timeline

- time: 2026-12-23T05:16:49
  kind: decision
  summary: "Created this page: SV1 实机待办：唤醒源、合盖策略、28W TDP"
  source: created via brain create-page
  affects: [sv1-real-hardware-pending]

- time: 2026-12-23T05:17:04
  kind: decision
  summary: Rewrote compiled_truth to the new best understanding
  source: sv1-worker dispatch d922d117
  affects: [sv1-real-hardware-pending]
