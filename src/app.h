/* 界面与 C 主程序间的约定。界面读取状态，通过 app_* 函数发出操作。 */
#ifndef MAZE_APP_H
#define MAZE_APP_H

#include "maze.h"
#include <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { EVENT_CAPACITY = 5 * MAZE_MAX_CELLS, SPEED_COUNT = 5 };
typedef enum { BOARD, CURRENT_RESULTS, BATCH_RESULTS } Screen;
typedef enum { NO_PLAYBACK, GENERATING, SEARCHING } Playback;
typedef enum { UNMARKED, OPEN, VISITED, PATH } Mark;
typedef enum {
    PICK_DFS, PICK_PRIM, PICK_KRUSKAL, COL_MINUS, COL_PLUS, ROW_MINUS, ROW_PLUS,
    GENERATE, TERRAIN, PICK_BFS, PICK_SEARCH_DFS, PICK_MANHATTAN, PICK_EUCLIDEAN,
    PICK_BIDIRECTIONAL, PICK_DIJKSTRA, SEARCH, CLEAR, SLOWER, FASTER, PAUSE, FINISH,
    COMPARE, BENCHMARK, SAVE, LOAD, EXPORT_BMP, RACE, BACK, EXPORT_CSV
} Action;

typedef struct { const wchar_t *label; int delay_ms, events; } Speed;
typedef struct {
    int active, player, ai_index, player_steps, displayed_tick;
    double started;
    SearchResult ai_path;
} Race;

typedef struct {
    Maze maze, generation_frame;
    Generator generator;
    SearchAlgorithm algorithm;
    int draft_cols, draft_rows, speed, paused, dirty;
    Screen screen;
    Playback playback;
    MazeEvent events[EVENT_CAPACITY];
    int event_count, event_index;
    int visited_shown, path_shown; /* 只统计已经播放的事件。 */
    double next_frame;
    unsigned char marks[MAZE_MAX_CELLS];
    SearchResult search;
    SearchMetrics current[SEARCH_COUNT];
    Benchmark benchmark;
    Race race;
    wchar_t status[120];
} App;

extern const wchar_t *const app_generator_labels[GEN_COUNT];
extern const wchar_t *const app_search_labels[SEARCH_COUNT];
extern const Speed app_speeds[SPEED_COUNT];

/* 根据当前页面、竞速和动画状态判断操作是否可用。 */
int app_enabled(const App *app, Action action);
/* 把按钮动作分派给生成、寻路、回放、实验或竞速功能。 */
void app_action(App *app, Action action, int shift);
/* 将选中的格子设为起点或终点，并清除旧轨迹。 */
void app_select_cell(App *app, int cell, int set_goal);
/* 更新状态提示并通知界面重绘。 */
void app_status(App *app, const wchar_t *text);
/* 按操作打开指定路径，完成加载、保存或导出并反馈结果。 */
void app_use_file(App *app, Action action, const wchar_t *path);
/* 尝试沿通道移动玩家一步，抵达终点时结束比赛。 */
void app_move_player(App *app, Direction direction, double now);
/* 根据当前时间推进动画和竞速。 */
void app_tick(App *app, double now);
/* 模拟操作并核对回放、选点、比较表和竞速的状态变化。 */
int verify_application(App *app);
/* 按屏幕工作区创建窗口，转换输入坐标并驱动绘制循环。 */
int app_run_window(App *app);

#ifdef __cplusplus
}
#endif
#endif
