# 音频方案: 驱动层 vs EasyEffects(一页比较)

日期 2026-12-21。状态: **方案一已批准**(quadra), 按最小效果图实施; 路由门控不过则整条删掉 EasyEffects。
相关: `DESKTOP-REVIEW-GNOME.md` §2.4(电源范围收窄)、`config/sv1-settings.c`(共享设置表)。

## 结论

推荐**方案一(驱动层)**: WirePlumber smart filter + PipeWire filter-chain,删掉 EasyEffects。
不是偏好: EasyEffects 在目标版本上结构性地做不到「只作用于内置扬声器」。

## 已查证的事实

- Bazzite 所属的 Fedora 43 提供 **easyeffects 7.2.5** [查证: packages.fedoraproject.org]。
- 7.2.5 的 `--help`/`man easyeffects` 在本机跑不了(未安装,Ubuntu 22.04 仓库也没有该包);
  版本事实取自 Fedora 包版本 + upstream `v7.2.5` 源码 [未验证: 本机 CLI]。
- 7.2.5 只有一个全局 output-device(`GSettings output-device`,可由 `PULSE_SINK` 覆盖),
  按 **node.name** 匹配; Speaker/Headphones 通常是同一个 sink 的不同 port,
  源码不区分 port [查证: `src/stream_output_effects.cpp`]。
- 7.2.5 有 autoload(`~/.config/easyeffects/autoload/output/<device>:<profile>.json`),
  但**没有 fallback**: 切到耳机且无对应条目时不会卸载已加载的预设,管线继续作用于当前 device
  [查证: `src/presets_manager.cpp` 的 `autoload()`]。
- WirePlumber 0.5 支持 smart filters(`filter.smart`, `filter.smart.target`)和运行时
  `filters` metadata(`filter.smart.disabled`) [查证: WirePlumber 0.5.18 文档与
  `smart-equalizer.conf` 示例]。
- 本机有 PipeWire、`pw-metadata`、filter-chain 模块、`jq`、`lua`,可起无显示的
  PipeWire 会话做集成测试 [查证: 本机文件系统]。

## 比较

| | 方案一: PipeWire/WirePlumber 驱动 | 方案二: EasyEffects 7.2.5 |
|---|---|---|
| 只作用于内置扬声器 | smart filter 按目标 sink 插入;耳机/HDMI 路由由门控关闭 | **做不到**: 单节点管线,无 route 感知,无 fallback 卸载 |
| 效果图 | 需把预设改写成 biquad/limiter(响度需 LV2) | 现有 JSON 预设直接用 |
| 依赖 | pipewire/wireplumber,系统已有 | easyeffects 包 |
| UI | 一个开关 + 状态行 | 同样一个开关 + 状态行 |
| 可测试性 | 路由判定函数 + headless PipeWire 可测 | 只能测配置文件,真实隔离无法保证 |
| 失败形态 | 图写错会没声音,需集成测试兜底 | 预设串到耳机,违反硬要求 |

## 方案一的最小实现

1. **`audio/sv1-speaker-eq.conf`**: 一个 filter-chain 组件。
   `capture.props` 设 `media.class=Audio/Sink`、`filter.smart=true`、
   `filter.smart.name=sv1-speaker-eq`;`filter.graph` 只做现有预设的意图
   (25 Hz 高通、低频 +2 dB、3 kHz +2.5 dB、limiter),不搬 20 段。
   预设文件就是配置本身,无 GUI。
2. **路由门控 `audio/sv1-audio-route`(Rust, 放 runtime)**: 从 `pw-dump` 读 sink 的
   active port/route,只有 Speaker 才允许 filter;耳机、HDMI、蓝牙、USB 一律禁用。
   开关值由 `config/sv1-settings-tool get audio.enabled` 传入,helper 里不出现键名。
   写 `filter.smart.disabled` 用 `pw-metadata -n filters`,并写
   `$XDG_RUNTIME_DIR/sv1-audio/status` 供 UI 显示。
3. **触发**: `sv1-audio.path` 监视 `~/.config/sv1audiorc`(开关变更);
   路由变更走 udev sound change → `sv1-audio-notify` 给每个登录用户放一个触发文件 →
   `sv1-audio-route.path` 跑同一个 helper。不新增常驻 daemon。
   (WirePlumber 的 Lua 沙箱不允许 `os.execute`, 所以不用 Lua 调 helper。)
4. **一个开关**: `audio.enabled` 已在 `config/sv1-settings.c`;KCM audio 页与 GTK
   audio 组各只留这个开关 + 一行状态。删掉 `audio/SV1-Internal-Speakers.json`、
   `audio/sv1-easyeffects.service`、`runtime/easyeffects-launcher`、
   spec 的 `Requires: easyeffects`。
5. **失败兜底**: 门控测试不过就整条删掉(用户选项二),不留半套 EasyEffects。

## 测试(证明耳机/HDMI 不作用)

- `cargo test`: 路由判定 fixtures: Speaker→启用;Headphones→禁用;HDMI→禁用;
  Bluetooth/USB→禁用;开关关→一律禁用。
- headless PipeWire 集成: 私有 `pipewire` 实例 + null sink(Speaker/Headphones port)
  + 加载 filter,`pw-dump` 断言只在 Speaker 路由下链接,`pw-metadata` 切换后断言
  `filter.smart.disabled`。
- `tests/check-dry.sh`: 确认 `audio.enabled`、标签、默认值只出现在 `config/sv1-settings.c`。
- `tests/smoke-audio.sh`: 串起以上;EasyEffects 已删除时检查 `grep -r easyeffects`
  只剩文档/changelog。

## DRY 与尼尔森

- **DRY**: `audio.enabled` 的键名、默认值、校验和文案在 `config/sv1-settings.c`;
  filter 预设路径与路由词表也放这一层;KCM、GTK、`sv1-audio-route` 都从它取值,
  helper 通过 `sv1-settings` 读开关, 不重复键名。
- **尼尔森**: 唯一开关常显当前状态;状态行常显
  「生效于内置扬声器 / 未生效: 当前输出是耳机 / 已关闭 / 服务未运行」;
  切换即时生效且可再切回,无隐藏 Apply;不显示用不到的项。

## 待确认

1. 方案一(驱动层替换 EasyEffects),还是方案二(整条删掉,不做音效)?
2. 若方案一: 首版只做高通 + 3 段 EQ + limiter(响度补偿留到有 LV2 依赖时),可以吗?
