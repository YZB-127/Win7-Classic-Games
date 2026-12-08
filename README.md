# Windows 7 Classic Games Suite (纯原生 C++20 + DeepSeek AI)

使用 **纯原生 C++20 + Win32 API + GDI+ + WinHTTP** 编写（零第三方库依赖），完整复刻 Windows 7 四大经典单机游戏，并深度集成 **DeepSeek-V4.1-Flash-1017** AI 辅助系统与 C++20 底层求解器。

## 核心亮点

- **四大经典游戏完整复刻**：
  1. **纸牌 (Solitaire / Klondike)**：支持翻一张 / 翻三张、拖拽/点选/双击/右键安全收牌、自动收牌与胜场扑克弹跳动画。
  2. **蜘蛛纸牌 (Spider Solitaire)**：支持单花色 / 双花色 / 四花色、任意合法同花色子顺子拆分、自动 K→A 收套与标准发牌校验。
  3. **空当接龙 (FreeCell)**：内置**微软原版 LCG 100 万牌局算法**（支持指定 `#1 ~ #1000000` 经典局号）、超级连移（Supermove）与安全自动收牌。
  4. **扫雷 (Minesweeper)**：Win7 琉璃蓝 3D 质感砖块，支持初/中/高级与自定义雷区、首步 100% 安全、双键/中键快速展开 (Chording) 与悔棋。
- **高刷丝滑引擎**：
  - 32 位预乘位图精灵缓存 + 硬件加速 `AlphaBlend` / `BitBlt`（104 张蜘蛛全盘单帧 `< 1ms`）；
  - `QueryPerformanceCounter` + `DwmFlush()` 硬件 VSync 垂直同步帧调度 + Cubic Ease-Out 牌面飞行动画；
  - Per-Monitor V2 高分屏自适应铺满视野，支持窗口最大化与 `Ctrl++ / Ctrl+- / Ctrl+0` 自由缩放。
- **DeepSeek-V4.1-Flash-1017 底层引擎辅助**：
  - **C++20 内置深度求解器**：扫雷连通分量精确 CSP 回溯全排列求解器、空当接龙 A\* 搜索求解器、纸牌/蜘蛛多步束搜索求解器；
  - **WinHTTP Keep-Alive 长连接复用 + 1-RTT 极速提示 (`F1`) / 走一步 (`F3`)**；
  - **AI 极速自动代打 (`F5`)**、**交互式 Tool Calling 深度局势分析** 与 **本地离线求解 (`H`)**。

## 编译方式（Windows MSVC C++20）

需要安装 Visual Studio（带 C++ 桌面开发工具链与 Windows SDK）：

```powershell
# 方式一：一键脚本编译
.\build.ps1

# 方式二：CMake 编译
cmake -B build
cmake --build build --config Release
```

## 配置 DeepSeek API

1. 启动 `Win7ClassicGames.exe`，点击右侧 **「API 设置」**。
2. 填入你的 API Key（或配置系统环境变量 `DEEPSEEK_API_KEY`），默认模型为 `deepseek-flash-1017`（连接官方站自动兼容 `deepseek-flash` 别名，支持任意 OpenAI 兼容接口）。
3. 配置保存在本地 `ai_config.ini`（已在 `.gitignore` 中排除，不会泄露密钥）。

## 快捷键一览

| 快捷键 | 功能 |
| --- | --- |
| `1` / `2` / `3` / `4` | 切换 纸牌 / 蜘蛛纸牌 / 空当接龙 / 扫雷 |
| `F1` / `F3` / `F5` | DeepSeek 智能提示 / AI 走一步 / AI 自动代打开关 |
| `H` | 本地 C++20 深度求解器即时提示 |
| `F2` / `Ctrl+Z` / `Ctrl+R` | 新游戏 / 无限撤销 / 重开本局 |
| `Ctrl++` / `Ctrl+-` / `Ctrl+0` | 放大 / 缩小 / 重置自适应缩放 |
| `F4` / `Esc` | 显示或隐藏 AI 侧边栏 / 返回游戏大厅 |
