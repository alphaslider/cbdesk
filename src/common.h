// Shared helpers: theme, drawing, process launching.
#pragma once
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/Xft/Xft.h>
#include <X11/cursorfont.h>
#include <X11/keysym.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <csignal>
#include <cstdlib>
#include <cstdio>
#include <string>
#include <vector>
#include <map>
#include <fstream>
#include <sstream>
#include <algorithm>

using std::string;
using std::vector;

inline string home() { const char* h = getenv("HOME"); return h ? h : "/tmp"; }
inline string cfgDir() { return home() + "/.config/cbdesk"; }
inline string trim(const string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == string::npos ? "" : s.substr(a, b - a + 1);
}
inline std::map<string, string> loadConf() {
    std::map<string, string> m;
    std::ifstream f(cfgDir() + "/theme.conf");
    string l;
    while (std::getline(f, l)) {
        l = trim(l);
        if (l.empty() || l[0] == '#') continue;
        size_t e = l.find('=');
        if (e != string::npos) m[trim(l.substr(0, e))] = trim(l.substr(e + 1));
    }
    return m;
}
// Change one setting in theme.conf, keeping everything else.
inline void saveConf(const string& key, const string& val) {
    string path = cfgDir() + "/theme.conf", out, l;
    bool done = false;
    {
        std::ifstream f(path);
        while (std::getline(f, l)) {
            size_t e = l.find('=');
            if (e != string::npos && trim(l.substr(0, e)) == key) { l = key + " = " + val; done = true; }
            out += l + "\n";
        }
    }
    if (!done) out += key + " = " + val + "\n";
    std::ofstream(path) << out;
}
// Run a shell command fully detached.
inline void spawn(const string& cmd) {
    pid_t p = fork();
    if (p == 0) {
        if (fork() == 0) {
            setsid();
            execl("/bin/sh", "sh", "-c", cmd.c_str(), (char*)nullptr);
            _exit(127);
        }
        _exit(0);
    }
    if (p > 0) waitpid(p, nullptr, 0);
}
inline string shq(const string& s) {
    string o = "'";
    for (char c : s) { if (c == '\'') o += "'\\''"; else o += c; }
    return o + "'";
}

struct Gfx {
    Display* d = nullptr;
    int scr = 0;
    Window root = 0;
    std::map<string, string> conf;
    XftFont* font = nullptr;
    XftFont* big = nullptr;

    bool open() {
        d = XOpenDisplay(nullptr);
        if (!d) { fprintf(stderr, "cbdesk: cannot open display\n"); return false; }
        scr = DefaultScreen(d);
        root = RootWindow(d, scr);
        XSetGraphicsExposures(d, DefaultGC(d, scr), False);  // else every XCopyArea wakes us again
        reload();
        return true;
    }
    time_t stamp = -1;
    // Cheap to call often: only does work when theme.conf has changed.
    void reload() {
        struct stat st;
        time_t now = stat((cfgDir() + "/theme.conf").c_str(), &st) == 0 ? st.st_mtime : 0;
        if (now == stamp) return;
        stamp = now;
        conf = loadConf();
        if (font) XftFontClose(d, font);
        if (big) XftFontClose(d, big);
        font = XftFontOpenName(d, scr, str("font", "monospace:size=10").c_str());
        big = XftFontOpenName(d, scr, str("font_big", "monospace:size=14:bold").c_str());
    }
    string str(const string& k, const string& def) const {
        auto i = conf.find(k);
        return i == conf.end() || i->second.empty() ? def : i->second;
    }
    unsigned long color(const string& k, const char* def) const {
        XColor c;
        Colormap cm = DefaultColormap(d, scr);
        if (!XParseColor(d, cm, str(k, def).c_str(), &c)) XParseColor(d, cm, def, &c);
        XAllocColor(d, cm, &c);
        return c.pixel;
    }
    void rect(Drawable w, int x, int y, int wd, int h, unsigned long px) const {
        if (wd <= 0 || h <= 0) return;
        GC gc = XCreateGC(d, w, 0, nullptr);
        XSetForeground(d, gc, px);
        XFillRectangle(d, w, gc, x, y, wd, h);
        XFreeGC(d, gc);
    }
    int textW(const string& s, XftFont* f = nullptr) const {
        XGlyphInfo g;
        XftTextExtentsUtf8(d, f ? f : font, (const FcChar8*)s.c_str(), s.size(), &g);
        return g.xOff;
    }
    // y is the top of the text line.
    void text(Drawable w, int x, int y, const string& s, const string& key, const char* def,
              XftFont* f = nullptr, int clipW = 0) const {
        if (!f) f = font;
        XftDraw* dr = XftDrawCreate(d, w, DefaultVisual(d, scr), DefaultColormap(d, scr));
        XRenderColor rc;
        XColor c;
        if (!XParseColor(d, DefaultColormap(d, scr), str(key, def).c_str(), &c))
            XParseColor(d, DefaultColormap(d, scr), def, &c);
        rc.red = c.red; rc.green = c.green; rc.blue = c.blue; rc.alpha = 0xffff;
        XftColor xc;
        XftColorAllocValue(d, DefaultVisual(d, scr), DefaultColormap(d, scr), &rc, &xc);
        if (clipW > 0) {
            XRectangle r = {0, 0, (unsigned short)clipW, (unsigned short)(f->height + 4)};
            XftDrawSetClipRectangles(dr, x, y, &r, 1);
        }
        XftDrawStringUtf8(dr, &xc, f, x, y + f->ascent, (const FcChar8*)s.c_str(), s.size());
        XftColorFree(d, DefaultVisual(d, scr), DefaultColormap(d, scr), &xc);
        XftDrawDestroy(dr);
    }
    void setClass(Window w, const char* name) const {
        XClassHint h = {(char*)name, (char*)name};
        XSetClassHint(d, w, &h);
        XStoreName(d, w, name);
    }
    // Panel-style window the window manager leaves alone.
    Window panel(int x, int y, int w, int h, const char* name, long mask) const {
        XSetWindowAttributes a;
        a.override_redirect = True;
        a.event_mask = mask;
        a.background_pixel = color("panel_bg", "#1b1d1e");
        Window win = XCreateWindow(d, root, x, y, w, h, 0, CopyFromParent, InputOutput,
                                   CopyFromParent, CWOverrideRedirect | CWEventMask | CWBackPixel, &a);
        setClass(win, name);
        return win;
    }
};

// Wait up to ms for an X event.
inline void waitX(Display* d, int ms) {
    if (XPending(d)) return;
    fd_set s;
    FD_ZERO(&s);
    int fd = ConnectionNumber(d);
    FD_SET(fd, &s);
    timeval t = {ms / 1000, (ms % 1000) * 1000};
    select(fd + 1, &s, nullptr, nullptr, &t);
}
