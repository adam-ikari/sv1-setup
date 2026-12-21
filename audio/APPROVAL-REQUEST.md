# 音频方案批准请求（quadra）

日期 2026-12-21。结论来自 [`PLAN-driver-vs-easyeffects.md`](PLAN-driver-vs-easyeffects.md)。
状态：**已批准（quadra 2026-12-21）：方案一 + 最小效果图**。

## 要你决定的两件事

1. **方案一（推荐）**：用 WirePlumber smart filter + PipeWire filter-chain 替代 EasyEffects，只挂在内置扬声器路径上。
   **方案二（兜底）**：整条删掉 EasyEffects，不做音效增强。
2. 若批方案一：首版效果图只做 25 Hz 高通 + 低频/中高频 EQ + limiter（响度补偿留到有 LV2 依赖时），是否接受。

## 为什么推荐方案一

- 目标系统 Fedora 43 是 **EasyEffects 7.2.5** [查证: packages.fedoraproject.org]。
- 7.2.5 只有一个全局 output-device，按 **node.name** 匹配，不区分 Speaker/Headphones port；autoload 没有 fallback，切到耳机时不会卸载已加载的预设 [查证: v7.2.5 源码]。
- 所以「预设只作用于内置扬声器」在 EasyEffects 上是结构性的做不到，不是配置问题。
- WirePlumber 0.5 的 smart filter 按目标 sink 插入，且支持运行时 `filter.smart.disabled` [查证: WirePlumber 0.5.18 文档]。

## 批准后交付什么

- `audio/sv1-speaker-eq.conf`：filter-chain 预设（效果图就是配置，无 GUI）。
- `audio/sv1-audio-route`（Rust）：按 `pw-dump` 的 active route 判定，只有 Speaker 启用；耳机/HDMI/蓝牙/USB 一律禁用；写状态文件。
- 一个开关 `audio.enabled`（已在 `config/sv1-settings.c`）+ 一行状态；KCM 与 GTK 页各只留这两样。
- 删除：`audio/SV1-Internal-Speakers.json`、`audio/sv1-easyeffects.service`、`runtime/easyeffects-launcher`、spec 里的 `Requires: easyeffects`。

## 怎么证明没串到耳机/HDMI

- 路由判定单元测试：Speaker→启用；Headphones/HDMI/Bluetooth/USB→禁用；开关关→一律禁用。
- headless PipeWire 集成测试：null sink 的 Speaker/Headphones port + filter，`pw-dump` 断言只在 Speaker 下链接，`pw-metadata` 切换后断言 disabled。
- `tests/check-dry.sh` 继续保证 `audio.enabled` 的键名/默认值/文案只在 `config/sv1-settings.c`。

## 风险与兜底

- 效果图写错会没声音 → 集成测试必须先过；不过就不合并。
- 路由门控若在真机上不可靠 → 执行方案二，删掉 EasyEffects 并把音频现状写一行，不留半套。

## 不做

- 不搬 20 段 EQ，不做响度补偿（没有 LV2 依赖前），不做 EasyEffects/GNOME 扩展 UI。
- 不新增常驻 daemon；只用现有 path unit / WirePlumber policy。

## 批准方式

回复「方案一 + 最小效果图」或「方案二」即可，我按批准结果改代码并跑上面的测试。
