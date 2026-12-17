/* EasyX 需要 C++。这里仅向 C 界面暴露窗口、输入和基础绘图函数。 */
#ifndef MAZE_EASYX_BRIDGE_H
#define MAZE_EASYX_BRIDGE_H

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    unsigned int kind;
    int x, y, shift, key, repeated;
} ViewMessage;

HWND view_open(int width, int height);
void view_close(void);
void view_resize(int width, int height);
void view_present(int width, int height);
int view_poll(ViewMessage *message);
HDC view_canvas(void);

void view_fill(int left, int top, int right, int bottom, COLORREF color);
void view_round_box(int x, int y, int width, int height, int radius, COLORREF color);
void view_route(const POINT *centers, int count, int cell_size, COLORREF color);
void view_pen(int width, COLORREF color);
void view_line(int x1, int y1, int x2, int y2);
void view_dot(int x, int y, int radius, COLORREF color);
void view_font(int height, int bold);
SIZE view_text_size(const wchar_t *text);
void view_text(int x, int y, const wchar_t *text, COLORREF color);

#ifdef __cplusplus
}
#endif
#endif
