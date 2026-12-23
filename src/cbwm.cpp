// cbwm: small stacking window manager with a master right-click menu.
#include "common.h"
#include "menu.h"
#include "cube.h"
#include <X11/Xproto.h>

struct Client {
    Window win, frame;
    int x, y, w, h;
    bool hidden = false, maxed = false;
    int ox = 0, oy = 0, ow = 0, oh = 0, ignore = 0;
    string title;
    int ws = 0;
};
struct Popup { Window win; vector<MenuItem> items; int x, y, w, h, hover = -1; };

static Gfx g;
static Display* d;
static vector<Client*> clients;  // Most recently focused is last.
static vector<Popup> menus;
static int BAR = 22, BORDER = 2, DOCK = 30, ROW = 22;
static bool running = true;
static Client* focused = nullptr;
static int cur = 0;                  // Current desktop.
static XImage* shots[DESKS] = {};    // Last picture of each desktop, for the cube.

static Atom A(const char* n) { return XInternAtom(d, n, False); }
static int xerr(Display*, XErrorEvent* e) {
    if (e->error_code == BadAccess && e->request_code == X_ChangeWindowAttributes) {
        fprintf(stderr, "cbwm: another window manager is already running\n");
        exit(1);
    }
    return 0;  // Windows can vanish at any moment.
}
static Client* byWin(Window w) {
    for (auto c : clients) if (c->win == w || c->frame == w) return c;
    return nullptr;
}
static string titleOf(Window w) {
    Atom type; int fmt; unsigned long n, left; unsigned char* p = nullptr;
    string s;
    if (XGetWindowProperty(d, w, A("_NET_WM_NAME"), 0, 256, False, A("UTF8_STRING"), &type, &fmt, &n,
                           &left, &p) == Success && p) {
        if (n) s = (char*)p;
        XFree(p);
    }
    if (s.empty()) { char* nm = nullptr; if (XFetchName(d, w, &nm) && nm) { s = nm; XFree(nm); } }
    return s.empty() ? "window" : s;
}
static void publish() {
    vector<Window> l;
    for (auto c : clients) if (c->ws == cur) l.push_back(c->win);
    std::sort(l.begin(), l.end());
    XChangeProperty(d, g.root, A("_NET_CLIENT_LIST"), XA_WINDOW, 32, PropModeReplace,
                    (unsigned char*)l.data(), l.size());
    Window a = focused ? focused->win : None;
    XChangeProperty(d, g.root, A("_NET_ACTIVE_WINDOW"), XA_WINDOW, 32, PropModeReplace,
                    (unsigned char*)&a, 1);
}
static void draw(Client* c) {
    bool on = c == focused;
    XSetWindowBackground(d, c->frame, g.color(on ? "border_active" : "border_inactive",
                                              on ? "#d7671d" : "#3a3d3e"));
    XClearWindow(d, c->frame);
    g.rect(c->frame, BORDER, BORDER, c->w, BAR - BORDER, g.color("title_bg", "#242728"));
    g.text(c->frame, 8, 3, c->title, on ? "title_fg" : "title_dim", on ? "#f2f2f2" : "#8a8a8a",
           nullptr, c->w - 70);
    const char* b[] = {"_", "□", "×"};
    for (int i = 0; i < 3; i++)
        g.text(c->frame, c->w + BORDER - 60 + i * 20 + 6, 3, b[i], "title_fg", "#f2f2f2");
}
static void raisePanels() {
    Window r, p, *kids = nullptr; unsigned n = 0;
    if (!XQueryTree(d, g.root, &r, &p, &kids, &n)) return;
    for (const char* want : {"cbdock", "cbclock"})
        for (unsigned i = 0; i < n; i++) {
            XClassHint h;
            if (XGetClassHint(d, kids[i], &h)) {
                if (string(h.res_name) == want) XRaiseWindow(d, kids[i]);
                XFree(h.res_name); XFree(h.res_class);
            }
        }
    if (kids) XFree(kids);
    for (auto& m : menus) XRaiseWindow(d, m.win);
}
static void showDesk(int n);
static void closeMenus(size_t keep = 0);
static void focus(Client* c) {
    if (c && c->ws != cur) showDesk(c->ws);
    Client* old = focused;
    focused = c;
    if (old && old != c) draw(old);
    if (c) {
        if (c->hidden) { XMapWindow(d, c->frame); c->hidden = false; }
        XRaiseWindow(d, c->frame);
        XSetInputFocus(d, c->win, RevertToPointerRoot, CurrentTime);
        clients.erase(std::find(clients.begin(), clients.end(), c));
        clients.push_back(c);
        draw(c);
    } else {
        XSetInputFocus(d, g.root, RevertToPointerRoot, CurrentTime);  // so Tab reaches us
    }
    raisePanels();
    publish();
}
static void focusTop() {
    for (auto i = clients.rbegin(); i != clients.rend(); ++i)
        if (!(*i)->hidden && (*i)->ws == cur) { focus(*i); return; }
    focus(nullptr);
}
static void showDesk(int n) {
    cur = n;
    for (auto c : clients) {
        if (c->ws == cur && !c->hidden) XMapWindow(d, c->frame);
        else XUnmapWindow(d, c->frame);
    }
    if (focused && focused->ws != cur) { Client* old = focused; focused = nullptr; draw(old); }
    publish();
}
static XImage* blank() {  // A desktop not visited yet: just the wallpaper.
    int sw = DisplayWidth(d, g.scr), sh = DisplayHeight(d, g.scr);
    Window w = XCreateSimpleWindow(d, g.root, 0, 0, sw, sh, 0, 0, 0);
    XSetWindowAttributes a;
    a.override_redirect = True;
    a.background_pixmap = ParentRelative;
    XChangeWindowAttributes(d, w, CWOverrideRedirect | CWBackPixmap, &a);
    XMapRaised(d, w);
    XClearWindow(d, w);
    XSync(d, False);
    XImage* im = XGetImage(d, g.root, 0, 0, sw, sh, AllPlanes, ZPixmap);
    XDestroyWindow(d, w);
    return im;
}
static void cube(int step) {
    closeMenus();
    g.reload();
    XSync(d, False);
    usleep(30000);  // Let a closing menu repaint before the picture is taken.
    int sw = DisplayWidth(d, g.scr), sh = DisplayHeight(d, g.scr);
    if (shots[cur]) XDestroyImage(shots[cur]);
    shots[cur] = XGetImage(d, g.root, 0, 0, sw, sh, AllPlanes, ZPixmap);
    XImage* empty = blank();
    XImage* faces[DESKS];
    for (int i = 0; i < DESKS; i++) faces[i] = shots[i] ? shots[i] : empty;
    Cube c(g, faces);
    int n = c.run(cur, step);
    showDesk(n);
    focusTop();
    c.close();
    XDestroyImage(empty);
    raisePanels();
}
static void sendWindow() {
    Client* c = focused;
    if (!c) return;
    int to = (c->ws + 1) % DESKS;
    c->ws = to;
    if (shots[to]) { XDestroyImage(shots[to]); shots[to] = nullptr; }
    XUnmapWindow(d, c->frame);
    focused = nullptr;
    draw(c);
    focusTop();
}
static void apply(Client* c) {
    XMoveResizeWindow(d, c->frame, c->x, c->y, c->w + 2 * BORDER, c->h + BAR + BORDER);
    XMoveResizeWindow(d, c->win, BORDER, BAR, c->w, c->h);
    XEvent e = {};
    e.type = ConfigureNotify;
    e.xconfigure.display = d;
    e.xconfigure.event = e.xconfigure.window = c->win;
    e.xconfigure.x = c->x + BORDER;
    e.xconfigure.y = c->y + BAR;
    e.xconfigure.width = c->w;
    e.xconfigure.height = c->h;
    XSendEvent(d, c->win, False, StructureNotifyMask, &e);
    draw(c);
}
static void manage(Window w, bool existing) {
    XWindowAttributes a;
    if (!XGetWindowAttributes(d, w, &a) || a.override_redirect) return;
    if (existing && a.map_state != IsViewable) return;
    if (byWin(w)) return;
    int sw = DisplayWidth(d, g.scr), sh = DisplayHeight(d, g.scr) - DOCK;
    static int step = 0;
    Client* c = new Client();
    c->win = w;
    c->ws = cur;
    c->w = std::max(80, std::min(a.width, sw - 2 * BORDER));
    c->h = std::max(50, std::min(a.height, sh - BAR - BORDER));
    int off = (step++ % 8) * 26;
    c->x = std::max(0, std::min((sw - c->w) / 3 + off, sw - c->w - 2 * BORDER));
    c->y = std::max(0, std::min((sh - c->h) / 3 + off, sh - c->h - BAR - BORDER));
    c->title = titleOf(w);
    c->frame = XCreateSimpleWindow(d, g.root, c->x, c->y, c->w + 2 * BORDER, c->h + BAR + BORDER, 0, 0, 0);
    XSelectInput(d, c->frame, ExposureMask | ButtonPressMask | SubstructureRedirectMask |
                                  SubstructureNotifyMask);
    XSelectInput(d, w, PropertyChangeMask);
    XAddToSaveSet(d, w);
    XSetWindowBorderWidth(d, w, 0);
    if (existing) c->ignore++;
    XReparentWindow(d, w, c->frame, BORDER, BAR);
    // Click to focus.
    XGrabButton(d, Button1, AnyModifier, w, False, ButtonPressMask, GrabModeSync, GrabModeAsync, None, None);
    clients.push_back(c);
    XMapWindow(d, c->frame);
    XMapWindow(d, w);
    apply(c);
    focus(c);
}
static void unmanage(Client* c, bool destroyed) {
    if (!destroyed) {
        XReparentWindow(d, c->win, g.root, c->x, c->y);
        XRemoveFromSaveSet(d, c->win);
    }
    XDestroyWindow(d, c->frame);
    clients.erase(std::find(clients.begin(), clients.end(), c));
    bool was = focused == c;
    if (c->ws != cur && shots[c->ws]) { XDestroyImage(shots[c->ws]); shots[c->ws] = nullptr; }
    if (was) focused = nullptr;
    delete c;
    if (was) focusTop(); else publish();
}
static void closeClient(Client* c) {
    Atom* p = nullptr; int n = 0; bool polite = false;
    Atom del = A("WM_DELETE_WINDOW");
    if (XGetWMProtocols(d, c->win, &p, &n)) {
        for (int i = 0; i < n; i++) if (p[i] == del) polite = true;
        XFree(p);
    }
    if (!polite) { XKillClient(d, c->win); return; }
    XEvent e = {};
    e.type = ClientMessage;
    e.xclient.window = c->win;
    e.xclient.message_type = A("WM_PROTOCOLS");
    e.xclient.format = 32;
    e.xclient.data.l[0] = del;
    e.xclient.data.l[1] = CurrentTime;
    XSendEvent(d, c->win, False, NoEventMask, &e);
}
static void minimize(Client* c) {
    c->hidden = true;
    XUnmapWindow(d, c->frame);
    if (focused == c) { focused = nullptr; focusTop(); }
}
static void maximize(Client* c) {
    if (c->maxed) { c->x = c->ox; c->y = c->oy; c->w = c->ow; c->h = c->oh; }
    else {
        c->ox = c->x; c->oy = c->y; c->ow = c->w; c->oh = c->h;
        c->x = c->y = 0;
        c->w = DisplayWidth(d, g.scr) - 2 * BORDER;
        c->h = DisplayHeight(d, g.scr) - DOCK - BAR - BORDER;
    }
    c->maxed = !c->maxed;
    apply(c);
}
// Drag to move (or resize) until the button is released.
static void drag(Client* c, int rx, int ry, bool resize) {
    if (XGrabPointer(d, g.root, False, ButtonReleaseMask | PointerMotionMask, GrabModeAsync,
                     GrabModeAsync, None, XCreateFontCursor(d, resize ? XC_sizing : XC_fleur),
                     CurrentTime) != GrabSuccess) return;
    int sx = c->x, sy = c->y, sw = c->w, sh = c->h;
    XEvent e;
    while (true) {
        XMaskEvent(d, ButtonReleaseMask | PointerMotionMask | ExposureMask, &e);
        if (e.type == ButtonRelease) break;
        if (e.type != MotionNotify) continue;
        int dx = e.xmotion.x_root - rx, dy = e.xmotion.y_root - ry;
        if (resize) { c->w = std::max(80, sw + dx); c->h = std::max(50, sh + dy); }
        else { c->x = sx + dx; c->y = std::max(0, sy + dy); }
        apply(c);
    }
    XUngrabPointer(d, CurrentTime);
}

static void drawMenu(Popup& m) {
    g.rect(m.win, 0, 0, m.w, m.h, g.color("menu_bg", "#1b1d1e"));
    int y = 4;
    for (size_t i = 0; i < m.items.size(); i++) {
        MenuItem& it = m.items[i];
        if (it.sep) { g.rect(m.win, 8, y + 3, m.w - 16, 1, g.color("menu_line", "#4a4d4e")); y += 7; continue; }
        bool on = (int)i == m.hover;
        if (on) g.rect(m.win, 2, y, m.w - 4, ROW, g.color("menu_hi_bg", "#d7671d"));
        g.text(m.win, 12, y + 3, it.label, on ? "menu_hi_fg" : "menu_fg", on ? "#ffffff" : "#d0d0d0",
               nullptr, m.w - 36);
        if (it.sub) g.text(m.win, m.w - 18, y + 3, "›", on ? "menu_hi_fg" : "menu_fg", "#d0d0d0");
        y += ROW;
    }
}
static int rowAt(Popup& m, int py, int* top) {
    int y = 4;
    for (size_t i = 0; i < m.items.size(); i++) {
        int h = m.items[i].sep ? 7 : ROW;
        if (py >= y && py < y + h) { if (top) *top = y; return m.items[i].sep ? -1 : (int)i; }
        y += h;
    }
    return -1;
}
static void closeMenus(size_t keep) {
    while (menus.size() > keep) { XDestroyWindow(d, menus.back().win); menus.pop_back(); }
    if (menus.empty()) XUngrabPointer(d, CurrentTime);
}
static void openMenu(const vector<MenuItem>& items, int x, int y, int parentW = 0) {
    Popup m;
    int sw = DisplayWidth(d, g.scr), sh = DisplayHeight(d, g.scr);
    // Very long categories are folded into a "More" submenu.
    size_t fit = std::max(4, (sh - 16) / ROW - 1);
    if (items.size() > fit) {
        m.items.assign(items.begin(), items.begin() + fit - 1);
        MenuItem more;
        more.label = "More"; more.sub = true;
        more.kids.assign(items.begin() + fit - 1, items.end());
        m.items.push_back(more);
    } else m.items = items;
    m.w = 150; m.h = 8;
    for (auto& it : m.items) {
        m.w = std::max(m.w, g.textW(it.label) + 48);
        m.h += it.sep ? 7 : ROW;
    }
    m.w = std::min(m.w, 320);
    if (m.items.empty()) m.h = 8 + ROW;
    if (x + m.w > sw) x = parentW ? x - parentW - m.w : sw - m.w;
    if (y + m.h > sh) y = sh - m.h;
    m.x = std::max(0, x); m.y = std::max(0, y);
    XSetWindowAttributes a;
    a.override_redirect = True;
    a.event_mask = ExposureMask;
    a.border_pixel = g.color("border_active", "#d7671d");
    m.win = XCreateWindow(d, g.root, m.x, m.y, m.w, m.h, 1, CopyFromParent, InputOutput, CopyFromParent,
                          CWOverrideRedirect | CWEventMask | CWBorderPixel, &a);
    XMapRaised(d, m.win);
    menus.push_back(m);
    drawMenu(menus.back());
}
static void rootMenu(int x, int y) {
    closeMenus();
    g.reload();  // Edits to theme.conf and menu.xml apply on the next right-click.
    vector<MenuItem> items = loadMenu(g.str("terminal", "xterm"));
    auto entry = [](const string& label, const string& action, const string& exec = "") {
        MenuItem m;
        m.label = label; m.action = action; m.exec = exec;
        return m;
    };
    MenuItem wall = entry("Wallpaper", "");
    wall.sub = true;
    wall.kids = {entry("Choose a picture...", "", "cbfm " + shq(home())), entry("Stretch", "stretch"),
                 entry("Repeat", "repeat"), entry("No wallpaper", "nowall")};
    size_t at = items.empty() ? 0 : items.size() - 1;
    items.insert(items.begin() + at, {entry("Desktop cube", "cube"),
                                      entry("Send window to next desktop", "send"), wall});
    openMenu(items, x, y);
    XGrabPointer(d, g.root, False, ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
                 GrabModeAsync, GrabModeAsync, None, None, CurrentTime);
}
static int menuAt(int rx, int ry) {
    for (int i = (int)menus.size() - 1; i >= 0; i--) {
        Popup& m = menus[i];
        if (rx >= m.x && rx < m.x + m.w && ry >= m.y && ry < m.y + m.h) return i;
    }
    return -1;
}
static void menuMotion(int rx, int ry) {
    int i = menuAt(rx, ry);
    if (i < 0) return;
    int top = 0, r = rowAt(menus[i], ry - menus[i].y, &top);
    if (r == menus[i].hover) return;
    closeMenus(i + 1);
    menus[i].hover = r;
    drawMenu(menus[i]);
    if (r >= 0 && menus[i].items[r].sub) {
        Popup p = menus[i];
        openMenu(p.items[r].kids, p.x + p.w, p.y + top - 4, p.w);
    }
}
static void newWallpaper() {
    g.stamp = -1;
    g.reload();
    setWallpaper(g);
    for (auto& s : shots) if (s) { XDestroyImage(s); s = nullptr; }
}
static void menuClick(int rx, int ry) {
    int i = menuAt(rx, ry);
    if (i < 0) { closeMenus(); return; }
    int r = rowAt(menus[i], ry - menus[i].y, nullptr);
    if (r < 0 || menus[i].items[r].sub) return;
    MenuItem it = menus[i].items[r];
    closeMenus();
    if (it.action == "exit") running = false;
    else if (it.action == "cube") cube(1);
    else if (it.action == "send") sendWindow();
    else if (it.action == "stretch" || it.action == "repeat") { saveConf("wallpaper_mode", it.action); newWallpaper(); }
    else if (it.action == "nowall") { saveConf("wallpaper", ""); newWallpaper(); }
    else if (it.action == "restart-panels") spawn("pkill -x cbdock; pkill -x cbclock; pkill -x cbconky; sh " + shq(cfgDir() + "/autostart"));
    else if (!it.exec.empty()) spawn(it.exec);
}

int main() {
    if (!g.open()) return 1;
    d = g.d;
    XSetErrorHandler(xerr);
    DOCK = std::stoi("0" + g.str("dock_height", "30"));
    if (DOCK < 20) DOCK = 30;
    XSelectInput(d, g.root, SubstructureRedirectMask | SubstructureNotifyMask | ButtonPressMask | KeyPressMask);
    XSync(d, False);
    XDefineCursor(d, g.root, XCreateFontCursor(d, XC_left_ptr));
    setWallpaper(g);
    // Ctrl+Tab spins the cube from anywhere (with or without Shift, Caps Lock, Num Lock).
    for (unsigned extra : {0u, (unsigned)ShiftMask, (unsigned)LockMask, (unsigned)Mod2Mask})
        XGrabKey(d, XKeysymToKeycode(d, XK_Tab), ControlMask | extra, g.root, True, GrabModeAsync, GrabModeAsync);
    // Alt+Tab cycles, Alt+F4 closes, Super+Return opens a terminal.
    XGrabKey(d, XKeysymToKeycode(d, XK_Tab), Mod1Mask, g.root, True, GrabModeAsync, GrabModeAsync);
    XGrabKey(d, XKeysymToKeycode(d, XK_F4), Mod1Mask, g.root, True, GrabModeAsync, GrabModeAsync);
    XGrabKey(d, XKeysymToKeycode(d, XK_Return), Mod4Mask, g.root, True, GrabModeAsync, GrabModeAsync);
    signal(SIGCHLD, SIG_DFL);

    Window r, p, *kids = nullptr; unsigned n = 0;
    if (XQueryTree(d, g.root, &r, &p, &kids, &n)) {
        for (unsigned i = 0; i < n; i++) manage(kids[i], true);
        if (kids) XFree(kids);
    }
    publish();
    spawn("sh " + shq(cfgDir() + "/autostart"));

    XEvent e;
    while (running) {
        XNextEvent(d, &e);
        switch (e.type) {
        case MapRequest:
            if (Client* c = byWin(e.xmaprequest.window)) focus(c);
            else manage(e.xmaprequest.window, false);
            break;
        case ConfigureRequest: {
            auto& q = e.xconfigurerequest;
            if (Client* c = byWin(q.window)) {
                if (q.value_mask & CWWidth) c->w = q.width;
                if (q.value_mask & CWHeight) c->h = q.height;
                apply(c);
            } else {
                XWindowChanges w = {q.x, q.y, q.width, q.height, q.border_width, q.above, q.detail};
                XConfigureWindow(d, q.window, q.value_mask, &w);
            }
            break;
        }
        case MapNotify:
            if (e.xmap.override_redirect) raisePanels();
            break;
        case UnmapNotify:
            if (Client* c = byWin(e.xunmap.window))
                if (e.xunmap.window == c->win) {
                    if (c->ignore > 0) c->ignore--;
                    else unmanage(c, false);
                }
            break;
        case DestroyNotify:
            if (Client* c = byWin(e.xdestroywindow.window))
                if (e.xdestroywindow.window == c->win) unmanage(c, true);
            break;
        case PropertyNotify:
            if (Client* c = byWin(e.xproperty.window)) {
                string t = titleOf(c->win);
                if (t != c->title) { c->title = t; draw(c); }
            }
            break;
        case Expose:
            if (e.xexpose.count) break;
            if (Client* c = byWin(e.xexpose.window)) draw(c);
            for (auto& m : menus) if (m.win == e.xexpose.window) drawMenu(m);
            break;
        case ClientMessage:
            if (e.xclient.message_type == A("_CB_CUBE")) cube(1);
            if (e.xclient.message_type == A("_CB_WALLPAPER")) newWallpaper();
            if (e.xclient.message_type == A("_NET_ACTIVE_WINDOW"))
                if (Client* c = byWin(e.xclient.window)) {
                    if (c == focused && !c->hidden) minimize(c); else focus(c);
                }
            break;
        case MotionNotify:
            if (!menus.empty()) menuMotion(e.xmotion.x_root, e.xmotion.y_root);
            break;
        case ButtonRelease:
            if (!menus.empty() && e.xbutton.button == Button1) menuClick(e.xbutton.x_root, e.xbutton.y_root);
            break;
        case ButtonPress: {
            auto& b = e.xbutton;
            if (!menus.empty()) {
                if (menuAt(b.x_root, b.y_root) < 0) closeMenus();
                break;
            }
            if (b.window == g.root) {
                if (b.button == Button3 && b.subwindow == None) rootMenu(b.x_root, b.y_root);
                else if (b.button == Button3) {
                    // Right-click on the desktop monitor still opens the menu.
                    XClassHint h;
                    if (XGetClassHint(d, b.subwindow, &h)) {
                        if (string(h.res_name) == "cbconky") rootMenu(b.x_root, b.y_root);
                        XFree(h.res_name); XFree(h.res_class);
                    }
                }
                else if (b.button == Button1 && b.subwindow == None) focus(nullptr);
                break;
            }
            Client* c = byWin(b.window);
            if (!c) break;
            focus(c);
            if (b.window == c->win) { XAllowEvents(d, ReplayPointer, CurrentTime); break; }
            if (b.y < BAR && b.x >= c->w + BORDER - 60) {
                int i = (b.x - (c->w + BORDER - 60)) / 20;
                if (i <= 0) minimize(c); else if (i == 1) maximize(c); else closeClient(c);
            } else if (b.y >= c->h + BAR - 8 && b.x >= c->w - 8) drag(c, b.x_root, b.y_root, true);
            else if (b.y < BAR) drag(c, b.x_root, b.y_root, b.button == Button3);
            break;
        }
        case KeyPress: {
            KeySym k = XLookupKeysym(&e.xkey, 0);
            bool plain = !(e.xkey.state & (Mod1Mask | Mod4Mask));
            if (k == XK_Tab && plain && ((e.xkey.state & ControlMask) || !focused)) cube(e.xkey.state & ShiftMask ? -1 : 1);
            else if (k == XK_Return && (e.xkey.state & Mod4Mask)) spawn(g.str("terminal", "xterm"));
            else if (k == XK_F4 && focused) closeClient(focused);
            else if (k == XK_Tab) {
                for (auto c : clients) if (c->ws == cur) { focus(c); break; }
            }
            break;
        }
        }
    }
    for (auto c : clients) closeClient(c);
    XCloseDisplay(d);
    return 0;
}
