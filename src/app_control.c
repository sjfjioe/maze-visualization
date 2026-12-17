/* C 主程序：驱动界面状态，调度生成、寻路、动画、实验、文件和竞速。 */
#include "app.h"

#include <string.h>
#include <time.h>

const wchar_t *const app_generator_labels[GEN_COUNT] = {L"深度优先", L"随机 Prim", L"Kruskal"};
const wchar_t *const app_search_labels[SEARCH_COUNT] = {
    L"BFS", L"DFS", L"A* 曼哈顿", L"A* 欧氏", L"双向 BFS", L"Dijkstra"
};
const Speed app_speeds[SPEED_COUNT] = {
    {L"慢速", 85, 1}, {L"逐步", 28, 1}, {L"标准", 16, 5},
    {L"快速", 16, 24}, {L"极速", 16, 120}
};

/* 更新状态提示并通知界面重绘。
 * app 是应用状态，text 是要显示的提示文字。
 */
void app_status(App *app, const wchar_t *text)
{
    swprintf(app->status, sizeof app->status / sizeof app->status[0], L"%ls", text);
    app->dirty = 1;
}

/* 根据当前页面、竞速和动画状态判断操作是否可用。
 * app 提供当前页面和运行状态，action 是要检查的操作。
 */
int app_enabled(const App *app, Action action)
{
    if (app->screen != BOARD) return action == BACK || (action == EXPORT_CSV && app->screen == BATCH_RESULTS);
    if (app->race.active) return action == RACE;
    if (action == PAUSE || action == FINISH) return app->playback != NO_PLAYBACK;
    if (action == SLOWER) return app->speed > 0;
    if (action == FASTER) return app->speed + 1 < SPEED_COUNT;
    if (action == SEARCH || action == CLEAR || action == RACE || action == COMPARE ||
        action == SAVE || action == EXPORT_BMP || action == BENCHMARK)
        return app->playback != GENERATING;
    return 1;
}

/* 将算法回调产生的一个事件追加到回放队列。
 * event 是新事件，context 指向接收它的 App。
 */
static void record_event(MazeEvent event, void *context)
{
    App *app = context;
    /* 双向搜索至多每格两次发现、一次访问和一次路径事件。 */
    if (app->event_count < EVENT_CAPACITY) app->events[app->event_count++] = event;
}

/* 清空事件、播放位置和格子着色。
 * app 保存事件队列、播放位置和棋盘上的搜索标记。
 */
static void clear_playback(App *app)
{
    app->playback = NO_PLAYBACK;
    app->paused = app->event_count = app->event_index = 0;
    app->visited_shown = app->path_shown = 0;
    memset(app->marks, 0, sizeof app->marks);
    app->dirty = 1;
}

/* 设置回放类型和下一帧的时间。
 * app 保存回放状态，playback 指定生成回放还是寻路回放。
 */
static void start_playback(App *app, Playback playback)
{
    app->playback = playback;
    app->next_frame = maze_now_ms();
    app->dirty = 1;
}

/* 按选择的规模与方法创建迷宫，按需准备生成回放。
 * app 提供当前尺寸和算法，animate 非 0 时保留生成事件供回放。
 */
static int generate_maze(App *app, int animate)
{
    clear_playback(app);
    int weighted = app->maze.weighted;
    uint32_t seed = (uint32_t)(uint64_t)maze_now_ms() ^ (uint32_t)time(NULL);
    if (seed == app->maze.seed) ++seed;
    Maze generated;
    if (!maze_generate(&generated, app->draft_cols, app->draft_rows, app->generator, seed,
                       animate ? record_event : NULL, app)) {
        app_status(app, L"生成或完美性验证失败。");
        return 0;
    }

    /* 动画用单独的棋盘逐步开墙，app->maze 保存完整迷宫。 */
    app->maze = generated;
    maze_set_terrain(&app->maze, weighted);
    if (animate) {
        app->generation_frame = app->maze;
        memset(app->generation_frame.passages, 0, sizeof app->generation_frame.passages);
        app_status(app, L"逐条打开连接通道");
        start_playback(app, GENERATING);
    } else {
        app_status(app, L"左键指定起点，右键指定终点。选择算法后开始寻路。");
    }
    return 1;
}

/* 运行选中的寻路算法，记录动画事件并启动回放。
 * app 提供迷宫和选中的算法，也保存寻路结果与回放事件。
 */
static void search_maze(App *app)
{
    clear_playback(app);
    if (!maze_search(&app->maze, app->algorithm, &app->search, record_event, app)) {
        app_status(app, L"起点与终点间没有可达路径。");
        return;
    }
    wchar_t message[80];
    swprintf(message, 80, L"%ls 搜索过程", app_search_labels[app->algorithm]);
    app_status(app, message);
    start_playback(app, SEARCHING);
}

/* 消费指定数量的事件，将凿墙或搜索状态应用到画面数据。
 * app 保存回放状态，count 是本次最多处理的事件数。
 */
static void replay_events(App *app, int count)
{
    while (count-- > 0 && app->event_index < app->event_count) {
        /* 生成事件改通道，寻路事件改格子的显示颜色。 */
        MazeEvent event = app->events[app->event_index++];
        switch (event.kind) {
            case EVENT_CARVE: maze_open_passage(&app->generation_frame, event.cell, event.other); break;
            case EVENT_OPEN:
                if (app->marks[event.cell] == UNMARKED) app->marks[event.cell] = OPEN;
                break;
            case EVENT_VISIT:
                app->marks[event.cell] = VISITED;
                ++app->visited_shown;
                break;
            case EVENT_PATH:
                app->marks[event.cell] = PATH;
                ++app->path_shown;
                break;
        }
    }
    app->dirty = 1;
    if (app->event_index < app->event_count) return;
    if (app->playback == GENERATING) {
        app_status(app, L"生成完成。可以选择起点、终点或开始寻路。");
    } else {
        /* 清空回放提示，界面直接按列绘制本次搜索的三个指标。 */
        app_status(app, L"");
    }
    app->playback = NO_PLAYBACK;
    app->paused = 0;
}

/* 按操作打开指定路径，完成加载、保存或导出并反馈结果。
 * app 提供当前数据，action 决定读写类型，path 是用户选中的文件路径。
 */
void app_use_file(App *app, Action action, const wchar_t *path)
{
    FILE *file = _wfopen(path, action == LOAD ? L"r" : (action == EXPORT_BMP ? L"wb" : L"w"));
    if (!file) {
        app_status(app, L"无法打开所选文件，请检查路径或权限。");
        return;
    }
    Maze loaded;
    int ok;
    switch (action) {
        case LOAD: ok = maze_read(file, &loaded); break;
        case SAVE: ok = maze_write(file, &app->maze); break;
        case EXPORT_BMP: ok = maze_write_bmp(file, &app->maze); break;
        default: ok = maze_write_csv(file, &app->benchmark); break;
    }
    if (fclose(file) != 0) ok = 0;
    if (!ok) {
        app_status(app, action == LOAD ? L"读取失败：文件格式错误或未通过完美性验证。" : L"写入失败。");
        return;
    }
    if (action == LOAD) {
        clear_playback(app);
        app->maze = loaded;
        app->generator = loaded.generator;
        app->draft_cols = loaded.cols;
        app->draft_rows = loaded.rows;
        app_status(app, L"已加载迷宫并通过完美性验证。");
    } else {
        app_status(app, action == SAVE ? L"迷宫已保存。" :
                   (action == EXPORT_BMP ? L"BMP 图片已导出。" : L"实验 CSV 已导出。"));
    }
}

/* 用 BFS 求出 AI 路线，并让双方从起点开始计时。
 * app 的当前迷宫提供端点和通道，新的竞速状态写入 app->race。
 */
static void start_race(App *app)
{
    clear_playback(app);
    if (app->maze.start == app->maze.goal) {
        app_status(app, L"请先把起点和终点设为不同格子。");
        return;
    }
    Race *race = &app->race;
    if (!maze_search(&app->maze, SEARCH_BFS, &race->ai_path, NULL, NULL)) return;
    race->active = 1;
    race->player = app->maze.start;
    race->ai_index = race->player_steps = 0;
    race->displayed_tick = -1;
    race->started = maze_now_ms();
}

/* 根据已用时间更新倒计时、AI 位置和胜负。
 * app 保存竞速状态，now 是当前的毫秒计时值。
 */
static void update_race(App *app, double now)
{
    enum { MIN_RACE_MS = 45000, AI_STEP_MS = 180 };
    Race *race = &app->race;
    double elapsed = now - race->started;
    int ai_index = (int)(elapsed / AI_STEP_MS), ai_steps = race->ai_path.path_cells - 1;
    /* 长路线把倒计时延长到 AI 能走完。先到终点的一方结算。 */
    int ai_finish_ms = ai_steps * AI_STEP_MS;
    int time_limit_ms = ai_finish_ms > MIN_RACE_MS ? ai_finish_ms : MIN_RACE_MS;
    if (ai_index >= ai_steps) {
        race->active = 0;
        app_status(app, L"AI 先到达终点。可点击限时竞速再试一次。");
    } else if (ai_index != race->ai_index || (int)(elapsed / 100) != race->displayed_tick) {
        race->ai_index = ai_index;
        race->displayed_tick = (int)(elapsed / 100);
        wchar_t message[106];
        swprintf(message, 106, L"剩余 %04.1f 秒   ·   玩家 %d 步   ·   AI %d / %d 步",
                 (time_limit_ms - elapsed) / 1000.0, race->player_steps, ai_index, ai_steps);
        app_status(app, message);
    }
}

/* 尝试沿通道移动玩家一步，抵达终点时结束比赛。
 * app 保存玩家位置，direction 是要走的方向，now 是按键时的毫秒计时值。
 */
void app_move_player(App *app, Direction direction, double now)
{
    Race *race = &app->race;
    if (!race->active) return;
    /* 先按同一时刻更新 AI，再处理玩家这一次按键。 */
    update_race(app, now);
    if (!race->active) return;
    int next = maze_neighbor(&app->maze, race->player, direction);
    if (next < 0) return;
    race->player = next;
    ++race->player_steps;
    race->displayed_tick = -1;
    if (next == app->maze.goal) {
        race->active = 0;
        wchar_t message[100];
        swprintf(message, 100, L"玩家获胜！用时 %.2f 秒，走了 %d 步。",
                 (now - race->started) / 1000.0, race->player_steps);
        app_status(app, message);
    }
}

/* 调整边长并将结果限制在允许范围内。
 * current 是当前边长，delta 是本次加减的格数。
 */
static int adjusted_size(int current, int delta)
{
    current += delta;
    if (current < MAZE_MIN_SIDE) return MAZE_MIN_SIDE;
    if (current > MAZE_MAX_SIDE) return MAZE_MAX_SIDE;
    return current;
}

/* 把按钮动作分派给生成、寻路、回放、实验或竞速功能。
 * app 保存应用状态，action 是操作编号，shift 非 0 时尺寸每次调 10 格。
 */
void app_action(App *app, Action action, int shift)
{
    if (!app_enabled(app, action)) return;
    app->dirty = 1;
    int step = shift ? 10 : 1;
    if (action >= PICK_DFS && action <= PICK_KRUSKAL) {
        app->generator = (Generator)(action - PICK_DFS);
        return;
    }
    if (action >= PICK_BFS && action <= PICK_DIJKSTRA) {
        app->algorithm = (SearchAlgorithm)(action - PICK_BFS);
        if (app->playback != GENERATING) {
            clear_playback(app);
            app_status(app, L"已切换算法。点击开始寻路查看动画。");
        }
        return;
    }

    switch (action) {
        case COL_MINUS: app->draft_cols = adjusted_size(app->draft_cols, -step); break;
        case COL_PLUS: app->draft_cols = adjusted_size(app->draft_cols, step); break;
        case ROW_MINUS: app->draft_rows = adjusted_size(app->draft_rows, -step); break;
        case ROW_PLUS: app->draft_rows = adjusted_size(app->draft_rows, step); break;
        case GENERATE: generate_maze(app, 1); break;
        case TERRAIN:
            maze_set_terrain(&app->maze, !app->maze.weighted);
            if (app->playback == GENERATING) {
                memcpy(app->generation_frame.terrain, app->maze.terrain, sizeof app->maze.terrain);
            } else {
                clear_playback(app);
                app_status(app, app->maze.weighted ? L"加权地形已开启。A* 和 Dijkstra 按总代价规划。" : L"普通地形已恢复。");
            }
            break;
        case SEARCH: search_maze(app); break;
        case CLEAR: clear_playback(app); app_status(app, L"寻路轨迹已清除。"); break;
        case SLOWER: --app->speed; break;
        case FASTER: ++app->speed; break;
        case PAUSE: app->paused = !app->paused; break;
        case FINISH: replay_events(app, app->event_count - app->event_index); break;
        case COMPARE:
            if (maze_compare(&app->maze, app->current)) app->screen = CURRENT_RESULTS;
            else app_status(app, L"对比实验失败。");
            break;
        case BENCHMARK:
            if (maze_benchmark(app->maze.cols, app->maze.rows, app->maze.start, app->maze.goal,
                               app->maze.seed, app->maze.weighted, &app->benchmark)) {
                app->screen = BATCH_RESULTS;
                app_status(app, L"");
            } else app_status(app, L"批量实验失败。");
            break;
        case BACK: app->screen = BOARD; app_status(app, L"已返回迷宫。可以继续寻路或运行实验。"); break;
        case RACE:
            if (app->race.active) { app->race.active = 0; app_status(app, L"已退出竞速。"); }
            else start_race(app);
            break;
        default: break;
    }
}

/* 将选中的格子设为起点或终点，并清除旧轨迹。
 * app 保存当前迷宫，cell 是被点中的格子，set_goal 非 0 时设置终点，否则设置起点。
 */
void app_select_cell(App *app, int cell, int set_goal)
{
    if (app->screen != BOARD || app->race.active || app->playback == GENERATING ||
        (unsigned)cell >= (unsigned)(app->maze.cols * app->maze.rows)) return;
    clear_playback(app);
    if (set_goal) app->maze.goal = cell;
    else app->maze.start = cell;
    swprintf(app->status, sizeof app->status / sizeof app->status[0], L"%ls设为第 %d 行、第 %d 列。",
             set_goal ? L"终点" : L"起点", cell / app->maze.cols + 1, cell % app->maze.cols + 1);
}

/* 根据当前时间推进动画和竞速。
 * app 保存回放和竞速状态，now 是当前的毫秒计时值。
 */
void app_tick(App *app, double now)
{
    if (app->screen == BOARD && app->playback != NO_PLAYBACK && !app->paused && now >= app->next_frame) {
        const Speed *speed = &app_speeds[app->speed];
        int count = speed->events;
        /* 标准速度下给短路径单独留出描线时间，长路径仍然分批回放。 */
        if (app->playback == SEARCHING && app->speed == 2) {
            int before_path = app->event_count - app->search.path_cells - app->event_index;
            if (before_path > 0) {
                if (before_path < count) count = before_path;
            } else if (app->search.path_cells < count * 120) {
                count = 1 + app->search.path_cells / 120;
            }
        }
        replay_events(app, count);
        app->next_frame = now + speed->delay_ms;
    }
    if (app->race.active) update_race(app, now);
}

/* 根据启动参数进入窗口、自动验收或命令行实验。
 * argc 是命令行参数数量，argv 保存各参数文字，argv[0] 是程序路径或名称。
 */
int main(int argc, char *argv[])
{
    static App app;
    app.draft_cols = app.draft_rows = 24;
    app.speed = 2;
    if (argc > 1) {
        int result = maze_command_line(argc, argv);
        if (result != 0 || strcmp(argv[1], "--verify") != 0) return result;
        if (!verify_application(&app)) {
            fputs("FAIL: application playback, endpoints, comparison or race.\n", stderr);
            return 1;
        }
        puts("PASS: application playback, size, endpoints, weighted search, both comparison screens and race.");
        return 0;
    }
    if (!generate_maze(&app, 0)) return 1;
    return app_run_window(&app);
}
