// cbdock: bottom dock with launchers and the window list. No start menu.
#include "common.h"

static Gfx g;
struct Btn { int x, w; string label, cmd; Window win; bool active; };

static vector<Window> listWindows() {
    Atom type; int fmt; unsigned long n = 0, left; unsigned char* p = nullptr;
    vector<Window> v;
    if (XGetWindowProperty(g.d, g.root, XInternAtom(g.d, "_NET_CLIENT_LIST", False), 0, 1024, False,
                           XA_WINDOW, &type, &fmt, &n, &left, &p) == Success && p) {
        v.assign((Window*)p, (Window*)p + n);
        XFree(p);
    }
    return v;
}
static Window activeWindow() {
    Atom type; int fmt; unsigned long n = 0, left; unsigned char* p = nullptr;
    Window w = None;
    if (XGetWindowProperty(g.d, g.root, XInternAtom(g.d, "_NET_ACTIVE_WINDOW", False), 0, 1, False,
                           XA_WINDOW, &type, &fmt, &n, &left, &p) == Success && p) {
        if (n) w = *(Window*)p;
        XFree(p);
    }
    return w;
}
static int ignoreErr(Display*, XErrorEvent*) { return 0; }

int main() {
    if (!g.open()) return 1;
    XSetErrorHandler(ignoreErr);
    int H = std::max(20, atoi(g.str("dock_height", "30").c_str()));
    int sw = DisplayWidth(g.d, g.scr), sh = DisplayHeight(g.d, g.scr);
    int clockW = std::max(100, atoi(g.str("clock_width", "170").c_str()));
    Window win = g.panel(0, sh - H, sw, H, "cbdock", ExposureMask | ButtonPressMask);
    Pixmap buf = XCreatePixmap(g.d, win, sw, H, DefaultDepth(g.d, g.scr));
    XMapRaised(g.d, win);
    vector<Btn> btns;
    while (true) {
        g.reload();
        btns.clear();
        g.rect(buf, 0, 0, sw, H, g.color("panel_bg", "#1b1d1e"));
        g.rect(buf, 0, 0, sw, 1, g.color("border_active", "#d7671d"));
        int x = 6, ty = (H - g.font->height) / 2;
        auto add = [&](const string& label, const string& cmd, Window w, bool act, int width) {
            g.rect(buf, x, 4, width, H - 8, g.color(act ? "menu_hi_bg" : "button_bg", act ? "#d7671d" : "#2c2f30"));
            g.text(buf, x + 8, ty, label, act ? "menu_hi_fg" : "panel_fg", "#d0d0d0", nullptr, width - 12);
            btns.push_back({x, width, label, cmd, w, act});
            x += width + 6;
        };
        add("Files", "cbfm", None, false, g.textW("Files") + 18);
        add("Term", g.str("terminal", "xterm"), None, false, g.textW("Term") + 18);
        add("Stats", "pkill -x cbconky || cbconky", None, false, g.textW("Stats") + 18);
        add("Cube", "@cube", None, false, g.textW("Cube") + 18);
        x += 10;
        auto wins = listWindows();
        Window act = activeWindow();
        int room = sw - clockW - x - 8;
        int each = wins.empty() ? 0 : std::min(180, room / (int)wins.size() - 6);
        for (Window w : wins) {
            if (each < 24) break;
            char* nm = nullptr;
            string t = XFetchName(g.d, w, &nm) && nm ? nm : "window";
            if (nm) XFree(nm);
            add(t, "", w, w == act, each);
        }
        XCopyArea(g.d, buf, win, DefaultGC(g.d, g.scr), 0, 0, sw, H, 0, 0);
        XFlush(g.d);
        waitX(g.d, 500);
        while (XPending(g.d)) {
            XEvent e;
            XNextEvent(g.d, &e);
            if (e.type != ButtonPress || e.xbutton.button != Button1) continue;
            for (auto& b : btns) {
                if (e.xbutton.x < b.x || e.xbutton.x >= b.x + b.w) continue;
                if (b.cmd == "@cube") {
                    XEvent m = {};
                    m.type = ClientMessage;
                    m.xclient.window = g.root;
                    m.xclient.message_type = XInternAtom(g.d, "_CB_CUBE", False);
                    m.xclient.format = 32;
                    XSendEvent(g.d, g.root, False, SubstructureRedirectMask | SubstructureNotifyMask, &m);
                } else if (b.win == None) spawn(b.cmd);
                else {
                    XEvent m = {};
                    m.type = ClientMessage;
                    m.xclient.window = b.win;
                    m.xclient.message_type = XInternAtom(g.d, "_NET_ACTIVE_WINDOW", False);
                    m.xclient.format = 32;
                    XSendEvent(g.d, g.root, False, SubstructureRedirectMask | SubstructureNotifyMask, &m);
                }
            }
        }
    }
}
