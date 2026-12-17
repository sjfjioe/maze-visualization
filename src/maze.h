/* 公共接口：所有算法用格子编号 row * cols + col，编号从 0 开始。 */
#ifndef MAZE_H
#define MAZE_H

#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MAZE_MIN_SIDE 10
#define MAZE_MAX_SIDE 100
#define MAZE_MAX_CELLS (MAZE_MAX_SIDE * MAZE_MAX_SIDE)
#define BENCHMARK_TRIALS 20

typedef enum { NORTH, EAST, SOUTH, WEST, DIRECTION_COUNT } Direction;
typedef enum { GEN_DFS, GEN_PRIM, GEN_KRUSKAL, GEN_COUNT } Generator;
typedef enum {
    SEARCH_BFS, SEARCH_DFS, SEARCH_ASTAR_MANHATTAN, SEARCH_ASTAR_EUCLIDEAN,
    SEARCH_BIDIRECTIONAL, SEARCH_DIJKSTRA, SEARCH_COUNT
} SearchAlgorithm;
typedef enum { EVENT_CARVE, EVENT_OPEN, EVENT_VISIT, EVENT_PATH } EventKind;

typedef struct {
    int cols, rows;
    int start, goal;
    Generator generator;
    uint32_t seed;
    int weighted;
    unsigned char passages[MAZE_MAX_CELLS]; /* 第 d 位为 1 表示该方向畅通。 */
    unsigned char terrain[MAZE_MAX_CELLS];  /* 进入此格的代价为 1、3 或 5。 */
} Maze;

typedef struct {
    EventKind kind;
    int cell;
    int other; /* 仅凿墙事件使用，表示通道的另一端。 */
} MazeEvent;

typedef void (*MazeObserver)(MazeEvent event, void *context);

typedef struct {
    int path_cells; /* 为 0 表示没有路径，否则 path 按起点到终点排列。 */
    int path[MAZE_MAX_CELLS];
    int visited;    /* 从开放集合取出处理过的不同格子数。 */
    int cost;       /* 所经格子的进入代价之和，不计起点。 */
} SearchResult;

typedef struct {
    int steps, visited, cost;
    double milliseconds;
} SearchMetrics;

typedef struct {
    double steps, visited, cost, milliseconds;
} AverageMetrics;

typedef struct {
    uint32_t seed;
    SearchMetrics metrics[SEARCH_COUNT];
    double corridor, junction_percent, dead_end_percent;
    int longest;
} BenchmarkTrial;

typedef struct {
    int cols, rows, start, goal, weighted;
    uint32_t seed;
    AverageMetrics metrics[GEN_COUNT][SEARCH_COUNT];
    double corridor[GEN_COUNT], longest[GEN_COUNT];
    double junction_percent[GEN_COUNT], dead_end_percent[GEN_COUNT];
    BenchmarkTrial trials[GEN_COUNT][BENCHMARK_TRIALS];
} Benchmark;

extern const char *const generator_names[GEN_COUNT];
extern const char *const search_names[SEARCH_COUNT];

/* 算法同步执行，通过可选回调记录事件。传 NULL 即无动画开销。 */
/* 选择生成方法并验证生成的迷宫，成功返回 1。 */
int maze_generate(Maze *maze, int cols, int rows, Generator algorithm,
                  uint32_t seed, MazeObserver observe, void *context);
/* 统一调度寻路，填写路径、访问格数及地形代价。 */
int maze_search(const Maze *maze, SearchAlgorithm algorithm, SearchResult *result,
                MazeObserver observe, void *context);
/* 有观察者时把当前算法事件交给它。 */
void maze_emit(MazeObserver observe, void *context, EventKind kind, int cell, int other);
/* 检查行数和列数是否都在 10 到 100 之间。 */
int maze_valid_size(int cols, int rows);
/* 沿指定方向穿过已开的通道，遇墙或边界返回 -1。 */
int maze_neighbor(const Maze *maze, int cell, Direction direction);
/* 在两个相邻格的通道掩码中同时打开对应方向。 */
void maze_open_passage(Maze *maze, int a, int b); /* a、b 必须是相邻格。 */
/* 检查边界、通道对称、连通性以及边数是否等于格数减一。 */
int maze_is_perfect(const Maze *maze);
/* 按种子设置普通、草地和沼泽格的进入代价。 */
void maze_set_terrain(Maze *maze, int weighted);
/* 把验证通过的迷宫和起终点写入文本流。 */
int maze_write(FILE *file, const Maze *maze);
/* 在临时迷宫中解析并校验存档，成功后替换输出对象。 */
int maze_read(FILE *file, Maze *maze);
/* 把墙、地形和起终点编码为 24 位 BMP 图片。 */
int maze_write_bmp(FILE *file, const Maze *maze);

/* 返回毫秒计时值，供耗时差值与动画时钟使用。 */
double maze_now_ms(void);
/* 在当前迷宫和相同端点上取得各算法的指标。 */
int maze_compare(const Maze *maze, SearchMetrics results[SEARCH_COUNT]);
/* 每种生成方法取二十个种子，保留原始记录并求均值。 */
int maze_benchmark(int cols, int rows, int start, int goal, uint32_t seed, int weighted,
                   Benchmark *summary);
/* 把每个样本的形态和寻路指标逐行写入 CSV。 */
int maze_write_csv(FILE *file, const Benchmark *summary);
/* 运行一百张迷宫的批量验收和特殊样例，成功返回退出码 0。 */
int verify_all(void);
/* 解析验收或实验命令，并返回进程退出码。 */
int maze_command_line(int argc, char *argv[]);

#ifdef __cplusplus
}
#endif
#endif
