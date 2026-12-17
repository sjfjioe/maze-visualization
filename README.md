# 迷宫可视化（MazeLab）

基于 C / C++（EasyX 图形库，Windows）的**迷宫生成与路径规划可视化**课程设计项目。

程序以桌面窗口的形式，把迷宫生成与最短路搜索的每一步过程实时绘制出来，支持 6 种搜索算法同台对比、批量性能测试与结果导出。

## 功能概览

- **迷宫生成**：DFS 回溯（递归回溯）、Prim、Kruskal 三种生成算法，网格尺寸 10×10 ~ 100×100 可调，支持随机种子复现；可开启「地形/权重」模式。
- **路径搜索**：BFS、DFS、A*（曼哈顿距离）、A*（欧几里得距离）、双向搜索、Dijkstra 六种算法，生成/搜索过程逐步动画演示，速度可调、可暂停。
- **同台竞速（Race）**：同一张迷宫上让多种搜索算法并行演示，直观比较探索范围与路径优劣。
- **批量测试（Benchmark）**：对生成算法 × 搜索算法组合多次重复实验，统计步数、访问节点数、路径代价、耗时及迷宫结构指标（平均走廊、最长走廊、岔路率、死胡同率），结果可导出为 CSV（参见 `benchmark.csv`）。
- **文件操作**：迷宫的保存 / 加载（自定义格式）、界面导出 BMP 截图、批量结果导出 CSV。

## 目录结构

```
.
├── CMakeLists.txt          # 构建脚本（CMake ≥ 3.20，MSVC 或 MinGW）
├── src/                    # 全部源代码
│   ├── maze.h / maze_art.h # 数据结构与公共常量
│   ├── app.h               # 界面层与主控层之间的约定
│   ├── maze_generation.c   # 迷宫生成（DFS / Prim / Kruskal）
│   ├── path_search.c       # 路径搜索（BFS / DFS / A* / 双向 / Dijkstra）
│   ├── app_control.c       # 应用状态与操作调度
│   ├── maze_view.c         # 界面绘制、按钮、交互
│   ├── easyx_bridge.cpp/.h # 界面绘制到 EasyX 的桥接层
│   ├── maze_files.c        # 存档读写、CSV / BMP 导出
│   ├── benchmark.c         # 批量性能测试
│   └── acceptance.c        # 自检 / 验收用例
├── assets/                 # 界面素材
│   ├── maze-banner.bmp     # 顶部横幅位图
│   └── maze_art.rc         # 资源脚本
└── benchmark.csv           # 一份批量测试的示例输出
```

## 构建

环境要求：Windows、CMake ≥ 3.20、C11 / C++17 编译器（MSVC 2019+ 或 MinGW-w64），以及已安装可被 CMake 找到的 [EasyX](https://easyx.cn/)（提供 `easyx.h` 与 `easyxw` / `EasyXw` 库）。

```bash
cmake -S . -B build
cmake --build build --config Release
```

> 注意：若项目路径包含中文，MinGW Makefiles 生成器可能无法正确解析路径，请将 `-B` 指定到一个纯 ASCII 路径，例如 `cmake -B "$TEMP/MazeBuild"`。MSVC（Visual Studio 生成器）不受影响。

## 使用说明

运行生成的 `Maze.exe` 后：

1. 在顶部面板选择生成算法与网格行列数，点击生成，观察迷宫逐步开凿；
2. 选择搜索算法与起点/终点，点击搜索（或开启「竞速」比较多个算法）；
3. 使用速度按钮调节动画快慢，「比较 / 批量测试」可运行基准并导出 CSV；
4. 「保存 / 加载」用于存取自定义迷宫文件，「导出 BMP」可保存当前画面。

## 说明

- 源码与素材为本课程设计完整实现，约 2800 行 C/C++。
- 讲解视频、答辩 PPT 等演示材料未纳入本仓库。
