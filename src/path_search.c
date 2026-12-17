/* 寻路算法：BFS、DFS、A*、双向 BFS 和 Dijkstra，共用结果及动画事件。 */
#include "maze.h"

#include <limits.h>
#include <math.h>
#include <stdlib.h>

const char *const search_names[SEARCH_COUNT] = {
    "BFS", "DFS", "A* Manhattan", "A* Euclidean", "Bidirectional BFS", "Dijkstra"
};

/* 沿前驱链回到起点，再翻转为正向路径。
 * cell 是回溯的起始格，parent 保存前驱，result 接收从起点出发的有序路径。
 */
static void trace_to_start(int cell, const int parent[], SearchResult *result)
{
    int length = 0;
    for (; cell >= 0; cell = parent[cell]) result->path[length++] = cell;
    for (int left = 0, right = length - 1; left < right; ++left, --right) {
        int temp = result->path[left];
        result->path[left] = result->path[right];
        result->path[right] = temp;
    }
    result->path_cells = length;
}

/* 共用前驱数组，选择队列实现 BFS 或选择栈实现 DFS。
 * maze 提供通道和端点，depth_first 非 0 用栈，否则用队列。result 接收搜索结果，observe 和 context 用来记录动画。
 */
static void search_walk(const Maze *maze, int depth_first, SearchResult *result,
                        MazeObserver observe, void *context)
{
    int parent[MAZE_MAX_CELLS], frontier[MAZE_MAX_CELLS];
    int head = 0, tail = 0, start = maze->start;
    for (int i = 0; i < maze->cols * maze->rows; ++i) parent[i] = -2; /* 未发现。 */
    parent[start] = -1;
    frontier[tail++] = start;
    maze_emit(observe, context, EVENT_OPEN, start, -1);

    /* 取出格子才算访问。第一次发现邻格时记下前驱。 */
    while (head < tail) {
        int cell = depth_first ? frontier[--tail] : frontier[head++];
        ++result->visited;
        maze_emit(observe, context, EVENT_VISIT, cell, -1);
        if (cell == maze->goal) {
            trace_to_start(cell, parent, result);
            return;
        }
        for (int i = 0; i < DIRECTION_COUNT; ++i) {
            /* 栈逆序压入，优先访问上、右、下、左，与 BFS 的枚举顺序一致。 */
            Direction direction = (Direction)(depth_first ? DIRECTION_COUNT - 1 - i : i);
            int next = maze_neighbor(maze, cell, direction);
            if (next < 0 || parent[next] != -2) continue;
            parent[next] = cell;
            frontier[tail++] = next;
            maze_emit(observe, context, EVENT_OPEN, next, -1);
        }
    }
}

typedef struct {
    int queue[MAZE_MAX_CELLS], parent[MAZE_MAX_CELLS];
    int head, tail;
} Wave;

/* 初始化双向 BFS 一端的队列和前驱记录。
 * wave 是要初始化的一端，start 是这一端的起点，cells 是格子总数。
 */
static void start_wave(Wave *wave, int start, int cells)
{
    for (int i = 0; i < cells; ++i) wave->parent[i] = -2;
    wave->parent[start] = -1;
    wave->queue[0] = start;
    wave->head = 0;
    wave->tail = 1;
}

/* 扩展一整层并返回与对侧交会的格子，无交会返回 -1。
 * maze 提供通道，wave 是本次扩展的一端，other 是另一端。visited 和 result 用来给两边的访问格去重，observe 和 context 用来记录动画。
 */
static int expand_layer(const Maze *maze, Wave *wave, const Wave *other,
                        unsigned char visited[], SearchResult *result,
                        MazeObserver observe, void *context)
{
    int layer_end = wave->tail, meet = -1;
    while (wave->head < layer_end) {
        int cell = wave->queue[wave->head++];
        if (!visited[cell]) {
            visited[cell] = 1;
            ++result->visited;
            maze_emit(observe, context, EVENT_VISIT, cell, -1);
        }
        for (Direction d = NORTH; d < DIRECTION_COUNT; ++d) {
            int next = maze_neighbor(maze, cell, d);
            if (next < 0 || wave->parent[next] != -2) continue;
            wave->parent[next] = cell;
            wave->queue[wave->tail++] = next;
            maze_emit(observe, context, EVENT_OPEN, next, -1);
            if (meet < 0 && other->parent[next] != -2) meet = next;
        }
    }
    return meet;
}

/* 从两端扩展较小的前沿，在交会点拼接路径。
 * maze 提供通道和端点，result 接收拼好的路径，observe 和 context 用来记录动画。
 */
static void search_bidirectional(const Maze *maze, SearchResult *result,
                                 MazeObserver observe, void *context)
{
    Wave from_start, from_goal;
    int cells = maze->cols * maze->rows;
    unsigned char visited[MAZE_MAX_CELLS] = {0};
    start_wave(&from_start, maze->start, cells);
    start_wave(&from_goal, maze->goal, cells);
    maze_emit(observe, context, EVENT_OPEN, maze->start, -1);
    maze_emit(observe, context, EVENT_OPEN, maze->goal, -1);

    while (from_start.head < from_start.tail && from_goal.head < from_goal.tail) {
        Wave *wave = &from_start, *other = &from_goal;
        if (from_goal.tail - from_goal.head < from_start.tail - from_start.head) {
            wave = &from_goal;
            other = &from_start;
        }
        /* 两侧已有搜索球互不相交。任一侧完整扩展一层后相交，距离首次可达。 */
        int meet = expand_layer(maze, wave, other, visited, result, observe, context);
        if (meet < 0) continue;
        trace_to_start(meet, from_start.parent, result);
        for (int cell = from_goal.parent[meet]; cell >= 0; cell = from_goal.parent[cell])
            result->path[result->path_cells++] = cell;
        return;
    }
}

typedef struct {
    int size;
    int cells[MAZE_MAX_CELLS], position[MAZE_MAX_CELLS];
    double priority[MAZE_MAX_CELLS], estimate[MAZE_MAX_CELLS];
} MinHeap;

/* 比较两个格子的堆优先级，用估价和编号处理平局。
 * heap 提供排序数据，a、b 是两个格子编号，a 应排在前面时返回 1。
 */
static int precedes(const MinHeap *heap, int a, int b)
{
    if (heap->priority[a] != heap->priority[b]) return heap->priority[a] < heap->priority[b];
    if (heap->estimate[a] != heap->estimate[b]) return heap->estimate[a] < heap->estimate[b];
    return a < b;
}

/* 写入堆元素，同时更新格子在堆中的位置。
 * heap 是要更新的堆，index 是堆下标，cell 是写入的格子编号。
 */
static void place(MinHeap *heap, int index, int cell)
{
    heap->cells[index] = cell;
    heap->position[cell] = index;
}

/* 插入新格或降低已有格子的优先级，然后向上调整。
 * heap 是要更新的堆，cell 是格子编号，priority 是 g+h，estimate 是 h，用于同优先级时排序。
 */
static void heap_offer(MinHeap *heap, int cell, double priority, double estimate)
{
    heap->priority[cell] = priority;
    heap->estimate[cell] = estimate;
    int index = heap->position[cell];
    if (index < 0) index = heap->size++;
    while (index > 0) {
        int parent = (index - 1) / 2, above = heap->cells[parent];
        if (!precedes(heap, cell, above)) break;
        place(heap, index, above);
        index = parent;
    }
    place(heap, index, cell);
}

/* 取出堆顶格子，用末尾元素向下调整恢复最小堆。
 * heap 是非空的最小堆，返回原堆顶格子编号。
 */
static int heap_pop(MinHeap *heap)
{
    int first = heap->cells[0], last = heap->cells[--heap->size];
    heap->position[first] = -1;
    if (heap->size == 0) return first;

    int index = 0, child = 1;
    while (child < heap->size) {
        if (child + 1 < heap->size && precedes(heap, heap->cells[child + 1], heap->cells[child]))
            ++child;
        if (!precedes(heap, heap->cells[child], last)) break;
        place(heap, index, heap->cells[child]);
        index = child;
        child = 2 * index + 1;
    }
    place(heap, index, last);
    return first;
}

/* 计算到终点的启发值，Dijkstra 使用零估价。
 * maze 提供网格和终点，cell 是当前格，algorithm 决定用哪种估价。
 */
static double heuristic(const Maze *maze, int cell, SearchAlgorithm algorithm)
{
    if (algorithm == SEARCH_DIJKSTRA) return 0;
    int dx = abs(cell % maze->cols - maze->goal % maze->cols);
    int dy = abs(cell / maze->cols - maze->goal / maze->cols);
    if (algorithm == SEARCH_ASTAR_MANHATTAN) return dx + dy;
    return sqrt((double)(dx * dx + dy * dy));
}

/* 按累计代价与启发值取出格子，用更低代价更新邻格。
 * maze 提供通道和地形，algorithm 选择估价，result 接收搜索结果。observe 和 context 用来记录动画。
 */
static void search_best_first(const Maze *maze, SearchAlgorithm algorithm, SearchResult *result,
                              MazeObserver observe, void *context)
{
    /* distance 记录当前已知的最低代价，closed 标记已经处理的格子。 */
    MinHeap heap;
    int distance[MAZE_MAX_CELLS], parent[MAZE_MAX_CELLS];
    unsigned char closed[MAZE_MAX_CELLS] = {0};
    heap.size = 0;
    for (int i = 0; i < maze->cols * maze->rows; ++i) {
        heap.position[i] = -1;
        distance[i] = INT_MAX;
    }
    int start = maze->start;
    distance[start] = 0;
    parent[start] = -1;
    double initial = heuristic(maze, start, algorithm);
    heap_offer(&heap, start, initial, initial);
    maze_emit(observe, context, EVENT_OPEN, start, -1);

    while (heap.size > 0) {
        int cell = heap_pop(&heap);
        closed[cell] = 1;
        ++result->visited;
        maze_emit(observe, context, EVENT_VISIT, cell, -1);
        if (cell == maze->goal) {
            trace_to_start(cell, parent, result);
            return;
        }
        for (Direction d = NORTH; d < DIRECTION_COUNT; ++d) {
            int next = maze_neighbor(maze, cell, d);
            if (next < 0 || closed[next]) continue;
            /* 代价按进入邻格计算。发现更便宜的走法才更新前驱和堆。 */
            int candidate = distance[cell] + maze->terrain[next];
            if (candidate >= distance[next]) continue;
            if (distance[next] == INT_MAX) maze_emit(observe, context, EVENT_OPEN, next, -1);
            distance[next] = candidate;
            parent[next] = cell;
            double estimate = heuristic(maze, next, algorithm);
            heap_offer(&heap, next, candidate + estimate, estimate);
        }
    }
}

/* 统一调度寻路，填写路径、访问格数及地形代价。
 * maze 提供通道、地形和端点，algorithm 选择算法，result 接收结果。observe 可为空，context 原样传给回调。
 */
int maze_search(const Maze *maze, SearchAlgorithm algorithm, SearchResult *result,
                MazeObserver observe, void *context)
{
    result->path_cells = result->visited = result->cost = 0;
    if (!maze_valid_size(maze->cols, maze->rows) || (unsigned)algorithm >= SEARCH_COUNT) return 0;
    int cells = maze->cols * maze->rows;
    if ((unsigned)maze->start >= (unsigned)cells || (unsigned)maze->goal >= (unsigned)cells) return 0;

    if (maze->start == maze->goal) {
        result->path[0] = maze->start;
        result->path_cells = result->visited = 1;
        maze_emit(observe, context, EVENT_OPEN, maze->start, -1);
        maze_emit(observe, context, EVENT_VISIT, maze->start, -1);
    } else {
        switch (algorithm) {
            case SEARCH_BFS:
            case SEARCH_DFS:
                search_walk(maze, algorithm == SEARCH_DFS, result, observe, context);
                break;
            case SEARCH_BIDIRECTIONAL:
                search_bidirectional(maze, result, observe, context);
                break;
            default:
                search_best_first(maze, algorithm, result, observe, context);
                break;
        }
    }

    /* 各算法共用结果统计。起点不收进入代价，每格都发出路径事件。 */
    for (int i = 0; i < result->path_cells; ++i) {
        int cell = result->path[i];
        if (i > 0) result->cost += maze->terrain[cell];
        maze_emit(observe, context, EVENT_PATH, cell, -1);
    }
    return result->path_cells > 0;
}
