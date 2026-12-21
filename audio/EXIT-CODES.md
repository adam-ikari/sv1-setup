# sv1-audio-route 退出码与状态

## 命令

```bash
sv1-audio-route [--enabled true|false] [--apply] [--dry-run] [--quiet]
```

`--enabled` 省略时通过 `sv1-settings audio` 读共享设置。`--apply` 才写 metadata；`--dry-run` 只打印。

## 退出码

| 码 | 含义 | 排查 |
|---|---|---|
| 0 | 判定完成。包括「未生效」——路由不对不是错误 | `cat "$XDG_RUNTIME_DIR/sv1-audio/status"` |
| 1 | `--apply` 写 `filter.smart.disabled` 失败 | 看状态行的 `应用失败(...)`；`pw-metadata -n filters`；`systemctl --user status sv1-audio-apply.service` |
| 2 | 参数错误（未知选项、`--enabled` 缺值） | `sv1-audio-route --help` |

失败时门控仍是 fail-closed：状态不会因为写失败而变成「生效」。

## 状态文件

`$XDG_RUNTIME_DIR/sv1-audio/status`，一行：

| 前缀 | 含义 |
|---|---|
| `生效: 内置扬声器 (<route>)` | 当前输出是内置扬声器，EQ 已可处理 |
| `未生效: 开关已关闭 (<route>)` | 设置页开关关闭 |
| `未生效: 当前输出不是内置扬声器 (<route>)` | route 含 headphone / headset / hdmi / line out |
| `未生效: 无法确认是内置扬声器 (<route>)` | route 为空或无法识别（fail-closed） |

`--apply` 时追加：

| 后缀 | 含义 |
|---|---|
| `· 已应用` | metadata 写入成功 |
| `· 应用失败` | `pw-metadata` 返回非零 |
| `· 应用失败(被信号终止)` | 被信号打断 |
| `· 应用失败(pw-metadata 不可用)` | 找不到 `pw-metadata` |
| `· 应用失败(找不到 filter 节点)` | WirePlumber 还没建出 `filter.sink.sv1-speaker-eq` |

`<route>` 是默认 sink 的 active route 描述（没有时是 port 名）；把它贴回仓库可以收紧匹配规则。

## 触发链

| 触发 | 单元 |
|---|---|
| `~/.config/sv1audiorc` 变化 | `sv1-audio.path` → `sv1-audio-apply.service` |
| 耳机/HDMI 插拔（udev sound change） | `sv1-audio-notify` → `%t/sv1-audio/route-changed` → `sv1-audio-route.path` → 同一个 service |
