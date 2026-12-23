// Desktop cube (software rendered) and wallpaper.
#pragma once
#include "common.h"
#include <Imlib2.h>
#include <cmath>
#include <cstdint>
#include <chrono>

constexpr int DESKS = 4;

inline void setWallpaper(const Gfx& g) {
    Display* d = g.d;
    int sw = DisplayWidth(d, g.scr), sh = DisplayHeight(d, g.scr);
    XSetWindowBackground(d, g.root, g.color("desktop_bg", "#101112"));
    string file = g.str("wallpaper", "");
    if (!file.empty() && file[0] == '~') file = home() + file.substr(1);
    Imlib_Image im = file.empty() ? nullptr : imlib_load_image_immediately_without_cache(file.c_str());
    if (im) {
        imlib_context_set_display(d);
        imlib_context_set_visual(DefaultVisual(d, g.scr));
        imlib_context_set_colormap(DefaultColormap(d, g.scr));
        imlib_context_set_image(im);
        int iw = imlib_image_get_width(), ih = imlib_image_get_height();
        Pixmap p = XCreatePixmap(d, g.root, sw, sh, DefaultDepth(d, g.scr));
        g.rect(p, 0, 0, sw, sh, g.color("desktop_bg", "#101112"));
        imlib_context_set_drawable(p);
        if (g.str("wallpaper_mode", "stretch") == "repeat") {
            for (int y = 0; y < sh; y += ih)
                for (int x = 0; x < sw; x += iw) imlib_render_image_on_drawable(x, y);
        } else imlib_render_image_on_drawable_at_size(0, 0, sw, sh);
        XSetWindowBackgroundPixmap(d, g.root, p);
        XFreePixmap(d, p);
        imlib_free_image();
    }
    XClearWindow(d, g.root);
}

struct V3 { double x, y, z; };
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

struct Cube {
    const Gfx& g;
    int sw, sh;
    XImage** faces;  // One snapshot per desktop; null means never seen.
    XImage* out = nullptr;
    Pixmap back = None;
    Window win = None;
    uint32_t empty = 0x202325;

    Cube(const Gfx& gfx, XImage** f) : g(gfx), faces(f) {
        sw = DisplayWidth(g.d, g.scr);
        sh = DisplayHeight(g.d, g.scr);
    }
    uint32_t rgb(const char* key, const char* def) const {
        XColor c;
        Colormap cm = DefaultColormap(g.d, g.scr);
        if (!XParseColor(g.d, cm, g.str(key, def).c_str(), &c)) XParseColor(g.d, cm, def, &c);
        return (c.red >> 8) << 16 | (c.green >> 8) << 8 | (c.blue >> 8);
    }
    static uint32_t shade(uint32_t c, int k) {  // k is 0..256
        return (((c & 0xff00ff) * k >> 8) & 0xff00ff) | (((c & 0x00ff00) * k >> 8) & 0x00ff00);
    }
    // Draw the parallelogram P0 + u*U + v*V (0<=u,v<1) in camera space.
    void quad(V3 p0, V3 U, V3 V, const XImage* tex, uint32_t solid, int light, double f) {
        V3 n = cross(V, U);
        if (dot(n, p0) >= 0) return;  // facing away
        double minx = sw, maxx = 0, miny = sh, maxy = 0;
        for (int i = 0; i < 4; i++) {
            double a = i & 1, b = i >> 1;
            V3 p = {p0.x + a * U.x + b * V.x, p0.y + a * U.y + b * V.y, p0.z + a * U.z + b * V.z};
            if (p.z < 1) return;
            double x = sw / 2.0 + f * p.x / p.z, y = sh / 2.0 + f * p.y / p.z;
            minx = std::min(minx, x); maxx = std::max(maxx, x);
            miny = std::min(miny, y); maxy = std::max(maxy, y);
        }
        int x0 = std::max(0, (int)minx), x1 = std::min(sw, (int)maxx + 2);
        int y0 = std::max(0, (int)miny), y1 = std::min(sh, (int)maxy + 2);
        V3 nu = cross(V, p0), nv = cross(p0, U), den = cross(U, V);
        for (int y = y0; y < y1; y++) {
            uint32_t* dst = (uint32_t*)(out->data + y * out->bytes_per_line);
            V3 r = {(x0 + 0.5 - sw / 2.0) / f, (y + 0.5 - sh / 2.0) / f, 1};
            double a = dot(r, nu), b = dot(r, nv), c = dot(r, den);
            for (int x = x0; x < x1; x++, a += nu.x / f, b += nv.x / f, c += den.x / f) {
                double u = a / c, v = b / c;
                if (u < 0 || v < 0 || u >= 1 || v >= 1) continue;
                uint32_t px = solid;
                if (tex) px = *(const uint32_t*)(tex->data + (int)(v * sh) * tex->bytes_per_line +
                                                 (int)(u * sw) * 4);
                dst[x] = light >= 256 ? px : shade(px, light);
            }
        }
    }
    // yaw is in desktops (0..4, wraps); zoom 0 = flat screen, 1 = cube.
    void frame(double yaw, double zoom) {
        uint32_t top = rgb("cube_bg_top", "#05070d"), bot = rgb("cube_bg_bottom", "#4a2a12");
        for (int y = 0; y < sh; y++) {
            int k = y * 256 / sh;
            uint32_t c = shade(top, 256 - k) + shade(bot, k);
            uint32_t* row = (uint32_t*)(out->data + y * out->bytes_per_line);
            std::fill(row, row + sw, c);
        }
        const double pi = acos(-1.0);
        double a = sw / 2.0, h = sh / 2.0, f = 1.6 * sw;
        double dist = a + f * (1 + 0.95 * zoom), pitch = 0.32 * zoom;
        auto rot = [&](V3 p, double al, bool move) {
            V3 q = {p.x * cos(al) - p.z * sin(al), p.y, p.x * sin(al) + p.z * cos(al)};
            V3 r = {q.x, q.y * cos(pitch) - q.z * sin(pitch), q.y * sin(pitch) + q.z * cos(pitch)};
            if (move) r.z += dist;
            return r;
        };
        double base = -yaw * pi / 2;
        uint32_t cap = rgb("cube_cap", "#2b2e30");
        quad(rot({-a, -h, a}, base, true), rot({2 * a, 0, 0}, base, false), rot({0, 0, -2 * a}, base, false),
             nullptr, cap, 256, f);
        for (int k = 0; k < DESKS; k++) {
            double al = k * pi / 2 + base;
            int light = 256 - (int)(zoom * 150 * std::min(1.0, fabs(sin(al))));
            quad(rot({-a, -h, -a}, al, true), rot({2 * a, 0, 0}, al, false), rot({0, 2 * h, 0}, al, false),
                 faces[k], empty, light, f);
        }
        XPutImage(g.d, win, DefaultGC(g.d, g.scr), out, 0, 0, 0, 0, sw, sh);
        if (zoom > 0.6) {
            int k = ((int)std::lround(yaw) % DESKS + DESKS) % DESKS;
            string s = "Desktop " + std::to_string(k + 1) + "   (Tab/arrows or drag to spin, Enter or click to open)";
            g.text(win, (sw - g.textW(s)) / 2, sh - 28, s, "cube_text", "#ffffff");
        }
        XSync(g.d, False);
    }
    void animate(double y0, double y1, double z0, double z1, int ms) {
        auto t0 = std::chrono::steady_clock::now();
        while (true) {
            double t = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / ms;
            t = std::min(1.0, t);
            double e = t * t * (3 - 2 * t);
            frame(y0 + (y1 - y0) * e, z0 + (z1 - z0) * e);
            if (t >= 1) break;
            usleep(8000);
        }
    }
    // Returns the chosen desktop. The cube window stays up until close().
    int run(int cur, int step) {
        XSetWindowAttributes at;
        at.override_redirect = True;
        at.background_pixmap = None;
        win = XCreateWindow(g.d, g.root, 0, 0, sw, sh, 0, CopyFromParent, InputOutput, CopyFromParent,
                            CWOverrideRedirect | CWBackPixmap, &at);
        out = XCreateImage(g.d, DefaultVisual(g.d, g.scr), DefaultDepth(g.d, g.scr), ZPixmap, 0,
                           (char*)malloc((size_t)sw * sh * 4), sw, sh, 32, 0);
        XMapRaised(g.d, win);
        XGrabKeyboard(g.d, win, False, GrabModeAsync, GrabModeAsync, CurrentTime);
        XGrabPointer(g.d, win, False, ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
                     GrabModeAsync, GrabModeAsync, None, None, CurrentTime);
        double yaw = cur + step;
        animate(cur, cur, 0, 1, 280);
        if (step) animate(cur, yaw, 1, 1, 320);
        bool down = false, dragged = false;
        int sx = 0;
        double from = yaw;
        while (true) {
            XEvent e;
            XMaskEvent(g.d, KeyPressMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask, &e);
            if (e.type == KeyPress) {
                KeySym k = XLookupKeysym(&e.xkey, 0);
                int dir = 0;
                if (k == XK_Right || (k == XK_Tab && !(e.xkey.state & ShiftMask))) dir = 1;
                else if (k == XK_Left || k == XK_Tab) dir = -1;
                if (dir) { double to = std::lround(yaw) + dir; animate(yaw, to, 1, 1, 300); yaw = to; }
                else if (k == XK_Return || k == XK_space) break;
                else if (k == XK_Escape) { animate(yaw, cur, 1, 1, 250); yaw = cur; break; }
            } else if (e.type == ButtonPress && e.xbutton.button == 1) {
                down = true; dragged = false; sx = e.xbutton.x_root; from = yaw;
            } else if (e.type == MotionNotify && down) {
                while (XCheckTypedEvent(g.d, MotionNotify, &e)) {}
                if (abs(e.xmotion.x_root - sx) > 6) dragged = true;
                yaw = from - (e.xmotion.x_root - sx) * 3.0 / sw;
                if (dragged) frame(yaw, 1);
            } else if (e.type == ButtonRelease && down) {
                down = false;
                if (!dragged) break;
                double to = std::lround(yaw);
                animate(yaw, to, 1, 1, 180);
                yaw = to;
            }
        }
        double to = std::lround(yaw);
        animate(yaw, to, 1, 0, 300);
        return (((int)to % DESKS) + DESKS) % DESKS;
    }
    void close() {
        XUngrabPointer(g.d, CurrentTime);
        XUngrabKeyboard(g.d, CurrentTime);
        XDestroyWindow(g.d, win);
        XDestroyImage(out);
    }
};
