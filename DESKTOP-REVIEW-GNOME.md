# sv1-setup 桌面支持评审: KDE → KDE + GNOME (2026-12-21)

仓库 /home/gem/project/sv1-setup (HEAD 5614871, release 31)。

## 0. 目标系统

**Bazzite**(quadra 2026-12-21)。Bazzite 默认桌面为 KDE Plasma, 同时提供 GNOME 版(基于 Bluefin/Silverblue 的 rpm-ostree 镜像)。因此:
- 系统是 rpm-ostree 只读根: 安装只能走 rpm-ostree 层叠/配套 rpm, 或用户级(~/.local/share)扩展; 不能直接改 /usr。
- GNOME 版的包名与 KDE 版不同(gnome-shell 扩展、gdm vs sddm), 打包需分前后端。
- 电源范围仍按 quadra 的收窄: 只管理 SV1 CPU 电源模式, 合盖/睡眠交给 Bazzite 自身。

## 1. 现状(按桌面依赖分类)

| 组件 | 当前实现 | 桌面依赖 |
|---|---|---|
| kcm/{触摸板,键盘,音频,人脸} | KF6 KCM (KCMUtils, QML) | **KDE 专属**: 只在 KDE 系统设置里出现 |
| daemon/sv1-touchpad.c, keyboard, udev, systemd 服务 | 原生 daemon | 无, 可共用 |
| power/bazzite-power | 读 KDE `powerdevilrc` 裁决合盖 | **KDE 专属**(GNOME 用 logind 的 `HandleLidSwitch`) |
| authface | PAM 模块 + GNOME Shell 锁屏指示扩展(已有 GNOME 部分) | 双支持但主文档偏 KDE |
| packaging/*.spec | 依赖 kf6-kcmutils/kirigami | KDE 运行依赖 |
| README/CHECKLIST | 标题即 "Bazzite / KDE Plasma 6" | 文档 |

结论: 硬件层(daemon/udev/systemd)本身与桌面无关, **KDE 绑定集中在设置界面 KCM 和电源策略读配置两处**。

## 2. 方案

**原则: 第一性原理 + YAGNI(quadra 2026-12-21)** -- 先问「必须发生什么」, 再由必然性决定最小实现; YAGNI 用来砍掉非必然的部分, 而不是砍掉必然的部分。

必然性推导:
- 设置必须持久化 → 必须有一个权威配置存储。
- 运行中的 daemon 必须感知变更并生效(事实: sv1-touchpad.c 已用 inotify 监听配置 + SIGHUP 重载) → 不需要新的通知机制。
- 两个桌面的界面必须看到同一份值 → 共用同一配置文件和键名。
- 界面必须让用户随时知道「现在是什么状态、我刚做了什么」(quadra 再收窄: EasyEffects 相关界面只要一个开关, 不另做界面, 也不保留 EasyEffects 详细设置入口)→ 尼尔森十诫: 系统状态可见(当前值+生效状态常显)、匹配现实(用用户语言)、用户可控(可撤销/恢复默认)、一致(与 KDE 页同词同序)、预防错误(越界值即时提示)、认而不是记(选项可见)、灵活高效(默认值一键)、少而美(每页只放必要项)、出错说人话(哪里错了怎么改)、帮助文档(就地提示)。
- 同一个值/同一段说明/同一校验只能在一处定义 → DRY: 共享配置键名与校验逻辑放一个库(如 sv1-config.h + 一份 JSON schema), KCM、GTK 页、CLI、daemon 都引用它; 界面文案用一份翻译/文案表, 不各写各的。
- 由以上推出: 最小实现 = 现有配置文件 + 现成重载机制 + 一个 GNOME 侧界面; D-Bus 服务、新 daemon、新通知层都不是必然的, 属于 YAGNI 砍掉的部分。

目标: 同一套硬件服务, KDE 与 GNOME 都能用, 设置页两边都有。

1. **共享后端 (YAGNI: 先不做新 daemon)**: 最短路径是让 GNOME 侧直接读写与 KCM 相同的配置文件(KConfig ini 文件可被 GLib Keyfile 读)。只有当 UI 与 daemon 需要双向即时通知时才抽 `sv1-configd`。若抽, 用最小 D-Bus 接口:
   - 权威配置写到 `/etc/sv1-setup/*.conf`(JSON/ini), 由 systemd 管理。
   - 提供 D-Bus 接口 `io.sv1.Setup.Config`(org.freedesktop 标准风格), 设置页和 daemon 都通过它读写。
   - KCM 与 GNOME 页都只做 UI。
2. **KDE 侧**: 保留现有 KCM(已是 KF6), 改为绑定上述 D-Bus。
3. **GNOME 侧**:
   - 首选 **GNOME 扩展 + libadwaita 独立应用**(`sv1-setup-gtk`, Adw 4/GTK4, 用 Blueprint/GResource), 扩展负责把入口放进 GNOME 设置(或直接提供 `gnome-shell-extension-sv1` 菜单项)。
   - 备选: GNOME 46+ 的 **system-extensions / panel menu** 不支持第三方设置页, 所以独立应用 + 扩展是常规做法。
4. **电源(范围收窄, quadra 2026-12-21)**: 只管理 SV1 的 CPU 电源模式(perf/eco、风扇曲线, 经 panafanpwr), **不包含 bazzite 的电源管理**(合盖、睡眠、powerdevilrc/logind 裁决一概不做, 交回 Bazzite/GNOME/KDE 自身)。因此无需 `sv1-powerd` 的桌面探测; 只需一个与桌面无关的入口(CLI + D-Bus 方法)设置 CPU 模式, KDE KCM 与 GNOME 页都调它。
5. **人脸解锁**: authface 已有 GNOME 锁屏指示扩展, 保持; PAM 配置两边分别处理(gdm-password / plasma 的 kscreensaver)。
6. **打包**: 一个 spec 出两个子包 `sv1-setup-kde` 与 `sv1-setup-gnome`(`gnome-shell` 扩展与 GTK4 应用), 共享 `sv1-setup-core`(daemon/udev/systemd)。

## 3. 验收

- GNOME 下: 扩展出现在顶栏菜单, 打开 GTK 设置页可改触摸板环形滚动/键盘映射/音频/人脸, 改完 daemon 立即生效(无需重启)。
- KDE 下: 现有 KCM 仍工作, 且读写同样的 `/etc/sv1-setup`。
- 电源: 两种桌面下都能设置 CPU 电源模式(perf/eco)并生效; 仓库不再接管合盖/睡眠逻辑。
- 构建: `sv1-setup-core` 不依赖任何 KF6/GTK 头文件。
- 测试: 配置读取/校验的单元测试(共享库) + 两种桌面各一个冒烟脚本。
- 可见性走查(尼尔森): 每页截图对照十条, 记录通过了哪条、哪条不适用。
- DRY 走查: `grep` 证明键名、默认值、校验只在一处定义。

## 4. 分阶段

- P1(YAGNI 最小): GNOME 下能用的设置页只需一个 GTK4/Adw 小应用直接读写现有配置文件, 不新增 daemon; 与 KCM 共用同一配置文件即可。
- P2: 打包加一个 GNOME 子包(扩展/应用), 不改 KDE 包结构。
- P3: CPU 电源模式入口(CLI 即可, 被两个界面调用)。
- 不做(除非有需求): D-Bus 服务、sv1-powerd、桌面探测、四包拆分。

## 5. 风险

- GNOME 第三方设置页入口是非官方路径, 扩展 API 随 GNOME 版本变化(需声明支持的版本区间)。
- 双桌面测试需要两个会话环境; 目前宿主只有一套, 可用容器 + Xvfb/GNOME sessions 测 UI 冒烟。
