// cbconky: desktop system monitor. All figures are read straight from the kernel.
#include "common.h"
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <dirent.h>
#include <chrono>

struct Cpu { unsigned long long total = 0, idle = 0; };
static vector<Cpu> readCpu() {
    std::ifstream f("/proc/stat");
    vector<Cpu> v;
    string l;
    while (std::getline(f, l) && l.rfind("cpu", 0) == 0) {
        std::stringstream s(l);
        string n;
        unsigned long long x[8] = {0};
        s >> n;
        for (auto& k : x) s >> k;
        Cpu c;
        for (auto k : x) c.total += k;  // guest time is already inside user/nice
        c.idle = x[3] + x[4];
        v.push_back(c);
    }
    return v;
}
static double pct(const Cpu& a, const Cpu& b) {
    if (b.total <= a.total) return 0;
    double dt = b.total - a.total, di = b.idle > a.idle ? b.idle - a.idle : 0;
    return std::max(0.0, std::min(100.0, 100.0 * (dt - di) / dt));
}
static std::map<string, double> meminfo() {
    std::ifstream f("/proc/meminfo");
    std::map<string, double> m;
    string k, rest;
    double v;
    while (f >> k >> v) { std::getline(f, rest); m[k.substr(0, k.size() - 1)] = v * 1024; }
    return m;
}
static void netBytes(double& rx, double& tx) {
    std::ifstream f("/proc/net/dev");
    string l;
    rx = tx = 0;
    while (std::getline(f, l)) {
        size_t c = l.find(':');
        if (c == string::npos || trim(l.substr(0, c)) == "lo") continue;
        std::stringstream s(l.substr(c + 1));
        double x[9] = {0};
        for (auto& k : x) s >> k;
        rx += x[0];
        tx += x[8];
    }
}
static string bytes(double b) {
    const char* u[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    int i = 0;
    while (b >= 1024 && i < 4) { b /= 1024; i++; }
    char s[32];
    snprintf(s, sizeof s, i ? "%.1f %s" : "%.0f %s", b, u[i]);
    return s;
}
struct Proc { string name; unsigned long long ticks; double cpu, rss; };
static std::map<int, Proc> readProcs() {
    std::map<int, Proc> m;
    DIR* d = opendir("/proc");
    if (!d) return m;
    long page = sysconf(_SC_PAGESIZE);
    while (dirent* e = readdir(d)) {
        int pid = atoi(e->d_name);
        if (pid <= 0) continue;
        std::ifstream f(string("/proc/") + e->d_name + "/stat");
        string l;
        if (!std::getline(f, l)) continue;
        size_t a = l.find('('), b = l.rfind(')');
        if (a == string::npos || b == string::npos) continue;
        std::stringstream s(l.substr(b + 2));
        vector<string> x;
        string t;
        while (s >> t) x.push_back(t);
        if (x.size() < 22) continue;
        m[pid] = {l.substr(a + 1, b - a - 1), std::stoull(x[11]) + std::stoull(x[12]), 0,
                  std::stod(x[21]) * page};
    }
    closedir(d);
    return m;
}

int main() {
    Gfx g;
    if (!g.open()) return 1;
    int sw = DisplayWidth(g.d, g.scr), sh = DisplayHeight(g.d, g.scr);
    int W = 300, H = std::min(620, sh - 60);
    Window win = g.panel(sw - W - 16, 16, W, H, "cbconky", ExposureMask);
    Pixmap buf = XCreatePixmap(g.d, win, W, H, DefaultDepth(g.d, g.scr));
    XMapWindow(g.d, win);
    XLowerWindow(g.d, win);
    utsname un;
    uname(&un);
    auto cpu = readCpu();
    auto procs = readProcs();
    double rx, tx;
    netBytes(rx, tx);
    auto last = std::chrono::steady_clock::now();
    int wait = 500;
    while (true) {
        auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(wait);
        while (std::chrono::steady_clock::now() < until) {
            waitX(g.d, 200);
            XEvent e;
            while (XPending(g.d)) {
                XNextEvent(g.d, &e);
                if (e.type == Expose) XCopyArea(g.d, buf, win, DefaultGC(g.d, g.scr), 0, 0, W, H, 0, 0);
            }
        }
        wait = 2000;
        g.reload();
        auto now = std::chrono::steady_clock::now();
        double secs = std::chrono::duration<double>(now - last).count();
        last = now;
        auto c2 = readCpu();
        auto p2 = readProcs();
        double rx2, tx2;
        netBytes(rx2, tx2);
        double allTicks = c2.empty() || cpu.empty() ? 0 : double(c2[0].total - cpu[0].total);

        g.rect(buf, 0, 0, W, H, g.color("conky_bg", "#17191a"));
        int y = 10, lh = g.font->height + 3;
        auto head = [&](const string& s) {
            y += 6;
            g.text(buf, 12, y, s, "conky_head", "#d7671d");
            g.rect(buf, 20 + g.textW(s), y + lh / 2 - 1, W - 32 - g.textW(s), 1, g.color("menu_line", "#4a4d4e"));
            y += lh;
        };
        auto row = [&](const string& k, const string& v) {
            g.text(buf, 12, y, k, "conky_label", "#8f9294");
            g.text(buf, W - 12 - g.textW(v), y, v, "conky_fg", "#e0e0e0");
            y += lh;
        };
        auto bar = [&](double p) {
            g.rect(buf, 12, y, W - 24, 6, g.color("button_bg", "#2c2f30"));
            g.rect(buf, 12, y, int((W - 24) * p / 100), 6, g.color("conky_bar", "#d7671d"));
            y += 11;
        };
        auto per = [](double p) { char s[16]; snprintf(s, sizeof s, "%.0f%%", p); return string(s); };

        g.text(buf, 12, y, un.nodename, "conky_fg", "#e0e0e0", g.big);
        y += g.big->height + 2;
        row("Kernel", string(un.release).substr(0, 24));
        double up = 0;
        std::ifstream("/proc/uptime") >> up;
        char s[96];
        snprintf(s, sizeof s, "%dd %02dh %02dm", int(up / 86400), int(up / 3600) % 24, int(up / 60) % 60);
        row("Uptime", s);

        head("CPU");
        double total = cpu.empty() || c2.empty() ? 0 : pct(cpu[0], c2[0]);
        row("Total", per(total));
        bar(total);
        for (size_t i = 1; i < c2.size() && i < cpu.size() && i <= 8; i++) {
            double p = pct(cpu[i], c2[i]);
            int col = (i - 1) % 2, x = 12 + col * (W / 2 - 8);
            g.text(buf, x, y, "c" + std::to_string(i - 1) + " " + per(p), "conky_label", "#8f9294");
            g.rect(buf, x + 66, y + lh / 2 - 3, 60, 5, g.color("button_bg", "#2c2f30"));
            g.rect(buf, x + 66, y + lh / 2 - 3, int(60 * p / 100), 5, g.color("conky_bar", "#d7671d"));
            if (col == 1 || i == c2.size() - 1 || i == 8) y += lh;
        }
        double l1 = 0, l5 = 0, l15 = 0;
        std::ifstream("/proc/loadavg") >> l1 >> l5 >> l15;
        snprintf(s, sizeof s, "%.2f %.2f %.2f", l1, l5, l15);
        row("Load", s);

        head("MEMORY");
        auto m = meminfo();
        double used = m["MemTotal"] - m["MemAvailable"];
        double mp = m["MemTotal"] ? 100 * used / m["MemTotal"] : 0;
        row("RAM " + per(mp), bytes(used) + " / " + bytes(m["MemTotal"]));
        bar(mp);
        double su = m["SwapTotal"] - m["SwapFree"];
        row("Swap", bytes(su) + " / " + bytes(m["SwapTotal"]));

        head("DISK");
        for (string path : {string("/"), home()}) {
            struct statvfs v;
            if (statvfs(path.c_str(), &v)) continue;
            double tot = double(v.f_blocks) * v.f_frsize;
            double use = double(v.f_blocks - v.f_bfree) * v.f_frsize;
            double avail = double(v.f_bavail) * v.f_frsize;
            double p = use + avail > 0 ? 100 * use / (use + avail) : 0;  // same as df
            row(path == "/" ? "/  " + per(p) : "~  " + per(p), bytes(use) + " / " + bytes(tot));
            bar(p);
            row("  free", bytes(avail));
        }

        head("NETWORK");
        row("Down", bytes(std::max(0.0, rx2 - rx) / secs) + "/s");
        row("Up", bytes(std::max(0.0, tx2 - tx) / secs) + "/s");

        head("PROCESSES (" + std::to_string(p2.size()) + ")");
        vector<Proc> top;
        for (auto& kv : p2) {
            Proc p = kv.second;
            auto old = procs.find(kv.first);
            if (old != procs.end() && allTicks > 0 && p.ticks >= old->second.ticks)
                p.cpu = 100.0 * (p.ticks - old->second.ticks) / allTicks;
            top.push_back(p);
        }
        std::sort(top.begin(), top.end(), [](const Proc& a, const Proc& b) {
            return a.cpu != b.cpu ? a.cpu > b.cpu : a.rss > b.rss;
        });
        for (size_t i = 0; i < top.size() && i < 5; i++) {
            snprintf(s, sizeof s, "%4.1f%% %10s", top[i].cpu, bytes(top[i].rss).c_str());
            row(top[i].name.substr(0, 16), s);
        }
        cpu = c2; procs = p2; rx = rx2; tx = tx2;
        XCopyArea(g.d, buf, win, DefaultGC(g.d, g.scr), 0, 0, W, H, 0, 0);
        XFlush(g.d);
    }
}
