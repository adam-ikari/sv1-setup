# audio: 内置扬声器音效

一个固定 EQ（25 Hz 高通、低频/中高频增益、-1 dB 安全削波），只作用于内置扬声器。
没有常驻 daemon：开关和路由变化都由 systemd path unit 触发一次。

## 数据流

```
~/.config/sv1audiorc  [General] Enabled
        │ sv1-audio.path
        ▼
sv1-audio-apply.service ──► sv1-audio-route --apply
        ▲                       │
        │                       ├─ pw-dump: 默认 sink 的 active route
        │                       ├─ 只有 Speaker 才启用, 其余一律禁用(fail-closed)
        │                       └─ pw-metadata -n filters: filter.smart.disabled
        │
/run/user/$UID/sv1-audio/route-changed ◄── sv1-audio-notify ◄── udev sound change
        │ sv1-audio-route.path
        └──► sv1-audio-apply.service
```

状态写在 `$XDG_RUNTIME_DIR/sv1-audio/status`，两个设置页都显示这一行。

## 文件

| 文件 | 作用 |
|---|---|
| `sv1-speaker-eq.conf` | WirePlumber smart filter：filter-chain 图，初始 `filter.smart.disabled = true` |
| `sv1-audio.path` | 监视开关文件 `sv1audiorc` |
| `sv1-audio-route.path` | 监视 udev 放下的触发文件 |
| `sv1-audio-apply.service` | oneshot，运行 helper |
| `90-sv1-audio.rules` | sound `change` 事件触发 notifier |
| `sv1-audio-notify` | root helper：给每个登录用户放触发文件 |
| `../runtime/audio-route/` | `sv1-audio-route`（Rust）：路由判定、metadata 写入、状态文件 |
| `../config/sv1-settings.c` | 键名/默认值/校验/文案的唯一来源（`audio.enabled`） |

## 交付状态（release 33）

| 项 | 状态 |
|---|---|
| EasyEffects | 已删除（预设、service、launcher crate、spec 依赖） |
| 效果链 | `sv1-speaker-eq.conf`，默认禁用，只有内置扬声器才启用 |
| 路由门控 | `sv1-audio-route`（Rust，8 个单元测试） |
| 触发 | 开关 path unit + udev notifier path unit，无常驻 daemon |
| 设置页 | KCM 与 GNOME 页各一个开关 + 状态行 |
| 软件测试 | `tests/smoke-audio.sh`、KConfig 往返、全量 `tests/run-all.sh` |
| RPM | `./image/build.sh rpm` 构建主包与 `sv1-setup-gnome` 子包 |
| 真机验证 | **未做**，见 [`HARDWARE-CHECKLIST.md`](HARDWARE-CHECKLIST.md) |

## 文档

- [`PLAN-driver-vs-easyeffects.md`](PLAN-driver-vs-easyeffects.md)：为什么用驱动层替代 EasyEffects。
- [`APPROVAL-REQUEST.md`](APPROVAL-REQUEST.md)：批准范围（已批准）。
- [`SIZE-COMPARISON.md`](SIZE-COMPARISON.md)：体积对比。
- [`EXIT-CODES.md`](EXIT-CODES.md)：helper 的退出码、状态行与触发链。
- [`HARDWARE-CHECKLIST.md`](HARDWARE-CHECKLIST.md)：真机上要确认什么、失败时收集什么。

软件侧测试：`tests/smoke-audio.sh`，全量：`tests/run-all.sh`。
