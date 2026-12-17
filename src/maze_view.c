/* C 界面：布局、绘图、选点、按键和文件对话框。 */
#include "app.h"

#include "easyx_bridge.h"
#include "maze_art.h"
#include <commdlg.h>
#include <wchar.h>

enum { WINDOW_W = 1056, WINDOW_H = 700, HEADER_H = 77 };
typedef struct { int x, y, w, h; } Rect;
typedef struct { Rect box; Action action; const wchar_t *label; } Button;

static App *app;
static HWND window;
static int buffer_width, buffer_height, client_width, client_height;
static int offset_x, offset_y;
static double scale = 1;
static const Button *hovered_button;
static int font_height;
static HDC banner;
static HBITMAP banner_bitmap;
static HGDIOBJ banner_previous;
static int banner_width, banner_height;

static const COLORREF ink = RGB(20, 45, 64), muted = RGB(80, 105, 124);
static const COLORREF accent = RGB(10, 110, 110), background = RGB(237, 243, 246);
static const COLORREF white = RGB(255, 255, 255), border = RGB(221, 231, 236);
static const COLORREF header_color = RGB(8, 41, 48), gold = RGB(255, 191, 80);
static const COLORREF wall = RGB(152, 184, 203), floor_color = RGB(17, 37, 57);
static const COLORREF open_color = RGB(71, 203, 225), visited_color = RGB(68, 76, 139);
static const COLORREF path_color = RGB(255, 203, 86), start_color = RGB(47, 209, 152);
static const COLORREF goal_color = RGB(255, 103, 105), grass = RGB(39, 104, 86);
static const COLORREF swamp = RGB(121, 72, 102);

static const Button controls[] = {
    {{705, 137, 99, 30}, PICK_DFS, L"深度优先"}, {{812, 137, 99, 30}, PICK_PRIM, L"随机 Prim"},
    {{919, 137, 103, 30}, PICK_KRUSKAL, L"Kruskal"},
    {{745, 177, 27, 28}, COL_MINUS, L"−"}, {{810, 177, 27, 28}, COL_PLUS, L"+"},
    {{891, 177, 27, 28}, ROW_MINUS, L"−"}, {{956, 177, 27, 28}, ROW_PLUS, L"+"},
    {{705, 214, 155, 32}, GENERATE, L"按尺寸生成"}, {{868, 214, 154, 32}, TERRAIN, L""},
    {{705, 293, 99, 30}, PICK_BFS, L"BFS"}, {{812, 293, 99, 30}, PICK_SEARCH_DFS, L"DFS"},
    {{919, 293, 103, 30}, PICK_BIDIRECTIONAL, L"双向 BFS"},
    {{705, 329, 99, 30}, PICK_MANHATTAN, L"A* 曼哈顿"}, {{812, 329, 99, 30}, PICK_EUCLIDEAN, L"A* 欧氏"},
    {{919, 329, 103, 30}, PICK_DIJKSTRA, L"Dijkstra"},
    {{705, 366, 155, 32}, SEARCH, L"开始寻路"}, {{868, 366, 154, 32}, CLEAR, L"清除轨迹"},
    {{705, 449, 29, 30}, SLOWER, L"−"}, {{802, 449, 29, 30}, FASTER, L"+"},
    {{840, 449, 83, 30}, PAUSE, L""}, {{931, 449, 91, 30}, FINISH, L"跳到结果"},
    {{705, 526, 155, 31}, COMPARE, L"当前迷宫对比"}, {{868, 526, 154, 31}, BENCHMARK, L"20 组随机实验"},
    {{705, 565, 99, 31}, SAVE, L"保存迷宫"}, {{812, 565, 99, 31}, LOAD, L"加载迷宫"},
    {{919, 565, 103, 31}, EXPORT_BMP, L"导出 BMP"}, {{705, 605, 317, 34}, RACE, L""}
};
static const Button back_button = {{40, 627, 108, 32}, BACK, L"返回迷宫"};
static const Button csv_button = {{523, 627, 127, 32}, EXPORT_CSV, L"导出样本 CSV"};

/* 判断像素坐标是否落在给定矩形内。
 * box 是要检查的矩形，x 和 y 是点的坐标，两者用同一套坐标。
 */
static int inside(Rect box, int x, int y)
{
    return x >= box.x && x < box.x + box.w && y >= box.y && y < box.y + box.h;
}

/* 将逻辑长度转换为窗口像素，四舍五入保留清晰的图形边缘。
 * length 是设计尺寸或坐标值，函数按当前缩放比例换算成像素。
 */
static int pixels(int length)
{
    return (int)(length * scale + 0.5);
}

/* 把矩形的两端一起换算成像素坐标，让相邻区域共用边界。
 * box 是界面设计稿中的逻辑矩形。
 */
static Rect pixel_box(Rect box)
{
    int left = pixels(box.x), top = pixels(box.y);
    return (Rect){offset_x + left, offset_y + top,
            pixels(box.x + box.w) - left, pixels(box.y + box.h) - top};
}

/* 用指定颜色在实际像素位置填充矩形。
 * box 是待填的逻辑矩形，color 是填充色。
 */
static void rectangle_fill(Rect box, COLORREF color)
{
    box = pixel_box(box);
    if (box.w <= 0 || box.h <= 0) return;
    view_fill(box.x, box.y, box.x + box.w, box.y + box.h, color);
}

static void rounded(Rect box, int radius, COLORREF color)
{
    Rect p = pixel_box(box);
    if (p.w > 0 && p.h > 0) view_round_box(p.x, p.y, p.w, p.h, pixels(radius), color);
}

static void panel(Rect box)
{
    rounded(box, 14, white);
}

/* 位图从 EXE 资源读取一次。资源读取失败仍可正常绘制纯色标题栏。 */
static void load_banner(void)
{
    banner_bitmap = (HBITMAP)LoadImageW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDB_MAZE_BANNER),
                                        IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION);
    if (!banner_bitmap) return;
    BITMAP size;
    if (!GetObjectW(banner_bitmap, sizeof size, &size)) return;
    banner = CreateCompatibleDC(view_canvas());
    if (!banner) return;
    banner_previous = SelectObject(banner, banner_bitmap);
    if (!banner_previous) return;
    banner_width = size.bmWidth;
    banner_height = size.bmHeight;
}

/* 释放标题位图和绘图上下文，关闭窗口前调用。 */
static void release_banner(void)
{
    if (banner) {
        if (banner_previous) SelectObject(banner, banner_previous);
        DeleteDC(banner);
    }
    if (banner_bitmap) DeleteObject(banner_bitmap);
}

/* 按标题栏宽高比居中裁切位图，浅窗和大屏都保持原比例。 */
static void draw_banner(void)
{
    Rect box = pixel_box((Rect){550, 0, WINDOW_W - 550, HEADER_H});
    if (!banner_width || box.w < 1 || box.h < 1) return;
    int crop_height = banner_width * box.h / box.w;
    if (crop_height < 1) crop_height = 1;
    if (crop_height > banner_height) crop_height = banner_height;
    HDC canvas = view_canvas();
    int previous = SetStretchBltMode(canvas, HALFTONE);
    SetBrushOrgEx(canvas, 0, 0, NULL);
    StretchBlt(canvas, box.x, box.y, box.w, box.h, banner, 0, (banner_height - crop_height) / 2,
               banner_width, crop_height, SRCCOPY);
    if (previous) SetStretchBltMode(canvas, previous);
}

/* 按窗口像素设置字体大小，在绘制时直接对文字做抗锯齿。
 * size 是界面设计中的字号，按当前窗口比例折算。
 */
static void select_font(int size)
{
    int height = pixels(size);
    if (height < 1) height = 1;
    int bold = size >= 18;
    int key = bold ? -height : height;
    if (key == font_height) return;
    view_font(height, bold);
    font_height = key;
}

/* 在换算后的像素位置绘制文字。
 * x、y 是文字左上角的逻辑坐标，text、color、size 分别是内容、颜色和字号。
 */
static void label(int x, int y, const wchar_t *text, COLORREF color, int size)
{
    select_font(size);
    view_text(offset_x + pixels(x), offset_y + pixels(y), text, color);
}

/* 根据文字尺寸在按钮或表格单元中居中绘制。
 * box 是文字所在的逻辑矩形，text、color、size 分别是内容、颜色和字号。
 */
static void centered(Rect box, const wchar_t *text, COLORREF color, int size)
{
    box = pixel_box(box);
    select_font(size);
    SIZE measured = view_text_size(text);
    int x = box.x + (box.w - measured.cx) / 2;
    int y = box.y + (box.h - measured.cy) / 2;
    view_text(x, y, text, color);
}

/* 按可用、选中和悬停状态绘制按钮。
 * button 保存按键位置、操作编号和默认文字。
 */
static void draw_button(const Button *button)
{
    Action a = button->action;
    const wchar_t *text = button->label;
    if (a == PAUSE) text = app->paused ? L"继续" : L"暂停";
    if (a == TERRAIN) text = app->maze.weighted ? L"加权地形 · 开" : L"加权地形 · 关";
    if (a == RACE) text = app->race.active ? L"退出竞速" : L"与 AI 限时竞速";
    int selected = (a >= PICK_DFS && a <= PICK_KRUSKAL && a - PICK_DFS == app->generator) ||
                   (a >= PICK_BFS && a <= PICK_DIJKSTRA && a - PICK_BFS == app->algorithm) ||
                   (a == TERRAIN && app->maze.weighted);
    int active = app_enabled(app, a);
    int primary = active && (a == GENERATE || a == SEARCH || a == BACK);
    int hovered = active && button == hovered_button;
    COLORREF fill = RGB(241, 245, 248);
    COLORREF text_color = active ? ink : RGB(143, 160, 171);
    if (active && selected) {
        fill = RGB(203, 239, 231);
        text_color = RGB(2, 93, 89);
    }
    if (hovered) fill = RGB(211, 230, 240);
    if (active && a == RACE) {
        fill = hovered ? RGB(255, 219, 147) : RGB(255, 237, 198);
        text_color = RGB(124, 75, 11);
    }
    if (primary) {
        fill = hovered ? RGB(9, 137, 129) : accent;
        text_color = white;
    }
    rounded(button->box, 7, fill);
    centered(button->box, text, text_color, 15);
}

/* 计算网格居中的区域和每格边长，供绘制与点击共用。
 * cell_size 接收每格的逻辑边长，函数返回棋盘的逻辑矩形。
 */
static Rect board_rect(int *cell_size)
{
    Rect area = {38, 144, 614, 480};
    int horizontal = area.w / app->maze.cols, vertical = area.h / app->maze.rows;
    *cell_size = horizontal < vertical ? horizontal : vertical;
    int w = *cell_size * app->maze.cols, h = *cell_size * app->maze.rows;
    return (Rect){area.x + (area.w - w) / 2, area.y + (area.h - h) / 2, w, h};
}

/* 绘制竞速中代表玩家或 AI 的圆点。
 * x、y 是圆心的逻辑坐标，size 决定圆的大小，color 是颜色。
 */
static void marker(int x, int y, int size, COLORREF color)
{
    int radius = pixels(size / 3);
    view_dot(offset_x + pixels(x), offset_y + pixels(y), radius > 0 ? radius : 1, color);
}

/* 将一道墙的端点转换到像素坐标，再用实线连接。
 * x1、y1 和 x2、y2 是墙线两端的逻辑坐标。
 */
static void wall_segment(int x1, int y1, int x2, int y2)
{
    view_line(offset_x + pixels(x1), offset_y + pixels(y1),
         offset_x + pixels(x2), offset_y + pixels(y2));
}

/* 只看已播放的事件。新凿通的格子依次由青绿过渡到普通底色。 */
static void draw_carve_trail(Rect board, int size)
{
    const COLORREF shades[] = {RGB(40, 184, 154), RGB(28, 138, 137),
                               RGB(24, 96, 109), RGB(21, 68, 84)};
    int recent = app->event_index < 12 ? app->event_index : 12;
    for (int age = recent - 1; age >= 0; --age) {
        MazeEvent edge = app->events[app->event_index - 1 - age];
        int ends[] = {edge.cell, edge.other};
        for (int i = 0; i < 2; ++i) {
            int cell = ends[i];
            if (cell == app->maze.start || cell == app->maze.goal) continue;
            int x = board.x + cell % app->maze.cols * size;
            int y = board.y + cell / app->maze.cols * size;
            rectangle_fill((Rect){x, y, size, size}, shades[age / 3]);
        }
    }
}

/* 搜索前沿的亮色会随事件推进逐渐退到已访问色。 */
static void draw_search_wave(Rect board, int size)
{
    const COLORREF wave[] = {RGB(124, 151, 234), RGB(104, 125, 205), RGB(83, 98, 170)};
    int recent = app->event_index < 24 ? app->event_index : 24;
    for (int age = recent - 1; age >= 0; --age) {
        MazeEvent event = app->events[app->event_index - 1 - age];
        if (event.kind != EVENT_VISIT || app->marks[event.cell] != VISITED) continue;
        int x = board.x + event.cell % app->maze.cols * size;
        int y = board.y + event.cell / app->maze.cols * size;
        rectangle_fill((Rect){x, y, size, size}, wave[age / 8]);
    }
}

/* 取出已经播放的路径格心，并在当前进度处画一个亮点。 */
static void draw_route(Rect board, int size)
{
    if (app->path_shown < 2) return;
    static POINT centers[MAZE_MAX_CELLS];
    for (int i = 0; i < app->path_shown; ++i) {
        int cell = app->search.path[i];
        centers[i].x = offset_x + pixels(board.x + cell % app->maze.cols * size + size / 2);
        centers[i].y = offset_y + pixels(board.y + cell / app->maze.cols * size + size / 2);
    }
    view_route(centers, app->path_shown, pixels(size), path_color);
    if (app->playback == SEARCHING && pixels(size) >= 8) {
        POINT tip = centers[app->path_shown - 1];
        view_dot(tip.x, tip.y, pixels(size) / 4, path_color);
        view_dot(tip.x, tip.y, pixels(size) / 8, white);
    }
}

/* 空心起点、实心终点。重合时用同心圆保留两种颜色。 */
static void endpoint(Rect board, int size, int cell, COLORREF color, int hollow)
{
    int x = offset_x + pixels(board.x + cell % app->maze.cols * size + size / 2);
    int y = offset_y + pixels(board.y + cell / app->maze.cols * size + size / 2);
    int radius = pixels(size) * 2 / 5;
    if (radius < 1) radius = 1;
    if (radius >= 5) view_dot(x, y, radius + 1, floor_color);
    view_dot(x, y, radius, color);
    if (hollow && radius >= 3) view_dot(x, y, radius / 2, floor_color);
}

/* 根据通道、地形与回放状态绘制棋盘。 */
static void draw_maze(void)
{
    const Maze *maze = app->playback == GENERATING ? &app->generation_frame : &app->maze;
    int size;
    Rect board = board_rect(&size);
    rounded((Rect){28, 137, 634, 496}, 11, floor_color);
    /* 墙和路径各自绘制，路线不会覆盖整格地形。 */
    for (int row = 0; row < maze->rows; ++row) {
        for (int col = 0; col < maze->cols; ++col) {
            int cell = row * maze->cols + col;
            int x = board.x + col * size, y = board.y + row * size;
            COLORREF color = floor_color;
            if (maze->terrain[cell] == 3) color = grass;
            if (maze->terrain[cell] == 5) color = swamp;
            if (app->playback == GENERATING && !maze->passages[cell]) color = RGB(43, 66, 86);
            if (app->marks[cell] == OPEN) color = open_color;
            if (app->marks[cell] == VISITED) color = visited_color;
            if (color != floor_color) rectangle_fill((Rect){x, y, size, size}, color);
        }
    }
    if (app->playback == GENERATING) draw_carve_trail(board, size);
    if (app->playback == SEARCHING) draw_search_wave(board, size);
    draw_route(board, size);
    /* 每格只画东墙和南墙。最后单独补上棋盘的北边和西边。 */
    view_pen(pixels(size) >= 17 ? 2 : 1, wall);
    for (int row = 0; row < maze->rows; ++row) {
        for (int col = 0; col < maze->cols; ++col) {
            int cell = row * maze->cols + col;
            int x = board.x + col * size, y = board.y + row * size;
            if (!(maze->passages[cell] & (1u << EAST))) wall_segment(x + size, y, x + size, y + size);
            if (!(maze->passages[cell] & (1u << SOUTH))) wall_segment(x, y + size, x + size, y + size);
        }
    }
    wall_segment(board.x, board.y, board.x + board.w, board.y);
    wall_segment(board.x, board.y, board.x, board.y + board.h);
    view_pen(1, wall);
    endpoint(board, size, maze->start, start_color, 1);
    if (maze->goal == maze->start) {
        int x = board.x + maze->start % maze->cols * size + size / 2;
        int y = board.y + maze->start / maze->cols * size + size / 2;
        marker(x, y, size / 2, goal_color);
    } else {
        endpoint(board, size, maze->goal, goal_color, 0);
    }
    if (app->race.active) {
        int ai = app->race.ai_path.path[app->race.ai_index], player = app->race.player;
        marker(board.x + (ai % maze->cols) * size + size / 2,
               board.y + (ai / maze->cols) * size + size / 2, size, RGB(255, 91, 134));
        marker(board.x + (player % maze->cols) * size + size / 2,
               board.y + (player / maze->cols) * size + size / 2, ai == player ? size / 2 : size, RGB(82, 187, 255));
    }
}

/* 绘制一项图例的色块与文字。
 * x 是图例左侧的逻辑坐标，text 是说明，color 是色块的颜色。
 */
static void legend_item(int x, const wchar_t *text, COLORREF color)
{
    rounded((Rect){x, 648, 12, 12}, 5, color);
    label(x + 17, 645, text, muted, 14);
}

/* 绘制生成、寻路、播放和实验操作区。 */
static void draw_sidebar(void)
{
    panel((Rect){691, 94, 347, 588});
    label(705, 105, L"迷宫生成", ink, 19);
    label(895, 110, L"Shift 快调 10 格", muted, 14);
    label(706, 182, L"列数", muted, 15);
    label(853, 182, L"行数", muted, 15);
    wchar_t number[12];
    swprintf(number, 12, L"%d", app->draft_cols);
    centered((Rect){772, 177, 38, 28}, number, ink, 15);
    swprintf(number, 12, L"%d", app->draft_rows);
    centered((Rect){918, 177, 38, 28}, number, ink, 15);

    rectangle_fill((Rect){705, 258, 317, 1}, border);
    label(705, 267, L"路径规划", ink, 19);
    label(846, 272, L"左键起点 · 右键终点", muted, 14);
    rectangle_fill((Rect){705, 408, 317, 1}, border);
    label(705, 419, L"动画回放", ink, 19);
    label(868, 423, L"空格暂停 / 继续", muted, 14);
    centered((Rect){734, 449, 68, 30}, app_speeds[app->speed].label, muted, 15);
    rectangle_fill((Rect){705, 490, 317, 1}, border);
    label(705, 501, L"实验与文件", ink, 19);
    centered((Rect){705, 644, 317, 27}, L"方向键 / WASD 移动　Esc 退出", muted, 14);
    for (size_t i = 0; i < sizeof controls / sizeof controls[0]; ++i) draw_button(&controls[i]);
}

/* 绘制实验结果表的列名。
 * y 是表头的逻辑纵坐标，batch 非 0 时多显示生成方法一列。
 */
static void column_headers(int y, int batch)
{
    label(43, y, batch ? L"生成方法" : L"寻路算法", muted, 15);
    if (batch) label(160, y, L"寻路算法", muted, 15);
    centered((Rect){317, y - 2, 66, 24}, L"步数", muted, 15);
    centered((Rect){399, y - 2, 72, 24}, L"访问格", muted, 15);
    centered((Rect){488, y - 2, 68, 24}, L"代价", muted, 15);
    centered((Rect){573, y - 2, 69, 24}, L"耗时 ms", muted, 15);
}

/* 在同一行显示步数、访问格数、代价和耗时。
 * y、height 是本行的逻辑位置和高度，m 保存四个指标，batch 决定前三列是否显示小数。
 */
static void draw_metrics(int y, int height, AverageMetrics m, int batch)
{
    wchar_t value[24];
    swprintf(value, 24, batch ? L"%.2f" : L"%.0f", m.steps);
    centered((Rect){317, y, 66, height}, value, ink, 14);
    swprintf(value, 24, batch ? L"%.2f" : L"%.0f", m.visited);
    centered((Rect){399, y, 72, height}, value, ink, 14);
    swprintf(value, 24, batch ? L"%.2f" : L"%.0f", m.cost);
    centered((Rect){488, y, 68, height}, value, ink, 14);
    swprintf(value, 24, L"%.4f", m.milliseconds);
    centered((Rect){573, y, 69, height}, value, ink, 14);
}

/* 绘制当前迷宫对比或批量均值页面。 */
static void draw_results(void)
{
    wchar_t line_text[130];
    int batch = app->screen == BATCH_RESULTS;
    label(40, 108, batch ? L"随机迷宫 · 20 组实验均值" : L"同一迷宫 · 寻路对比", ink, 24);
    swprintf(line_text, 130, L"%d × %d   ·   %ls   ·   每次计时为 5 次无动画运行的平均值",
             app->maze.cols, app->maze.rows, app->maze.weighted ? L"加权地形" : L"普通地形");
    label(41, 141, line_text, muted, 14);
    column_headers(170, batch);

    /* 批量实验按生成方法分组。同图实验给每种寻路方法留一整行。 */
    if (batch) {
        for (int g = 0; g < GEN_COUNT; ++g) {
            int y = 194 + 103 * g;
            rectangle_fill((Rect){39, y, 612, 101}, g % 2 ? RGB(248, 250, 249) : RGB(237, 246, 242));
            label(44, y + 42, app_generator_labels[g], accent, 15);
            for (int a = 0; a < SEARCH_COUNT; ++a) {
                int row = y + a * 16 + 2;
                label(160, row, app_search_labels[a], ink, 14);
                draw_metrics(row - 1, 17, app->benchmark.metrics[g][a], 1);
            }
        }
        label(42, 511, L"形态均值", accent, 15);
        centered((Rect){186, 506, 105, 24}, L"走廊步数", muted, 14);
        centered((Rect){296, 506, 108, 24}, L"最长走廊", muted, 14);
        centered((Rect){407, 506, 114, 24}, L"分叉格 %", muted, 14);
        centered((Rect){526, 506, 115, 24}, L"死胡同 %", muted, 14);
        for (int g = 0; g < GEN_COUNT; ++g) {
            int y = 535 + g * 23;
            label(44, y, app_generator_labels[g], ink, 14);
            const double values[] = {app->benchmark.corridor[g], app->benchmark.longest[g],
                                     app->benchmark.junction_percent[g], app->benchmark.dead_end_percent[g]};
            const int centers[] = {239, 350, 464, 583};
            for (int i = 0; i < 4; ++i) {
                swprintf(line_text, 130, L"%.2f", values[i]);
                centered((Rect){centers[i] - 35, y - 3, 70, 22}, line_text, ink, 14);
            }
        }
        if (app->status[0]) label(164, 634, app->status, accent, 14);
        draw_button(&csv_button);
    } else {
        for (int a = 0; a < SEARCH_COUNT; ++a) {
            int y = 199 + a * 49;
            if (a % 2 == 0) rectangle_fill((Rect){39, y, 612, 47}, RGB(237, 246, 242));
            label(47, y + 14, app_search_labels[a], ink, 17);
            SearchMetrics m = app->current[a];
            draw_metrics(y, 47, (AverageMetrics){(double)m.steps, (double)m.visited, (double)m.cost, m.milliseconds}, 0);
        }
        label(44, 520, L"步数按通道计；代价按进入格子计，起点不计费。", muted, 15);
        label(44, 548, L"访问格指从开放列表取出处理过的不同格子。", muted, 15);
    }
    draw_button(&back_button);
}

/* 同图比较访问量。批量实验按生成方式分别比较两种 BFS。 */
static void draw_comparison_chart(void)
{
    panel((Rect){691, 94, 347, 588});
    int batch = app->screen == BATCH_RESULTS;
    label(715, 116, batch ? L"单向与双向 BFS" : L"各算法访问格数", ink, 21);
    label(715, 152, batch ? L"每种生成方法取 20 张图的均值" : L"同一地图、同一起终点", muted, 15);
    double values[SEARCH_COUNT], largest = 1;
    for (int i = 0; i < SEARCH_COUNT; ++i) {
        SearchAlgorithm method = i % 2 ? SEARCH_BIDIRECTIONAL : SEARCH_BFS;
        values[i] = batch ? app->benchmark.metrics[i / 2][method].visited : app->current[i].visited;
        if (values[i] > largest) largest = values[i];
    }
    for (int i = 0; i < SEARCH_COUNT; ++i) {
        int y = 201 + i * 68;
        wchar_t name[55], value[24];
        if (batch)
            swprintf(name, 55, L"%ls   %ls", app_generator_labels[i / 2], i % 2 ? L"双向 BFS" : L"BFS");
        else
            swprintf(name, 55, L"%ls", app_search_labels[i]);
        swprintf(value, 24, batch ? L"%.2f" : L"%.0f", values[i]);
        label(716, y, name, ink, 15);
        centered((Rect){936, y - 3, 80, 24}, value, ink, 15);
        rounded((Rect){716, y + 28, 293, 10}, 5, background);
        COLORREF bar = (batch ? i % 2 : i == SEARCH_BIDIRECTIONAL) ? accent : RGB(103, 122, 190);
        rounded((Rect){716, y + 28, (int)(293 * values[i] / largest + 0.5), 10}, 5, bar);
    }
    label(715, 628, L"条形越短，处理过的格子越少。", muted, 15);
}

/* 按客户区分辨率绘制整帧，批量提交时逐像素显示。 */
static void draw(void)
{
    view_fill(0, 0, client_width, client_height, background);
    rectangle_fill((Rect){0, 0, WINDOW_W, HEADER_H}, header_color);
    draw_banner();
    rectangle_fill((Rect){0, HEADER_H, WINDOW_W, 2}, gold);
    label(24, 10, L"迷宫实验室", white, 30);
    label(26, 51, L"迷宫生成与路径规划可视化", RGB(185, 217, 211), 14);
    wchar_t info[120];
    rectangle_fill((Rect){287, 19, 1, 39}, RGB(54, 91, 93));
    swprintf(info, 120, L"%d × %d   /   %ls   /   种子 %lu", app->maze.cols, app->maze.rows,
             app_generator_labels[app->maze.generator], (unsigned long)app->maze.seed);
    label(307, 16, info, white, 16);
    label(307, 44, app->playback == GENERATING ? L"正在演示通道生成" : L"完美迷宫已验证 · 全图连通 / 路径唯一",
          RGB(153, 222, 199), 15);
    panel((Rect){18, 94, 654, 588});
    if (app->screen == BOARD) {
        draw_sidebar();
        if (app->playback == GENERATING)
            swprintf(info, 120, L"%ls    已开通 %d / %d 条通道",
                     app_generator_labels[app->maze.generator], app->event_index, app->event_count);
        else if (app->playback == SEARCHING && app->path_shown)
            swprintf(info, 120, L"%ls    描绘路径  %d / %d 步",
                     app_search_labels[app->algorithm], app->path_shown - 1, app->search.path_cells - 1);
        else if (app->playback == SEARCHING)
            swprintf(info, 120, L"%ls    已访问 %d 格", app_search_labels[app->algorithm], app->visited_shown);
        if (app->playback == NO_PLAYBACK && app->path_shown && !app->status[0]) {
            label(42, 106, app_search_labels[app->algorithm], ink, 19);
            swprintf(info, 120, L"%d 步", app->search.path_cells - 1);
            centered((Rect){211, 101, 115, 31}, info, accent, 18);
            swprintf(info, 120, L"访问 %d 格", app->search.visited);
            centered((Rect){340, 101, 156, 31}, info, ink, 18);
            swprintf(info, 120, L"代价 %d", app->search.cost);
            centered((Rect){506, 101, 143, 31}, info, ink, 18);
        } else {
            label(38, 109, app->playback == NO_PLAYBACK ? app->status : info, ink, 17);
        }
        if (app->playback != NO_PLAYBACK && app->event_count > 0) {
            int percent = 100 * app->event_index / app->event_count;
            swprintf(info, 120, L"%ls  %d%%", app->paused ? L"已暂停" : L"回放中", percent);
            centered((Rect){525, 101, 128, 24}, info, accent, 15);
            rectangle_fill((Rect){525, 128, 128, 3}, border);
            rectangle_fill((Rect){525, 128, 128 * percent / 100, 3}, app->paused ? gold : accent);
        }
        draw_maze();
        if (app->race.active) {
            legend_item(38, L"玩家", RGB(82, 187, 255));
            legend_item(110, L"AI", RGB(255, 91, 134));
            label(173, 645, L"方向键 / WASD 移动   ·   Esc 退出", muted, 14);
        } else if (app->playback == GENERATING) {
            legend_item(38, L"尚未开通", RGB(43, 66, 86));
            legend_item(154, L"刚刚开通", RGB(40, 184, 154));
            legend_item(270, L"起点", start_color);
            legend_item(350, L"终点", goal_color);
        } else {
            legend_item(38, L"开放", open_color);
            legend_item(114, L"已访问", visited_color);
            legend_item(205, L"最终路径", path_color);
            legend_item(311, L"起点", start_color);
            legend_item(389, L"终点", goal_color);
            if (app->maze.weighted) {
                legend_item(472, L"草地 3", grass);
                legend_item(563, L"沼泽 5", swamp);
            }
        }
    } else {
        draw_results();
        draw_comparison_chart();
    }
    view_present(client_width, client_height);
    app->dirty = 0;
}

/* 更新客户区的比例与留白，供同一帧的绘制和鼠标选点共用。 */
static void update_viewport(void)
{
    RECT client;
    if (!GetClientRect(window, &client) || client.right <= 0 || client.bottom <= 0) return;
    if (client.right == client_width && client.bottom == client_height) return;
    if (client.right > buffer_width || client.bottom > buffer_height) {
        RECT outer;
        GetWindowRect(window, &outer);
        if (client.right > buffer_width) buffer_width = client.right;
        if (client.bottom > buffer_height) buffer_height = client.bottom;
        // EasyX 扩展后备图像时也会调整外框，把用户设置的尺寸恢复回来。
        view_resize(buffer_width, buffer_height);
        font_height = 0;
        SetWindowPos(window, NULL, outer.left, outer.top, outer.right - outer.left,
                     outer.bottom - outer.top, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    client_width = client.right;
    client_height = client.bottom;
    double scale_x = (double)client_width / WINDOW_W;
    double scale_y = (double)client_height / WINDOW_H;
    scale = scale_x < scale_y ? scale_x : scale_y;
    offset_x = (client_width - pixels(WINDOW_W)) / 2;
    offset_y = (client_height - pixels(WINDOW_H)) / 2;
    hovered_button = NULL;
    app->dirty = 1;
}

/* 启用系统标题栏按键，设置还原后的窗口尺寸，再最大化启动。
 * work 是扣除任务栏后的屏幕工作区。
 */
static void set_window_mode(RECT work)
{
    double fit_x = (work.right - work.left) * 0.84 / WINDOW_W;
    double fit_y = (work.bottom - work.top) * 0.84 / WINDOW_H;
    double window_scale = fit_x < fit_y ? fit_x : fit_y;
    DWORD style = WS_OVERLAPPEDWINDOW | WS_VISIBLE;
    RECT area = {0, 0, (LONG)(WINDOW_W * window_scale), (LONG)(WINDOW_H * window_scale)};
    AdjustWindowRectEx(&area, style, FALSE, (DWORD)GetWindowLongPtrW(window, GWL_EXSTYLE));
    int width = area.right - area.left, height = area.bottom - area.top;
    int left = work.left + (work.right - work.left - width) / 2;
    int top = work.top + (work.bottom - work.top - height) / 2;
    SetWindowLongPtrW(window, GWL_STYLE, style);
    SetWindowPos(window, HWND_TOP, left, top, width, height, SWP_FRAMECHANGED);
    ShowWindow(window, SW_MAXIMIZE);
}

/* 通过系统对话框选择路径，再交给 C 层读写。
 * action 决定对话框用于加载、保存或哪一种导出。
 */
static void use_file(Action action)
{
    wchar_t path[MAX_PATH] = L"maze.maze";
    const wchar_t *filter = L"迷宫文件 (*.maze)\0*.maze\0所有文件 (*.*)\0*.*\0";
    const wchar_t *extension = L"maze";
    if (action == LOAD) path[0] = L'\0';
    if (action == EXPORT_BMP) {
        wcscpy(path, L"maze.bmp");
        filter = L"BMP 图片 (*.bmp)\0*.bmp\0";
        extension = L"bmp";
    }
    if (action == EXPORT_CSV) {
        wcscpy(path, L"maze-benchmark.csv");
        filter = L"CSV 表格 (*.csv)\0*.csv\0";
        extension = L"csv";
    }

    OPENFILENAMEW dialog = {0};
    dialog.lStructSize = sizeof dialog;
    dialog.hwndOwner = window;
    dialog.lpstrFilter = filter;
    dialog.lpstrFile = path;
    dialog.nMaxFile = MAX_PATH;
    dialog.lpstrDefExt = extension;
    dialog.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST |
                   (action == LOAD ? OFN_FILEMUSTEXIST : OFN_OVERWRITEPROMPT);
    BOOL chosen = action == LOAD ? GetOpenFileNameW(&dialog) : GetSaveFileNameW(&dialog);
    if (!chosen) {
        if (CommDlgExtendedError() != 0) app_status(app, L"无法打开文件对话框。");
        return;
    }

    app_use_file(app, action, path);
}

/* 处理按钮点击，把文件选择或普通操作送到对应入口。
 * action 是命中的操作，shift 表示是否按住 Shift。
 */
static void perform(Action action, int shift)
{
    if (!app_enabled(app, action)) return;
    if (action == SAVE || action == LOAD || action == EXPORT_BMP || action == EXPORT_CSV) {
        use_file(action);
        return;
    }
    if (action == BENCHMARK) {
        app_status(app, L"正在执行三种生成方法各 20 个随机迷宫的实验…");
        draw();
    }
    app_action(app, action, shift);
}

/* 按当前页面，在与绘图相同的像素矩形内查找按钮。
 * x、y 是鼠标在客户区中的像素坐标。
 */
static const Button *button_at(int x, int y)
{
    if (app->screen != BOARD) {
        if (inside(pixel_box(back_button.box), x, y)) return &back_button;
        if (app->screen == BATCH_RESULTS && inside(pixel_box(csv_button.box), x, y)) return &csv_button;
        return NULL;
    }
    for (size_t i = 0; i < sizeof controls / sizeof controls[0]; ++i) {
        if (inside(pixel_box(controls[i].box), x, y)) return &controls[i];
    }
    return NULL;
}

/* 点击已确定位于迷宫内部，从实际像素边界确定格子的行或列。
 * position 是扣除窗口留白后的像素位置，origin 是棋盘该轴的逻辑起点，size 是格宽，count 是这一轴上的格数。
 */
static int cell_index(int position, int origin, int size, int count)
{
    for (int i = 0; i < count - 1; ++i) {
        if (position < pixels(origin + (i + 1) * size)) return i;
    }
    return count - 1;
}

/* 左键可触发按钮或指定起点，右键指定终点。
 * message 提供左右键类型以及客户区中的点击位置。
 */
static void mouse_click(ViewMessage message)
{
    if (message.kind == WM_LBUTTONDOWN) {
        const Button *button = button_at(message.x, message.y);
        if (button) {
            perform(button->action, message.shift);
            hovered_button = button_at(message.x, message.y);
            return;
        }
    }
    if (app->screen != BOARD) return;
    int size;
    Rect board = board_rect(&size);
    if (!inside(pixel_box(board), message.x, message.y)) return;
    int col = cell_index(message.x - offset_x, board.x, size, app->maze.cols);
    int row = cell_index(message.y - offset_y, board.y, size, app->maze.rows);
    app_select_cell(app, row * app->maze.cols + col, message.kind == WM_RBUTTONDOWN);
}

/* 将方向键和 WASD 转换为四个移动方向。
 * key 是 Windows 虚拟键码。
 */
static void race_key(int key)
{
    double now = maze_now_ms();
    switch (key) {
        case VK_UP: case 'W': app_move_player(app, NORTH, now); break;
        case VK_RIGHT: case 'D': app_move_player(app, EAST, now); break;
        case VK_DOWN: case 'S': app_move_player(app, SOUTH, now); break;
        case VK_LEFT: case 'A': app_move_player(app, WEST, now); break;
    }
}

/* 分发鼠标和键盘消息，处理悬停及快捷键。
 * message 保存消息类型和对应的鼠标或按键数据。
 */
static void handle_message(ViewMessage message)
{
    switch (message.kind) {
        case WM_MOUSEMOVE: {
            const Button *button = button_at(message.x, message.y);
            if (button != hovered_button) {
                hovered_button = button;
                app->dirty = 1;
            }
            break;
        }
        case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: mouse_click(message); break;
        case WM_KEYDOWN:
            if (message.key == VK_ESCAPE && !message.repeated) {
                if (app->screen != BOARD) perform(BACK, 0);
                else if (app->race.active) perform(RACE, 0);
            } else if (app->race.active) {
                race_key(message.key);
            } else if (message.key == VK_SPACE && !message.repeated) perform(PAUSE, 0);
            break;
    }
}

/* 创建 EasyX 后备图像，最大化窗口并驱动输入和绘制循环。
 * state 指向主程序维护的应用状态，界面从中读取数据并发送操作。
 */
int app_run_window(App *state)
{
    app = state;
    SetProcessDPIAware(); /* EasyX 在实际像素中绘制，避免 Windows 再放大整张位图。 */
    FreeConsole();        /* 图形模式释放启动时的终端；命令行模式在进入这里前返回。 */
    MONITORINFO monitor = {0};
    monitor.cbSize = sizeof monitor;
    POINT origin = {0, 0};
    if (!GetMonitorInfoW(MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY), &monitor)) return 1;
    buffer_width = monitor.rcMonitor.right - monitor.rcMonitor.left;
    buffer_height = monitor.rcMonitor.bottom - monitor.rcMonitor.top;
    window = view_open(buffer_width, buffer_height);
    if (!window) return 1;
    load_banner();
    SetWindowTextW(window, L"迷宫实验室 | Maze Lab");
    set_window_mode(monitor.rcWork);
    /* 每轮先处理输入，再推进计时，有画面变化才重绘。 */
    while (IsWindow(window)) {
        ViewMessage message;
        if (!IsIconic(window)) update_viewport();
        while (view_poll(&message)) handle_message(message);
        app_tick(app, maze_now_ms());
        if (app->dirty && !IsIconic(window)) draw();
        Sleep(12);
    }
    release_banner();
    view_close();
    return 0;
}
