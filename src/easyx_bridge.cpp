/* EasyX 薄接口，把窗口、输入和基础绘图函数提供给 C 代码。 */
#include "easyx_bridge.h"
#include <gdiplus.h>
#include <easyx.h>

/* 创建 EasyX 窗口并启用批量绘制。width、height 是初始像素宽高。 */
HWND view_open(int width, int height)
{
    HWND window = initgraph(width, height);
    if (window) BeginBatchDraw();
    return window;
}

/* 结束批量绘制并关闭 EasyX 窗口。 */
void view_close(void)
{
    EndBatchDraw();
    closegraph();
}

/* 调整后备图像。width、height 是新像素宽高。 */
void view_resize(int width, int height) { Resize(NULL, width, height); }
/* 把左上角的 width × height 像素提交到窗口。 */
void view_present(int width, int height) { FlushBatchDraw(0, 0, width - 1, height - 1); }
/* 返回当前后备图像的设备上下文，供 Windows 位图绘制使用。 */
HDC view_canvas(void) { return GetImageHDC(); }

/* 尝试读取一条鼠标或键盘消息，message 接收转换后的数据。有消息时返回 1。 */
int view_poll(ViewMessage *message)
{
    ExMessage raw;
    if (!peekmessage(&raw, EX_MOUSE | EX_KEY)) return 0;
    *message = {};
    message->kind = raw.message;
    if (raw.message >= WM_MOUSEFIRST && raw.message <= WM_MOUSELAST) {
        message->x = raw.x;
        message->y = raw.y;
        message->shift = raw.shift;
    } else if (raw.message == WM_KEYDOWN) {
        message->key = raw.vkcode;
        message->repeated = raw.prevdown;
    }
    return 1;
}

/* 用 color 填充矩形。left、top 是左上边界，right、bottom 是右下边界且不包含在内。 */
void view_fill(int left, int top, int right, int bottom, COLORREF color)
{
    setfillcolor(color);
    solidrectangle(left, top, right - 1, bottom - 1);
}

void view_round_box(int x, int y, int width, int height, int radius, COLORREF color)
{
    setfillcolor(color);
    solidroundrect(x, y, x + width - 1, y + height - 1, radius * 2, radius * 2);
}

/* 使用系统自带的 GDI+ 画抗锯齿曲线。只在首次描线时初始化一次。 */
struct RouteDrawing {
    ULONG_PTR token = 0;
    RouteDrawing() {
        Gdiplus::GdiplusStartupInput input;
        Gdiplus::GdiplusStartup(&token, &input, nullptr);
    }
    ~RouteDrawing() { if (token) Gdiplus::GdiplusShutdown(token); }
};

void view_route(const POINT *centers, int count, int cell_size, COLORREF color)
{
    static RouteDrawing drawing;
    if (count < 2) return;
    if (!drawing.token || cell_size < 7) {
        view_pen(cell_size >= 4 ? 2 : 1, color);
        for (int i = 1; i < count; ++i)
            view_line(centers[i-1].x, centers[i-1].y, centers[i].x, centers[i].y);
        return;
    }
    Gdiplus::Graphics graphics(view_canvas());
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::GraphicsPath path;
    Gdiplus::PointF start(centers[0].x, centers[0].y);
    for (int i = 1; i + 1 < count; ++i) {
        const POINT &a = centers[i-1], &b = centers[i], &c = centers[i+1];
        if (a.x == c.x || a.y == c.y) continue;
        // 在转弯格内提前三分之一格转向，曲线始终留在通道内。
        Gdiplus::PointF corner(b.x, b.y);
        Gdiplus::PointF in(b.x + (a.x-b.x)*0.34f, b.y + (a.y-b.y)*0.34f);
        Gdiplus::PointF out(b.x + (c.x-b.x)*0.34f, b.y + (c.y-b.y)*0.34f);
        path.AddLine(start, in);
        path.AddBezier(in, corner, corner, out);
        start = out;
    }
    path.AddLine(start, Gdiplus::PointF(centers[count-1].x, centers[count-1].y));
    Gdiplus::Color gold(255, GetRValue(color), GetGValue(color), GetBValue(color));
    Gdiplus::Pen glow(Gdiplus::Color(60, 255, 185, 61), cell_size * 0.47f);
    Gdiplus::Pen core(gold, cell_size * 0.22f);
    graphics.DrawPath(&glow, &path);
    graphics.DrawPath(&core, &path);
}

/* 设置后续画线的画笔。width 是像素线宽，color 是线色。 */
void view_pen(int width, COLORREF color) { setlinestyle(PS_SOLID, width); setlinecolor(color); }
/* 连接像素坐标 (x1, y1) 和 (x2, y2)，沿用当前画笔。 */
void view_line(int x1, int y1, int x2, int y2) { line(x1, y1, x2, y2); }

/* 在像素坐标 (x, y) 画实心圆，radius 是像素半径，color 是填充色。 */
void view_dot(int x, int y, int radius, COLORREF color)
{
    setfillcolor(color);
    solidcircle(x, y, radius);
}

/* 设置界面字体。height 是像素字高。 */
void view_font(int height, int bold)
{
    settextstyle(height, 0, L"Microsoft YaHei UI", 0, 0, bold ? FW_BOLD : FW_NORMAL, false, false, false,
                 DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                 DEFAULT_PITCH | FF_DONTCARE);
}

/* 按当前字体测量宽字符串 text 的像素宽高。 */
SIZE view_text_size(const wchar_t *text) { return {textwidth(text), textheight(text)}; }

/* 用 color 在像素坐标 (x, y) 绘制宽字符串 text。 */
void view_text(int x, int y, const wchar_t *text, COLORREF color)
{
    setbkmode(TRANSPARENT);
    settextcolor(color);
    outtextxy(x, y, text);
}
