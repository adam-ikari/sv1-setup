# TLP 接管 SV1 电源管理

目标：电源策略交给 TLP，风扇与 EC 功耗限制仍由我们自己的 `sv1-fan-curve` /
`panafanpwrd` 控制，但**跟随 TLP 选的档位**。

## 文件

| 文件 | 作用 |
|---|---|
| `50-sv1.conf` | 装到 `/etc/tlp.d/50-sv1.conf`：AC 用 `performance` 平台档，电池用 `low-power` |
| `install-tlp.sh` | 安装 TLP、mask PPD/tuned、写 drop-in、把 `sv1-fan-curve` 切到 TLP 来源 |

## 数据流

```
TLP ──写──> /sys/firmware/acpi/platform_profile   （固件有 platform profile 时）
  │                  │
  │                  └──> sv1-fan-curve（PROFILE_SOURCE=tlp）
  │                            ├─ 选风扇曲线（performance / balanced / power-saver）
  │                            └─ 通过 panafanpwrd socket 设 EC 电源模式：
  │                                 perf = 功耗墙解锁（28W）、eco = DPTF 限制生效
  └──没有 platform profile 时，sv1-fan-curve 退回读 AC 在线状态
```

## 为什么要 mask PPD/tuned

TLP 与 power-profiles-daemon / tuned / tuned-ppd 写同一批 CPU 参数（governor、EPP、
platform profile、boost），同时运行结果不确定。`install-tlp.sh` 默认 mask 它们；
`--keep-ppd` 保留（只建议调试用）。

**代价**：GNOME / KDE 的电源档位开关来自 PPD 的 DBus 接口，mask 之后桌面上的
「省电 / 平衡 / 性能」选择会消失（电池信息仍在）。这正是 TLP 接管要换掉的东西。

## 回滚

```bash
sudo ./install-tlp.sh --rollback
```

停止 TLP、删除 drop-in、unmask PPD/tuned，并把 `/etc/sv1-fan-curve.conf` 改回
`PROFILE_SOURCE=panafanpwr`、`SYNC_POWER_MODE=0`。

## 真机验收（需要 SV1 硬件）

本机不是 SV1（DMI AZW SER），以下只能在真机上跑：

- [ ] `cat /sys/firmware/acpi/platform_profile`：插电为 `performance`，电池为 `low-power`
      （若文件不存在，说明固件没有 platform profile，只能按 AC 状态回退）。
- [ ] `sudo tlp-stat -p` 显示 TLP 正在管理 CPU 与平台档位。
- [ ] `panafanpwr status` 的电源模式随档位变化：性能/平衡为 `perf`，省电为 `eco`。
- [ ] 高负载时 package power 能到 28W（`turbostat` 或 `powerstat`），温度与风扇跟随曲线。
- [ ] 拔插电源、合盖/开盖后风扇与档位都跟着变。
- [ ] 卸载 TLP 回滚后，桌面电源开关恢复。
