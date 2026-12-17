/* 自动验收：检查路径与文件，模拟操作验证回放、对比和竞速。 */
#include "app.h"
#include <string.h>

/* 复核路径端点、相邻性、重复格和总代价。
 * maze 提供通道、端点和地形，result 是待核对的寻路结果。
 */
static int path_is_legal(const Maze *maze, const SearchResult *result)
{
    int cells = maze->cols * maze->rows, length = result->path_cells, cost = 0;
    unsigned char seen[MAZE_MAX_CELLS] = {0};
    if (length < 1 || length > cells || result->visited < 1 || result->visited > cells ||
        result->path[0] != maze->start || result->path[length - 1] != maze->goal) return 0;
    for (int i = 0; i < length; ++i) {
        int cell = result->path[i];
        if ((unsigned)cell >= (unsigned)cells || seen[cell]) return 0;
        seen[cell] = 1;
        if (i == 0) continue;
        int adjacent = 0;
        for (Direction d = NORTH; d < DIRECTION_COUNT; ++d)
            adjacent |= maze_neighbor(maze, result->path[i - 1], d) == cell;
        if (!adjacent) return 0;
        cost += maze->terrain[cell];
    }
    return cost == result->cost;
}

/* 通过临时文件检查存档往返和异常数据拒绝。
 * maze 是存档样本，用它核对加载后数据是否一致。
 */
static int verify_files(Maze *maze)
{
    Maze restored;
    FILE *file = tmpfile();
    if (!file) return 0;
    int ok = maze_write(file, maze);
    rewind(file);
    ok = ok && maze_read(file, &restored) && restored.cols == maze->cols &&
         restored.rows == maze->rows && restored.start == maze->start && restored.goal == maze->goal &&
         restored.seed == maze->seed && restored.generator == maze->generator && restored.weighted == maze->weighted &&
         memcmp(restored.passages, maze->passages, sizeof maze->passages) == 0 &&
         memcmp(restored.terrain, maze->terrain, sizeof maze->terrain) == 0;
    if (ok) {
        ok = fseek(file, 0, SEEK_END) == 0 && fputs("trailing data", file) >= 0;
        rewind(file);
        ok = ok && !maze_read(file, &restored) && restored.seed == maze->seed;
    }
    if (fclose(file) != 0) ok = 0;
    return ok;
}

/* 从连续四个小端字节还原无符号整数。
 * bytes 指向 4 个连续的字节，低位在前。
 */
static uint32_t read_le32(const unsigned char *bytes)
{
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) |
           ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

/* 核对导出图片的文件头、尺寸和字节长度。
 * maze 是待导出的样本，也用于核对图片应有的尺寸。
 */
static int verify_bmp(const Maze *maze)
{
    FILE *file = tmpfile();
    unsigned char header[54];
    if (!file) return 0;
    int ok = maze_write_bmp(file, maze);
    long length = ftell(file);
    rewind(file);
    ok = ok && fread(header, 1, sizeof header, file) == sizeof header &&
         header[0] == 'B' && header[1] == 'M' && header[28] == 24 &&
         read_le32(header + 2) == (uint32_t)length && read_le32(header + 10) == sizeof header &&
         read_le32(header + 18) == (uint32_t)(8 * maze->cols + 1) &&
         read_le32(header + 22) == (uint32_t)(8 * maze->rows + 1);
    if (fclose(file) != 0) ok = 0;
    return ok;
}

/* 使用已知答案的含环图、断开图和重合端点测试算法。 */
static int verify_special_paths(void)
{
    /* 有环的对照图：上路 4 步、代价 4，右路 2 步、代价 6。编号对应 10 列。 */
    Maze maze = {.cols = 10, .rows = 10, .start = 11, .goal = 13, .weighted = 1};
    const int routes[] = {11, 1, 2, 3, 13, 12, 11};
    memset(maze.terrain, 1, 100);
    maze.terrain[12] = 5;
    for (int i = 1; i < (int)(sizeof routes / sizeof routes[0]); ++i)
        maze_open_passage(&maze, routes[i - 1], routes[i]);

    SearchResult result;
    for (SearchAlgorithm a = SEARCH_BFS; a < SEARCH_COUNT; ++a) {
        int fewer_steps = a == SEARCH_BFS || a == SEARCH_BIDIRECTIONAL;
        if (!maze_search(&maze, a, &result, NULL, NULL) || !path_is_legal(&maze, &result) ||
            result.path_cells - 1 != (fewer_steps ? 2 : 4) || result.cost != (fewer_steps ? 6 : 4)) return 0;
    }
    maze.goal = 99;
    for (SearchAlgorithm a = SEARCH_BFS; a < SEARCH_COUNT; ++a) {
        if (maze_search(&maze, a, &result, NULL, NULL) || result.path_cells != 0) return 0;
    }
    maze.goal = maze.start;
    for (SearchAlgorithm a = SEARCH_BFS; a < SEARCH_COUNT; ++a) {
        if (!maze_search(&maze, a, &result, NULL, NULL) || !path_is_legal(&maze, &result) ||
            result.path_cells != 1 || result.cost != 0) return 0;
    }
    return 1;
}

/* 在副本上开出环路。每步代价为 1 时，Dijkstra 的最低代价就是最短步数。 */
static int verify_shortest_steps(const Maze *original, int original_steps, int *shortened)
{
    Maze map = *original;
    maze_set_terrain(&map, 0);
    /* 每隔四行开一条横道，第一列和最后一列连通这些横道。 */
    for (int row = 0; row < map.rows; ++row) {
        int left = row * map.cols, right = left + map.cols - 1;
        if (row % 4 == 0) {
            for (int cell = left; cell < right; ++cell)
                maze_open_passage(&map, cell, cell + 1);
        }
        if (row > 0) {
            maze_open_passage(&map, left - map.cols, left);
            maze_open_passage(&map, right - map.cols, right);
        }
    }
    SearchResult result;
    if (!maze_search(&map, SEARCH_DIJKSTRA, &result, NULL, NULL) || !path_is_legal(&map, &result))
        return 0;
    int minimum = result.cost;
    if (minimum > original_steps) return 0;
    if (minimum < original_steps) ++*shortened;
    const SearchAlgorithm methods[] = {SEARCH_BFS, SEARCH_BIDIRECTIONAL};
    for (int i = 0; i < 2; ++i) {
        if (!maze_search(&map, methods[i], &result, NULL, NULL) ||
            !path_is_legal(&map, &result) || result.path_cells - 1 != minimum) return 0;
    }
    return 1;
}

/* 运行一百张迷宫的批量验收和特殊样例，成功返回退出码 0。 */
int verify_all(void)
{
    Maze maze;
    SearchResult result;
    int generated[GEN_COUNT] = {0};
    int shortened = 0;
    /* 轮换生成方法和尺寸，每种方法都跑最小和最大尺寸。 */
    for (int i = 0; i < 100; ++i) {
        Generator generator = (Generator)(i % GEN_COUNT);
        int cols = MAZE_MIN_SIDE + i % 91, rows = MAZE_MAX_SIDE - (i * 43) % 91;
        if (i < 6) cols = rows = i < 3 ? MAZE_MIN_SIDE : MAZE_MAX_SIDE;
        uint32_t seed = UINT32_C(17011) + UINT32_C(7919) * (uint32_t)i;
        if (!maze_generate(&maze, cols, rows, generator, seed, NULL, NULL)) goto invalid_maze;
        maze.start = (int)(seed % (uint32_t)(cols * rows));
        maze.goal = (int)((seed / 7) % (uint32_t)(cols * rows));
        maze_set_terrain(&maze, i % 2);
        if (!maze_is_perfect(&maze)) goto invalid_maze;
        ++generated[generator];

        /* 完美迷宫里只有一条路，六种方法应得到相同的长度和代价。 */
        int length = 0, cost = 0;
        for (SearchAlgorithm a = SEARCH_BFS; a < SEARCH_COUNT; ++a) {
            if (!maze_search(&maze, a, &result, NULL, NULL) || !path_is_legal(&maze, &result) ||
                (a != SEARCH_BFS && (result.path_cells != length || result.cost != cost))) {
                fprintf(stderr, "FAIL: maze %d, seed %lu, search %s\n", i + 1, (unsigned long)seed, search_names[a]);
                return 1;
            }
            length = result.path_cells;
            cost = result.cost;
        }
        if (!verify_shortest_steps(&maze, length - 1, &shortened)) {
            fprintf(stderr, "FAIL: cyclic shortest path, seed %lu\n", (unsigned long)seed);
            return 1;
        }
        continue;

    invalid_maze:
        fprintf(stderr, "FAIL: maze %d (%d x %d, %s), seed %lu\n", i + 1, cols, rows,
                generator_names[generator], (unsigned long)seed);
        return 1;
    }
    printf("PASS: 100/100 perfect mazes (DFS %d, Prim %d, Kruskal %d).\n",
           generated[GEN_DFS], generated[GEN_PRIM], generated[GEN_KRUSKAL]);
    puts("PASS: 600 paths checked for valid steps, endpoint, unique length and terrain cost.");
    printf("PASS: 100/100 cyclic maps: BFS and bidirectional BFS match unit-cost Dijkstra; "
           "%d routes shortened.\n", shortened);

    if (!verify_special_paths()) {
        fputs("FAIL: cyclic, disconnected or coincident-endpoint graph.\n", stderr);
        return 1;
    }
    puts("PASS: cyclic graph: BFS and bidirectional BFS 2 steps; Dijkstra/A* minimum cost 4.");
    puts("PASS: disconnected and coincident-endpoint graphs.");

    if (!verify_files(&maze)) {
        fputs("FAIL: save/load round trip or corrupt file rejection.\n", stderr);
        return 1;
    }
    puts("PASS: save/load round trip and corrupt file rejection.");
    if (!verify_bmp(&maze)) {
        fputs("FAIL: BMP file size or header.\n", stderr);
        return 1;
    }
    puts("PASS: BMP export format, size and dimensions.");
    return 0;
}

/* 模拟操作并核对回放、选点、比较表和竞速的状态变化。
 * app 是可供测试改动的应用状态。
 */
int verify_application(App *app)
{
    app->draft_cols = app->draft_rows = 10;
    app_action(app, PICK_PRIM, 0);
    app_action(app, GENERATE, 0);
    if (app->playback != GENERATING || app->event_count != 99) return 0;
    app_action(app, PAUSE, 0);
    app_tick(app, app->next_frame + 100);
    if (app->event_index != 0) return 0;
    app_action(app, PAUSE, 0);
    app_action(app, FASTER, 0);
    app_tick(app, app->next_frame);
    if (app->event_index != app_speeds[app->speed].events) return 0;
    app_action(app, FINISH, 0);
    if (app->playback != NO_PLAYBACK || memcmp(app->generation_frame.passages,
        app->maze.passages, sizeof app->maze.passages) != 0) return 0;

    app_action(app, TERRAIN, 0);
    app_select_cell(app, 55, 0);
    Direction direction = NORTH;
    while (direction < DIRECTION_COUNT && maze_neighbor(&app->maze, 55, direction) < 0) ++direction;
    if (direction == DIRECTION_COUNT) return 0;
    int goal = maze_neighbor(&app->maze, 55, direction);
    app_select_cell(app, goal, 1);
    app_action(app, PICK_EUCLIDEAN, 0);
    app_action(app, SEARCH, 0);
    if (app->playback != SEARCHING || app->events[0].kind != EVENT_OPEN ||
        app->events[1].kind != EVENT_VISIT || app->search.path_cells != 2) return 0;
    app_action(app, FINISH, 0);
    if (app->marks[55] != PATH || app->marks[goal] != PATH || app->search.cost != app->maze.terrain[goal]) return 0;
    if (app->path_shown != 2 || app->visited_shown != app->search.visited) return 0;
    app_action(app, CLEAR, 0);
    if (app->path_shown || app->visited_shown) return 0;

    /* 标准速度逐帧走完一条短路径，确认能看见中间帧，暂停时光点不前进。 */
    app->speed = 2;
    app_action(app, SEARCH, 0);
    for (int i = 0; i < app->event_count && !app->path_shown; ++i)
        app_tick(app, app->next_frame);
    if (app->path_shown != 1 || app->playback != SEARCHING) return 0;
    app_action(app, PAUSE, 0);
    app_tick(app, app->next_frame + 100);
    if (app->path_shown != 1) return 0;
    app_action(app, PAUSE, 0);
    app_tick(app, app->next_frame);
    if (app->path_shown != 2 || app->playback != NO_PLAYBACK) return 0;

    app_action(app, COMPARE, 0);
    if (app->screen != CURRENT_RESULTS || app->current[SEARCH_BFS].steps != 1) return 0;
    app_action(app, BACK, 0);
    app_action(app, BENCHMARK, 0);
    if (app->screen != BATCH_RESULTS || app->benchmark.cols != 10 || !app->benchmark.weighted ||
        app->benchmark.start != 55 || app->benchmark.goal != goal) return 0;
    app_action(app, BACK, 0);

    app_action(app, RACE, 0);
    if (!app->race.active) return 0;
    app_move_player(app, direction, app->race.started + 50);
    if (app->race.active || app->race.player != goal || app->race.player_steps != 1) return 0;
    app_action(app, RACE, 0);
    app_tick(app, app->race.started + 200);
    return !app->race.active && app->race.player != goal;
}

