# 待决定的三件事（2026-12-21）

每项三行：默认建议、理由、代价或兜底。回复编号 + 同意/不同意即可。

## 1. 音频：驱动层替代 EasyEffects

- 默认建议：批准方案一（WirePlumber smart filter + PipeWire filter-chain），首版只做高通 + 3 段 EQ + limiter。
- 理由：EasyEffects 7.2.5（Fedora 43）只能选输出节点，无法把预设限定在内置扬声器；smart filter 按目标 sink 插入。
- 代价或兜底：要重写效果图并做 headless PipeWire 集成测试；路由门控不过就整条删掉 EasyEffects，不留半套。

## 2. P3：CPU 电源模式 UI

- 默认建议：先不做 UI，`panafanpwr power-mode` / `fan-profile` / `status` 已经够用。
- 理由：再包一层 CLI 或页面没有第二个消费者，属于 YAGNI。
- 代价或兜底：真要做时，GTK 页加一行下拉、KCM 加一页，都调用现有 `panafanpwr`，不新写守护进程。

## 3. P4：四包拆分（core / kde / gnome）

- 默认建议：暂不拆，保持 `bazzite-sv1-tweaks` + `sv1-setup-gnome` 两个子包。
- 理由：GNOME 版已经能单独安装设置页；只有在需要「GNOME 不装 KF6」或「core 不带 GTK」时拆分才有收益。
- 代价或兜底：拆分要把主包变成元包，并验证 rpm-ostree 升级路径；没有这个需求就维持现状。

## 下一步

- 三项都同意默认：无需回复，我按默认停在这里。
- 有任何一项要改：回「1 同意 / 2 不做 / 3 先不拆」这种一行即可。

## 答复（quadra 2026-12-21）

- 1 音频：同意方案一，首版最小效果图；路由门控不过就整条删掉 EasyEffects。
- 2 P3：先不做 UI。
- 3 P4：先不拆四包。
