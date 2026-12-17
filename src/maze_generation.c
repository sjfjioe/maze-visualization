/* 网格与生成：邻接关系、随机数、三种生成算法、地形和完美性验证。 */
#include "maze.h"

#include <stdlib.h>
#include <string.h>

const char *const generator_names[GEN_COUNT] = {"DFS backtracker", "Random Prim", "Kruskal"};

typedef struct { int a, b; } Edge;

/* 推进种子的状态并返回一个随机数。
 * state 是随机数发生器的当前状态，函数会原地更新。
 */
static uint32_t next_random(uint32_t *state)
{
    /* xorshift32，每次生成用自己的随机状态，相同种子可以复现实验。 */
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *state = x;
}

/* 在给定数量的候选项中等概率抽取一个下标。
 * state 保存随机状态，count 是候选项数量，必须大于 0。
 */
static int choose(uint32_t *state, int count)
{
    /* xorshift32 遍历的是 1 到 UINT32_MAX，舍去不能均分的尾部。 */
    uint32_t value, limit = UINT32_MAX - UINT32_MAX % (uint32_t)count;
    do {
        value = next_random(state);
    } while (value > limit);
    return (int)((value - 1) % (uint32_t)count);
}

/* 返回通道另一端对应的反方向。
 * direction 是格子的北、东、南、西方向之一。
 */
static Direction opposite(Direction direction)
{
    return (Direction)((direction + 2) % DIRECTION_COUNT);
}

/* 按网格坐标寻找相邻格，越界返回 -1。
 * maze 提供网格宽高，cell 是当前格编号，direction 指定查找方向。
 */
static int grid_neighbor(const Maze *maze, int cell, Direction direction)
{
    int row = cell / maze->cols, col = cell % maze->cols;
    switch (direction) {
        case NORTH: return row > 0 ? cell - maze->cols : -1;
        case EAST:  return col + 1 < maze->cols ? cell + 1 : -1;
        case SOUTH: return row + 1 < maze->rows ? cell + maze->cols : -1;
        case WEST:  return col > 0 ? cell - 1 : -1;
        default:    return -1;
    }
}

/* 检查行数和列数是否都在 10 到 100 之间。
 * cols 是列数，rows 是行数。
 */
int maze_valid_size(int cols, int rows)
{
    return cols >= MAZE_MIN_SIDE && cols <= MAZE_MAX_SIDE &&
           rows >= MAZE_MIN_SIDE && rows <= MAZE_MAX_SIDE;
}

/* 沿指定方向穿过已开的通道，遇墙或边界返回 -1。
 * maze 保存网格和通道，cell 是出发格，direction 是移动方向。
 */
int maze_neighbor(const Maze *maze, int cell, Direction direction)
{
    if (maze->passages[cell] & (1u << direction))
        return grid_neighbor(maze, cell, direction);
    return -1;
}

/* 在两个相邻格的通道掩码中同时打开对应方向。
 * maze 是要改的迷宫，a 和 b 是两个相邻格的编号。
 */
void maze_open_passage(Maze *maze, int a, int b)
{
    for (Direction d = NORTH; d < DIRECTION_COUNT; ++d) {
        if (grid_neighbor(maze, a, d) == b) {
            maze->passages[a] |= (unsigned char)(1u << d);
            maze->passages[b] |= (unsigned char)(1u << opposite(d));
            return;
        }
    }
}

/* 有观察者时把当前算法事件交给它。
 * observe 是可为空的回调，context 原样传给回调。kind 是事件类型，cell 是当前格，other 是凿墙另一端或 -1。
 */
void maze_emit(MazeObserver observe, void *context, EventKind kind, int cell, int other)
{
    if (observe) {
        MazeEvent event = {kind, cell, other};
        observe(event, context);
    }
}

/* 打通一条边，并记录这一次凿墙动作。
 * maze 是要改的迷宫，a 和 b 是通道两端，observe 和 context 用来记录凿墙。
 */
static void carve(Maze *maze, int a, int b, MazeObserver observe, void *context)
{
    maze_open_passage(maze, a, b);
    maze_emit(observe, context, EVENT_CARVE, a, b);
}

/* 随机选择一个未访问邻格并递归深入，所有邻格访问后返回上一层。
 * maze 是生成中的迷宫，cell 是当前格，seen 记录哪些格已到过。random 保存随机状态，observe 和 context 用来记录凿墙。
 */
static void visit_dfs(Maze *maze, int cell, unsigned char seen[], uint32_t *random,
                      MazeObserver observe, void *context)
{
    seen[cell] = 1;
    for (;;) {
        int options[DIRECTION_COUNT], count = 0;
        for (Direction d = NORTH; d < DIRECTION_COUNT; ++d) {
            int next = grid_neighbor(maze, cell, d);
            if (next >= 0 && !seen[next])
                options[count++] = next;
        }
        if (count == 0) return;
        int next = options[choose(random, count)];
        carve(maze, cell, next, observe, context);
        visit_dfs(maze, next, seen, random, observe, context);
    }
}

/* 从随机格开始递归回溯。
 * maze 是待生成的迷宫，random 保存随机状态，observe 和 context 用来记录凿墙。
 */
static void generate_dfs(Maze *maze, uint32_t *random, MazeObserver observe, void *context)
{
    unsigned char seen[MAZE_MAX_CELLS] = {0};
    int first = choose(random, maze->cols * maze->rows);
    visit_dfs(maze, first, seen, random, observe, context);
}

/* 标记新格，并收集它通向未访问格的候选边。
 * maze 提供网格，cell 是新接入的格子。seen 记录已接入的格子，edges 和 count 保存候选边和数量。
 */
static void add_frontier(const Maze *maze, int cell, unsigned char seen[],
                         Edge edges[], int *count)
{
    seen[cell] = 1;
    for (Direction d = NORTH; d < DIRECTION_COUNT; ++d) {
        int next = grid_neighbor(maze, cell, d);
        if (next >= 0 && !seen[next])
            edges[(*count)++] = (Edge){cell, next};
    }
}

/* 随机抽取边界边，把新格逐步接入树。
 * maze 是待生成的迷宫，random 保存随机状态，observe 和 context 用来记录凿墙。
 */
static void generate_prim(Maze *maze, uint32_t *random, MazeObserver observe, void *context)
{
    unsigned char seen[MAZE_MAX_CELLS] = {0};
    Edge frontier[2 * MAZE_MAX_CELLS];
    int count = 0;
    add_frontier(maze, choose(random, maze->cols * maze->rows), seen, frontier, &count);
    while (count > 0) {
        int index = choose(random, count);
        Edge edge = frontier[index];
        frontier[index] = frontier[--count]; /* 末尾交换，常数时间删除。 */
        if (!seen[edge.b]) {
            carve(maze, edge.a, edge.b, observe, context);
            add_frontier(maze, edge.b, seen, frontier, &count);
        }
    }
}

/* 查找并查集代表元，沿途缩短父节点链。
 * parent 保存每个格的父节点，cell 是要查找的格子。
 */
static int find_root(int parent[], int cell)
{
    while (parent[cell] != cell) {
        parent[cell] = parent[parent[cell]]; /* 路径折半压缩。 */
        cell = parent[cell];
    }
    return cell;
}

/* 随机取边，只连接当前属于不同集合的两格。
 * maze 是待生成的迷宫，random 保存随机状态，observe 和 context 用来记录凿墙。
 */
static void generate_kruskal(Maze *maze, uint32_t *random, MazeObserver observe, void *context)
{
    Edge edges[2 * MAZE_MAX_CELLS];
    int parent[MAZE_MAX_CELLS], size[MAZE_MAX_CELLS];
    int cells = maze->cols * maze->rows, count = 0, carved = 0;
    /* 每格先单独成组。只收集向东和向南的边，避免同一条边入表两次。 */
    for (int cell = 0; cell < cells; ++cell) {
        parent[cell] = cell;
        size[cell] = 1;
        int east = grid_neighbor(maze, cell, EAST);
        int south = grid_neighbor(maze, cell, SOUTH);
        if (east >= 0) edges[count++] = (Edge){cell, east};
        if (south >= 0) edges[count++] = (Edge){cell, south};
    }

    /* Fisher–Yates 随机抽取的同时处理边，不需要给边排序。 */
    while (count > 0 && carved < cells - 1) {
        int index = choose(random, count);
        Edge edge = edges[index];
        edges[index] = edges[--count];
        int a = find_root(parent, edge.a), b = find_root(parent, edge.b);
        if (a == b) continue;
        if (size[a] < size[b]) {
            int temp = a;
            a = b;
            b = temp;
        }
        parent[b] = a;
        size[a] += size[b];
        carve(maze, edge.a, edge.b, observe, context);
        ++carved;
    }
}

/* 按种子设置普通、草地和沼泽格的进入代价。
 * maze 提供种子并接收地形，weighted 非 0 时加入草地和沼泽。
 */
void maze_set_terrain(Maze *maze, int weighted)
{
    int cells = maze->cols * maze->rows;
    uint32_t random = maze->seed ^ UINT32_C(0x76a283f1);
    if (random == 0) random = 1;
    maze->weighted = weighted != 0;
    memset(maze->terrain, 1, (size_t)cells);
    if (!weighted) return;
    for (int cell = 0; cell < cells; ++cell) {
        int roll = choose(&random, 100);
        if (roll < 12) maze->terrain[cell] = 5;
        else if (roll < 35) maze->terrain[cell] = 3;
    }
}

/* 选择生成方法并验证生成的迷宫，成功返回 1。
 * maze 接收生成结果，cols 和 rows 是列数和行数，algorithm 选择算法，seed 用于复现。observe 可为空，context 原样传给回调。
 */
int maze_generate(Maze *maze, int cols, int rows, Generator algorithm,
                  uint32_t seed, MazeObserver observe, void *context)
{
    typedef void (*Generate)(Maze *, uint32_t *, MazeObserver, void *);
    static const Generate methods[GEN_COUNT] = {generate_dfs, generate_prim, generate_kruskal};
    if (!maze_valid_size(cols, rows) || (unsigned)algorithm >= GEN_COUNT) return 0;

    memset(maze, 0, sizeof *maze);
    maze->cols = cols;
    maze->rows = rows;
    maze->goal = cols * rows - 1;
    maze->generator = algorithm;
    maze->seed = seed;
    uint32_t random = seed ? seed : UINT32_C(0x6d2b79f5);
    methods[algorithm](maze, &random, observe, context);
    maze_set_terrain(maze, 0);
    return maze_is_perfect(maze);
}

/* 检查边界、通道对称、连通性以及边数是否等于格数减一。
 * maze 是待检查的迷宫，符合条件返回 1。
 */
int maze_is_perfect(const Maze *maze)
{
    if (!maze_valid_size(maze->cols, maze->rows)) return 0;
    int cells = maze->cols * maze->rows, edges = 0;
    if (maze->start < 0 || maze->start >= cells || maze->goal < 0 || maze->goal >= cells ||
        (unsigned)maze->generator >= GEN_COUNT || (unsigned)maze->weighted > 1) return 0;

    /* 先核对地形、边界和双向通道。每条边只计一次。 */
    for (int cell = 0; cell < cells; ++cell) {
        unsigned char terrain = maze->terrain[cell];
        if (terrain != 1 && (!maze->weighted || (terrain != 3 && terrain != 5))) return 0;
        if (maze->passages[cell] & ~15u) return 0;
        for (Direction d = NORTH; d < DIRECTION_COUNT; ++d) {
            if (!(maze->passages[cell] & (1u << d))) continue;
            int next = grid_neighbor(maze, cell, d);
            if (next < 0 || !(maze->passages[next] & (1u << opposite(d)))) return 0;
            if (cell < next) ++edges;
        }
    }
    if (edges != cells - 1) return 0;

    /* 边数满足条件后，从第 0 格遍历，检查能否到达所有格子。 */
    unsigned char seen[MAZE_MAX_CELLS] = {0};
    int queue[MAZE_MAX_CELLS], head = 0, tail = 0;
    queue[tail++] = 0;
    seen[0] = 1;
    while (head < tail) {
        int cell = queue[head++];
        for (Direction d = NORTH; d < DIRECTION_COUNT; ++d) {
            int next = maze_neighbor(maze, cell, d);
            if (next >= 0 && !seen[next]) {
                seen[next] = 1;
                queue[tail++] = next;
            }
        }
    }
    return tail == cells;
}

