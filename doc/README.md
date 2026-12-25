# 缸中之脑

玩法基线见[《缸中之脑玩法设计文档》V3.6](Brain-in-Glass-玩法设计文档-V3.3.md)。实施顺序和待验收工作见[任务计划](plan.md)。

## 当前范围

- **桌面试玩**：电脑本机麦克风、语音识别、自由对话和语音合成；单击投喂，双击唤醒。
- **ESP32**：LCD 视觉生命状态、时钟节律、单击投喂和本地存档。
- **Codex 在线**：电脑桥接程序发现 Codex 会话后唤醒设备，通过 Wi‑Fi 发送事件和额度状态。设备不录音、不播放，也不运行对话模型。
- **状态规则**：活力跟随五小时用量窗口剩余额度，心情跟随每周用量窗口剩余额度。昼夜随本地时钟变化。

## Mac 桌面模拟器（Apple Silicon）

首次构建需要 CMake、Xcode Command Line Tools 和 SDL2。CMake 会下载固定版本的 LVGL、Whisper.cpp、sherpa-onnx、Noto Sans SC 字体和当前桌面试玩对话模型。构建完成后，采集、识别、播放和推理在本机完成。

```sh
cmake -S . -B ../brain-in-glass-build -DCMAKE_BUILD_TYPE=Release -DVAT_DESKTOP=ON
cmake --build ../brain-in-glass-build --parallel
open "../brain-in-glass-build/desktop/Brain in Glass.app"
```

点击缸体底座中央：单击投喂，双击唤醒。语音对话使用桌面端语音入口。试玩时可说「你好呀」「今天下雨了」，再追问以观察上下文承接；「不对」「没错」按普通对话处理。桌面试玩保留明确的复述指令。

静置观察呼吸、漂浮、神经亮点、液面和气泡。昼夜由模拟时钟推进。当前桌面试玩使用 Qwen3-0.6B Q4_K_M 和 llama.cpp b13691；这是电脑端实现记录，不代表 ESP32 选型。语音合成使用 macOS `say`。对话、录音和识别数据在运行时保留于内存。

桌面模拟器的自动化用例可运行：

```sh
ctest --test-dir ../brain-in-glass-build --output-on-failure
```

养成数据保存在 `~/Library/Application Support/Brain in Glass/tank.json`。退出后自动恢复；损坏存档会保留并提示。

## 共用玩法核心

`core/brain.hpp` 定义桌面与 ESP32-S3 共用的 C++17 接口。最低验收用例：

```sh
cmake -S . -B /tmp/brain-in-vat-core -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/brain-in-vat-core
(cd /tmp/brain-in-vat-core && ctest --output-on-failure)
```

核心规则包括活力/心情额度映射、单击/双击输入、按时钟变化的昼夜状态和版本化存档。平台适配层分别负责输入、时间和持久化；ESP32 端不接入语音功能。
