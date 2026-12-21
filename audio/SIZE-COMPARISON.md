# 音频方案体积对比（2026-12-21）

方法：

- EasyEffects：在 `registry.fedoraproject.org/fedora:43` 容器里 `dnf install --assumeno easyeffects`，读事务汇总；单个包的 `installsize` 用 `dnf repoquery`。
- 本方案：`rpm -qpl --dump` 对 release 33 主包里音频相关文件求和。

## 全依赖闭包（裸 Fedora 43）

| 方案 | 包数 | 下载 | 安装后 |
|---|---|---|---|
| EasyEffects | 341 | 276 MiB | **1 GiB** |
| 本方案音频载荷 | 0 个新运行时依赖（复用 PipeWire/WirePlumber） | - | **462 KiB** |

## EasyEffects 效果栈本身

| 包 | 安装大小 |
|---|---|
| `easyeffects` | 8.4 MiB |
| `lsp-plugins-lv2` | 40–42 MiB |
| `lv2-zam-plugins` | 34.1 MiB |
| `calf` | 20.3 MiB |
| `lv2-mdala-plugins` | 3.0 MiB |
| 合计 | 约 **106 MiB** |

## 本方案音频载荷（472,956 B）

| 文件 | 字节 |
|---|---|
| `/usr/bin/sv1-audio-route` | 394,800 |
| `/usr/lib64/qt6/plugins/plasma/kcms/systemsettings/kcm_sv1audio.so` | 41,672 |
| `/usr/libexec/sv1-settings` | 32,152 |
| `/usr/share/wireplumber/wireplumber.conf.d/51-sv1-speaker-eq.conf` | 2,617 |
| `sv1-audio-notify` + 3 个 unit + udev 规则 + desktop | 约 1,600 |

## 口径

- 1 GiB 是**裸 Fedora** 的上限：闭包里有 Qt、GTK、PipeWire 等共享库，Bazzite 上大多已经存在。可比的是效果栈本身约 106 MiB。
- EasyEffects 有完整 GUI 和几十种效果；本方案是固定 EQ（高通 + 3 段 + 安全削波），只作用于内置扬声器。
- 本方案不新增运行时依赖，PipeWire 与 WirePlumber 是 Bazzite 自带的。

Hash：release 33，spec commit `f097740`。
