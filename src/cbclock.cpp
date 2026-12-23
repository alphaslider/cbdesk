// cbclock: stand-alone clock that sits in the bottom-right corner of the dock.
#include "common.h"
#include <ctime>

int main() {
    Gfx g;
    if (!g.open()) return 1;
    int H = std::max(20, atoi(g.str("dock_height", "30").c_str()));
    int W = std::max(100, atoi(g.str("clock_width", "170").c_str()));
    int sw = DisplayWidth(g.d, g.scr), sh = DisplayHeight(g.d, g.scr);
    Window win = g.panel(sw - W, sh - H + 1, W, H - 1, "cbclock", ExposureMask);
    Pixmap buf = XCreatePixmap(g.d, win, W, H, DefaultDepth(g.d, g.scr));
    XMapRaised(g.d, win);
    while (true) {
        g.reload();
        char s[128];
        time_t t = time(nullptr);
        if (!strftime(s, sizeof s, g.str("clock_format", "%a %d %b  %H:%M:%S").c_str(), localtime(&t))) s[0] = 0;
        g.rect(buf, 0, 0, W, H, g.color("panel_bg", "#1b1d1e"));
        g.text(buf, W - g.textW(s) - 10, (H - g.font->height) / 2, s, "clock_fg", "#f0a060");
        XCopyArea(g.d, buf, win, DefaultGC(g.d, g.scr), 0, 0, W, H - 1, 0, 0);
        XFlush(g.d);
        waitX(g.d, 250);
        XEvent e;
        while (XPending(g.d)) XNextEvent(g.d, &e);
    }
}
