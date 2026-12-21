# sv1-setup-gtk (GNOME 设置页)

GTK4 + libadwaita 的小设置页, 直接读写 KDE KCM 用的同一批 KConfig ini 文件:

- `~/.config/sv1touchpadrc` `[General]`: 触摸板环形滚动、双指拖动、灵敏度、起始半径、日文 106 键映射
- `~/.config/sv1audiorc` `[General]`: 内置扬声器音效

不新增 daemon, 也不新增 D-Bus 接口。`sv1-touchpad` 已经用 inotify 监听配置, `sv1-config-sync.path` 已经在写文件时触发, 所以改完即生效。

## 构建与运行

```bash
meson setup build-gnome
meson compile -C build-gnome
./build-gnome/gnome/sv1-setup-gtk
```

依赖: `gtk4 >= 4.6`, `libadwaita-1 >= 1.1`。

启动入口是 `data/io.github.sv1setup.Sv1Setup.desktop`(meson 安装到 `applications/`),
应用网格和 `gio launch` 都走它。`tests/smoke-gnome.sh` 会把整个应用装进临时 prefix,
再通过这个 desktop 文件真正启动一次。

快捷键：`Ctrl+Z` 撤销最近一次修改（与 toast 上的「撤销」是同一个 action）。

## 测试

```bash
./tests/smoke-gnome.sh   # 共享库单元测试 + 构建 + Xvfb 下的窗口冒烟
./tests/check-dry.sh     # 键名/默认值/校验/文案只在一处定义
```

尼尔森十项走查见 [NIELSEN.md](NIELSEN.md)。

## 单一来源

所有键名、默认值、范围、校验和界面文案在 `config/sv1-settings.c`。KDE KCM、触摸板 daemon 和这个 GTK 页都链接它; 加一个新设置只改这一处。
