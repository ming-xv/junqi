# Junqi AI Framework（二人军棋 C++17 博弈框架与隔离评测平台）

本仓库是一个**零第三方依赖的 C++17 二人军棋（陆战棋暗棋）选手框架与本地裁判**，配套提供基于 Python 的隔离对战与统计评测工具。

## 核心模块

- **`rules.cpp`**：实现 12×5 棋盘、公路/铁路行棋、工兵铁路转弯、行营保护、大本营锁定与完整碰子判定；连续未碰子判负（31 步规则）支持双方共用或独立计数及可配置裁决策略。
- **`protocol.cpp`**：基于标准输入输出实现军棋协议 1.0，兼容 `INFO 1.0` 与 `INFORMATION 1.0`，校验消息顺序并将时间与工作量预算传递给策略层；支持 `--silent-stderr 1` 以适配合流标准输出/错误流的对战平台。
- **`observation.cpp` / `belief.cpp`**：按己方视角维护棋盘状态，并基于公开战果与全局兵种数量约束持续追踪敌方暗子的合法类型域。
- **`strategy.cpp`**：内置 `random`（随机合法着法）与 `heuristic`（结合吃子期望与位置特征的启发式评估）两套基准策略。
- **`tools/arena.py`**：以独立进程运行选手程序与本地裁判 `junqi_referee`，双方仅接收自身布阵与协议公开事件，严格隔离私密信息。支持统计胜负平、异常/违规归因与响应耗时；当同种子、同布阵哈希的交换先后手配对达到 2 组及以上时，自动计算配对 Bootstrap 95% 置信区间。

## 目录结构

```text
junqi-framework/
├── include/junqi/
│   ├── rules.hpp            # 棋盘几何、合法着法生成、碰子表与 31 步规则
│   ├── budget.hpp           # 墙钟时间与工作量预算控制
│   ├── belief.hpp           # 敌方暗子类型约束追踪
│   ├── observation.hpp      # 选手视角棋盘与公开观测状态
│   ├── layout.hpp           # 合法随机布阵生成器
│   ├── protocol.hpp         # 协议 1.0 会话状态机
│   ├── referee.hpp          # 独立本地裁判（不链接进选手程序）
│   └── strategy.hpp         # 可插拔基准策略（random / heuristic）
├── src/                     # C++17 核心实现与命令行入口（main.cpp）
├── tools/
│   ├── referee_main.cpp     # 独立本地裁判可执行程序入口
│   ├── arena.py             # 交换先后手自动配对赛与统计脚本
│   └── differential_test.py # 独立 Python 合法着法差分测试脚本
├── tests/
│   ├── framework_tests.cpp  # C++17 核心单元测试
│   └── arena_tests.py       # 15 项 Arena 契约单元测试
├── config/default.ini       # 默认运行配置
├── build.ps1                # Windows（MinGW-w64 g++）构建脚本
└── Makefile                 # Linux / macOS 构建脚本
```

---

## 快速开始

### 1. 编译构建

**Windows**（使用 PowerShell + MinGW-w64 `g++`）：

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1
```

**Linux / macOS**（使用 `make` 与支持 C++17 的编译器）：

```bash
make all
```

构建完成后会在 `build/` 目录下生成三个可执行文件：
- `junqi_player(.exe)`：协议 1.0 选手程序（内置 `heuristic` / `random` 基准策略）
- `junqi_referee(.exe)`：独立本地裁判程序
- `junqi_tests(.exe)`：C++17 单元测试程序

### 2. 运行验证测试

Windows 构建已通过全部 C++ 框架单元测试与 15 项 Python Arena 契约测试；独立 Python 着法生成器与 C++ 裁判在 **3,120 个合成局面 / 56,217 个合法着法**上完全一致。

```powershell
# C++17 单元测试
.\build\junqi_tests.exe

# Arena 契约测试（15 项）
python tests/arena_tests.py

# 独立合法着法差分测试（3,120 局面 / 56,217 着法）
python tools/differential_test.py --referee build/junqi_referee.exe
```

### 3. 运行自动化配对赛

以 `heuristic` 对阵 `random` 进行 4 局（2 组交换先后手配对）冒烟测试（输出路径需为新建文件）：

```powershell
python tools/arena.py `
  --referee build/junqi_referee.exe `
  --player build/junqi_player.exe `
  --mode heuristic --opponent random `
  --games 4 --time-ms 200 --quiet-policy mover --quiet-count shared `
  --output results/smoke_match.json
```

---

## 接入自定义策略

在 `src/main.cpp` 中向 `ProtocolSession` 传入符合 `jq::DecisionFunction` 签名的决策函数即可。该函数接收当前 `Observer`、规则对象、随机数生成器与决策预算，返回合法的 `jq::Move`（可参考 `src/strategy.cpp` 中的 `chooseHeuristicMove` 实现）。

---

## 开源协议

本项目基于 [MIT License](LICENSE) 开源。
