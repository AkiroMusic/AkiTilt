# Changelog

Notable changes to AkiTilt are documented in this file · 本文件记录 AkiTilt 的重要变更。

## 2.0.1 — 2026-12-19

- Fixed: Auto Formant now actually drives the engine (before, only the panel cursor moved — the audio was identical to manual mode).
- Fixed: the XY pad's spectrum curve is the real post-effect spectrum (it used to draw the time-domain envelope).
- macOS: AU/Standalone ship signed like the VST3 (all three bundles ad-hoc signed); the release zip is packaged natively by the macOS runner and keeps the executable bit (fixes the v2.0.0 macOS package whose .app would not launch / lacked a signature).
- Host bypass is wired to the plugin's own Bypass parameter: bypassing keeps the reported latency so the host no longer recomputes PDC; the VST3 parameter count drops 14 → 13 (the hidden duplicate Bypass parameter is gone — automation aimed at it in old projects will not apply).
- Pitch crossing 0 st crossfades instead of clicking; the docs state plainly that Pitch ≠ 0 adds ≈ 21 ms of wet-path latency and that Dry/Wet < 100 % leaves dry and wet misaligned.
- The audio thread's IIR coefficient updates allocate nothing; returning Tilt to 0 dB flushes the filter state; non-finite input samples are zeroed.
- UI: the XY pad records automation gestures, double-click respects axis locks, knobs stay usable with lock + Auto together, knob tooltips are visible, the Save dialog reports failures and takes Enter/Esc, and the status bar reads "latency".
- Tests: processor-level cases added and over-strong assertions tightened — 86 offline assertions (engine + processor suites).
- JUCE updated to 8.0.18-security (input and XML parsing security fixes).
- Docs & repo: README/MANUAL/TECHNICAL aligned with the implementation; new CHANGELOG; LICENSE and a self-contained THIRD-PARTY-NOTICES (full OFL text plus the copyright lines measured from the TTF name tables) ship inside the zips for both platforms; maintenance-stop notice at the top of the README.
- Windows needs the Microsoft Visual C++ 2015-2022 (x64) redistributable; macOS 11 or later.

- 修复：Auto Formant 现在真正驱动引擎（此前只有面板光标在动，音频等同手动模式）。
- 修复：XY 面板 spectrum 曲线是真实的处理后频谱（此前画的是时域包络）。
- macOS：AU/Standalone 与 VST3 一样在签名后进入发布包（三 bundle 均 ad-hoc 签名）；发布 zip 由 macOS runner 原生打包、保留可执行位（修复 v2.0.0 macOS 包 .app 无法启动/缺签名的问题）。
- 宿主 bypass 接入插件自身 Bypass 参数：旁路保持上报延迟、宿主不再重算 PDC；VST3 参数数 14→13（隐藏的重复 Bypass 参数移除，旧工程对它的自动化会失效）。
- Pitch 跨 0 st 交叉淡化不再咔哒；文档如实注明 Pitch≠0 时湿路额外约 21 ms 延迟、Dry/Wet<100% 时干湿不对齐。
- 音频线程 IIR 系数更新零堆分配；Tilt 回 0 dB 清滤波器状态；非有限输入采样置零。
- UI：XY pad 录制自动化手势、双击尊重轴锁、锁+Auto 组合下旋钮可用、旋钮 tooltip 可见、Save 对话框失败提示与 Enter/Esc、状态栏 latency 措辞修正。
- 测试：新增处理器级用例并收紧失效断言（86 条离线断言，引擎 + 处理器两级）。
- JUCE 升级到 8.0.18-security（宿主输入与 XML 解析安全修复）。
- 文档与仓库：README/MANUAL/TECHNICAL 与实现对齐；新增 CHANGELOG；LICENSE 与自包含 THIRD-PARTY-NOTICES（含 OFL 全文与 TTF name 表实测版权行）随两个平台的 zip 分发；README 顶部停止维护声明。
- Windows 需 VC++ 2015-2022 (x64) 运行库；macOS 11+。

## 2.0.0 — 2026-10-02

- **Selectable FFT size (128–4096)** — trade latency for formant smoothness: 128 ≈ 2.7 ms for live/rhythmic work, 2048 (default) is the reference sound, 4096 for the smoothest morphs. Factory presets pick a character-matched size automatically.
- **Auto Formant** — a pitch detector drives the formant shift (anchor A3 = 220 Hz): higher notes get smaller, brighter formants, and the Formant knob becomes a fine offset on top. The **A** pill sits next to the X/Y locks on the pad.
- **macOS support + CI** — universal (arm64 + x86_64) VST3 / AU / Standalone, built and tested on every push by GitHub Actions for both platforms.
- Bands knob keeps its full sweep at every FFT size; 55 offline DSP assertions; preset file round-trips, stereo hardening and FFT mapping covered by regression.
- Note: the two published zips were built by CI from main@18dbd00 — tag v2.0.0 points at c935c50. GitHub marks the actual build commit with the lightweight tag `v2.0.0-binaries` when the 2.0.1 release ships (the corresponding source per GPLv3 §6).

- **FFT 尺寸可选（128–4096）**——延迟与平滑度的取舍：128 约 2.7 ms 适合实时与节奏性素材，默认 2048 为参考音色，4096 最平滑。出厂预设已按音色自动分配匹配尺寸。
- **Auto Formant**——音高检测器驱动 formant 偏移（锚点 A3 = 220 Hz）：音越高共振峰越小越亮，Formant 旋钮变为微调偏移。面板右下 **A** 药丸开启。
- **macOS 支持 + CI**——通用二进制（arm64 + x86_64）的 VST3 / AU / Standalone，双平台每次推送均由 GitHub Actions 构建并测试。
- Bands 旋钮在任何 FFT 尺寸下保持全量程；55 条离线 DSP 断言；预设文件往返、立体声加固与 FFT 映射均有回归覆盖。
- 说明：两个发布 zip 是 main@18dbd00 的 CI 构建产物——tag v2.0.0 指向 c935c50。GitHub 侧在 2.0.1 发布时以轻量 tag `v2.0.0-binaries` 标记实际构建提交（GPLv3 §6 对应源码）。
