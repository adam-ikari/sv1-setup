# Bazzite / SV1 项目整合拆分方案（待审）

日期 2026-12-22。**只盘点, 未创建/未删除/未归档任何仓库。**

## 盘点（各仓库 HEAD）

| 仓库 | HEAD 实际内容 | 去向 |
|---|---|---|
| `better-bazzite` | 只有 `setup.sh` + README + LICENSE：用 `scx_lavd` 做不公平调度（写 `/etc/scx_loader.toml`、启用 `scx_loader.service`）。**没有**消息里说的 KDE 设置模块或 AppImage 收藏 | 功能迁入通用层，原仓库归档 |
| `bazzite-ime` | fcitx5 + 雾凇拼音的用户配置、主题、分层包清单、安装脚本 | **整体不迁移**（最终指示），原仓库归档 |
| `clash-verge-for-bazzite` | Clash Verge 安装/更新/卸载脚本 + systemd unit | **不迁移**，原仓库归档 |
| `better-bazzite-for-leptop` | 空仓库 | 归档 |
| `sv1-setup` | 触摸板/键盘/音效/人脸/电源/风扇 + KDE KCM + GNOME 页 | 保留为 SV1 层 |

## 新结构

1. **`bazzite-tuning`**（通用层，新仓库）
   - 核心：共享设置表（沿用 `config/sv1-settings.c` 的单一来源模式）、CLI、无桌面 daemon。
   - 首个功能：不公平调度（从 `better-bazzite` 迁入 `scx_lavd`），设置项为开关 + 权重档位，默认值与范围写进共享表。
   - 前端：`bazzite-tuning-kde`（KCM）与 `bazzite-tuning-gnome`（GTK4/Adw）两个子包；TTY 用 CLI 兜底。
   - 每个功能两个前端都要有开关；GNOME 缺的选项在我们自己的 Adw 页里补控件，不拿「GNOME 做不到」当理由。
2. **`sv1-setup`**（SV1 层，本仓库，保留原名）
   - 硬件特有：触摸板、键盘映射、扬声器 EQ、人脸、风扇/EC。
   - 收件箱里的 SV1 任务：唤醒源收窄、合盖/开盖策略、28W TDP。

## 不迁移与归档

| 仓库 | 处理 | 说明 |
|---|---|---|
| `better-bazzite` | 功能迁出后 `gh repo archive` | README 顶部注明由 `bazzite-tuning` 取代 |
| `bazzite-ime` | 直接归档 | 不迁移任何内容（含 fcitx5 包清单）；无替代项目，注明不再维护 |
| `clash-verge-for-bazzite` | 直接归档 | 不迁移；无替代 |
| `better-bazzite-for-leptop` | 直接归档 | 空仓库 |
| `sv1-setup` | 不归档 | 继续作为 SV1 层 |

## 历史保留

`better-bazzite` 用 `git subtree add --prefix=legacy/better-bazzite` 带进 `bazzite-tuning`，历史完整可查，再在新目录里重写功能。其余仓库不迁移内容，归档即保留历史。

## 需要你确认

1. `better-bazzite` 的 HEAD 只有 `scx_lavd` 脚本；消息里描述的 KDE 设置模块/AppImage 收藏已不在 HEAD。要我从历史提交里取回吗？
2. 新仓库用 `adam-ikari/bazzite-tuning` 这个名字、现在创建，可以吗？
3. `sv1-setup` 保留原名不归档，确认？
4. 归档仓库 README 顶部写「已被 `bazzite-tuning` 取代 / 不再维护」，可以吗？

## 状态（2026-12-22）

- [x] 盘点 4 个仓库（见上）。
- [x] 方案审核通过（quadra）。
- [x] 创建并推送 `adam-ikari/bazzite-tuning`（public）骨架：`bcb7bdc`
  - 共享设置表 + CLI + 单元测试（`config/`，`make check` 全过；首批设置 `scheduler.enabled`、`scheduler.weight`）。
  - `better-bazzite` 以 subtree 迁入 `legacy/better-bazzite`，4 个 commit 的完整历史可查。
  - 历史里的 KDE 设置模块/AppImage 收藏评估为**无价值**：KCM 是已删除的「前台优先级」功能的界面，AppImage 收藏是通用桌面杂项且上游自己已删。不重写，只保留 subtree 历史。
- [ ] KDE KCM 与 GNOME 页两个前端。
- [ ] SV1 任务：唤醒源收窄 → 合盖/开盖策略 → 28W TDP（实机）。
- [ ] 归档旧仓库，README 注明去向。

## 审完后的执行顺序

1. 建 `bazzite-tuning`，共享设置表骨架 + `scx_lavd`（subtree 迁入），KDE/GNOME 两个前端。
2. SV1 任务：唤醒源收窄 → 合盖/开盖策略 → 28W TDP（实机）。
3. 归档旧仓库，README 注明去向。
