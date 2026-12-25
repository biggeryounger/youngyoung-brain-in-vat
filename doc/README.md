# 缸中之脑

本项目正在重建为 Codex 桌面会话的 ESP32 视觉伴侣。电脑运行 Codex 和本地桥接程序；ESP32 通过 Wi‑Fi 接收会话状态与额度快照。设备不承载对话模型，也不处理语音。

## 当前功能设计

- 五小时用量窗口剩余百分比驱动活力。
- 每周用量窗口剩余百分比驱动心情。
- 昼夜只按设备本地时钟变化。
- 单击投喂，双击打开或激活 Codex。
- Codex 会话活跃时唤醒设备并显示 Agent 状态。
- 断网后保留本地动画、时钟节律、投喂记录和最近有效额度快照。

当前实现为 D01 的电脑端演示。后续端到端场景见[任务计划](plan.md)，系统与硬件边界见[ESP32 实现方案](缸中之脑%20ESP32%20实现方案.md)。

## D01 · macOS 桌面试玩

从仓库根目录运行 `python3 desktop/companion.py serve`，在浏览器打开终端显示的
`http://127.0.0.1:8765`。需要 macOS、Python 3.9 或更新版本、Xcode Command Line Tools 的 `cc` 和本机 Codex 桌面应用。
如端口已占用，可加 `--port 8766`。

启动时桌面桥接编译 [共享核心](../core/brain.c)。核心负责状态切换、完成与错误反馈的回落，
并按扫描行输出 160 × 128 的 RGB565 像素。浏览器显示这些像素与真实 Codex 状态。
写实像素素材位于 [brain-sprite.png](../core/brain-sprite.png)，C 核心通过
[配色和像素索引](../core/brain_sprite.h) 使用同一素材。ESP32 上板时沿用此核心，并按最终屏幕规格适配输出。

打开 Codex 后，脑体从「未连接」切到「平静漂浮」。回合联动使用 Codex Hooks：

1. 从仓库根目录运行 `python3 desktop/companion.py hooks` 生成配置。
2. 将输出合并到 Codex 配置目录的 `hooks.json`，默认目录为 `~/.codex`。
   已有同名事件时，将生成的条目追加到该事件数组。命令引用当前工作树的绝对路径。
3. 在 Codex 桌面打开「设置 → Hooks」，审核并信任生成的命令。
4. 打开一个本地会话，按 [D01 真实验收步骤](plan.md#d01--打开-codex-唤醒脑体并显示会话状态)
   操作，并对照 Codex 当前状态和画面。页面收到首条 Hook 后会显示「已收到 Codex 会话事件」。

桥接用等待输入工具的预执行事件表示 `waiting`，用失败的模型请求表示 `error`。
这两条事件需在目标桌面版实测。实时画面按最近发出 Hook 的本机会话更新。
切换到未发出事件的历史会话时，桌面 App Server 的独占 stdio 暂无法提供侧栏焦点。

Hook 仅保存事件名、状态、序号和散列后的会话标识。审批由 Codex 正常处理。
要停用回合接入，可在 Codex 设置禁用对应 Hook，或移除生成的条目。

[Codex Hooks 文档](https://learn.chatgpt.com/docs/hooks)
