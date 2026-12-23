// cbfm: the cbdesk file manager.
#include "common.h"
#include <filesystem>
#include <X11/Xlocale.h>
namespace fs = std::filesystem;

static Gfx g;
static Window win;
static int W = 700, H = 460;
struct Entry { string name; bool dir; uintmax_t size; };
static vector<Entry> list;
static fs::path cwd;
static int sel = -1, scrollPos = 0;
static bool hidden = false, cutting = false;
static fs::path clip;
static string status;
// Text prompt (new folder, new file, rename, delete confirmation).
static string prompt, input, mode;
// Context menu.
static bool menuOpen = false;
static int mx, my;
static const vector<string> actions = {"Open", "Edit", "Copy", "Cut", "Paste", "Rename", "Delete",
                                       "New folder", "New file", "Terminal here",
                                       "Wallpaper: stretch", "Wallpaper: repeat"};
static const vector<string> tools = {"Up", "Home", "Hidden", "New folder", "New file", "Terminal here"};

static void load() {
    list.clear();
    std::error_code ec;
    for (auto it = fs::directory_iterator(cwd, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::directory_iterator(); it.increment(ec)) {
        string n = it->path().filename().string();
        if (!hidden && !n.empty() && n[0] == '.') continue;
        std::error_code e2;
        bool dir = it->is_directory(e2);
        uintmax_t sz = dir ? 0 : it->file_size(e2);
        list.push_back({n, dir, e2 ? 0 : sz});
    }
    if (ec) status = ec.message();
    std::sort(list.begin(), list.end(), [](const Entry& a, const Entry& b) {
        return a.dir != b.dir ? a.dir : a.name < b.name;
    });
    sel = -1;
}
static void go(const fs::path& p) {
    std::error_code ec;
    if (!fs::is_directory(p, ec)) return;
    cwd = p;
    scrollPos = 0;
    status.clear();
    load();
}
static int rowH() { return g.font->height + 6; }
static int visible() { return std::max(1, (H - 58) / rowH()); }
static void paint() {
    Pixmap b = XCreatePixmap(g.d, win, W, H, DefaultDepth(g.d, g.scr));
    g.rect(b, 0, 0, W, H, g.color("fm_bg", "#17191a"));
    g.rect(b, 0, 0, W, 30, g.color("panel_bg", "#1b1d1e"));
    int x = 6;
    for (auto& t : tools) {
        int w = g.textW(t) + 16;
        g.rect(b, x, 4, w, 22, g.color(t == "Hidden" && hidden ? "menu_hi_bg" : "button_bg", "#2c2f30"));
        g.text(b, x + 8, 7, t, "panel_fg", "#d0d0d0");
        x += w + 6;
    }
    int rh = rowH();
    for (int i = 0; i < visible() && i + scrollPos < (int)list.size(); i++) {
        Entry& e = list[i + scrollPos];
        int y = 34 + i * rh;
        bool on = i + scrollPos == sel;
        if (on) g.rect(b, 4, y, W - 8, rh, g.color("menu_hi_bg", "#d7671d"));
        g.text(b, 12, y + 3, e.dir ? e.name + "/" : e.name, on ? "menu_hi_fg" : e.dir ? "fm_dir" : "fm_fg",
               e.dir ? "#f0a060" : "#d0d0d0", nullptr, W - 130);
        if (!e.dir) {
            double s = e.size;
            const char* u[] = {"B", "K", "M", "G", "T"};
            int k = 0;
            while (s >= 1024 && k < 4) { s /= 1024; k++; }
            char t[24];
            snprintf(t, sizeof t, k ? "%.1f %s" : "%.0f %s", s, u[k]);
            g.text(b, W - 14 - g.textW(t), y + 3, t, on ? "menu_hi_fg" : "conky_label", "#8f9294");
        }
    }
    g.rect(b, 0, H - 24, W, 24, g.color("panel_bg", "#1b1d1e"));
    string bottom = !prompt.empty() ? prompt + " " + input + "_" : cwd.string() + (status.empty() ? "" : "  |  " + status);
    g.text(b, 8, H - 20, bottom, "panel_fg", "#d0d0d0", nullptr, W - 16);
    if (menuOpen) {
        int mw = 150, mh = actions.size() * rh + 8;
        g.rect(b, mx - 1, my - 1, mw + 2, mh + 2, g.color("border_active", "#d7671d"));
        g.rect(b, mx, my, mw, mh, g.color("menu_bg", "#1b1d1e"));
        for (size_t i = 0; i < actions.size(); i++) g.text(b, mx + 10, my + 7 + i * rh, actions[i], "menu_fg", "#d0d0d0");
    }
    XCopyArea(g.d, b, win, DefaultGC(g.d, g.scr), 0, 0, W, H, 0, 0);
    XFreePixmap(g.d, b);
}
static fs::path selPath() { return sel >= 0 && sel < (int)list.size() ? cwd / list[sel].name : fs::path(); }
static void openSel(bool edit) {
    fs::path p = selPath();
    if (p.empty()) return;
    if (list[sel].dir) { go(p); return; }
    string ext = p.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
    static const string text = " .txt .md .cpp .h .c .py .sh .conf .xml .json .html .css .js .desktop .log ";
    string q = shq(p.string());
    if (edit || ext.empty() || text.find(" " + ext + " ") != string::npos) {
        if (!edit && access(p.c_str(), X_OK) == 0 && ext.empty()) spawn("cd " + shq(cwd.string()) + " && " + q);
        else spawn(g.str("editor", "mousepad") + " " + q);
    } else if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".gif" || ext == ".bmp")
        spawn(g.str("image_viewer", "feh --scale-down") + " " + q);
    else spawn("xdg-open " + q);
}
// Returns a name that does not exist yet, so nothing is ever overwritten.
static fs::path freeName(fs::path p) {
    std::error_code ec;
    fs::path base = p;
    for (int i = 1; fs::exists(fs::symlink_status(p, ec)); i++)
        p = base.parent_path() / (base.stem().string() + " (" + std::to_string(i) + ")" + base.extension().string());
    return p;
}
static void ask(const string& m, const string& p, const string& init) { mode = m; prompt = p; input = init; }
static void act(const string& a) {
    std::error_code ec;
    status.clear();
    if (a == "Up") go(cwd.parent_path());
    else if (a == "Home") go(home());
    else if (a == "Hidden") { hidden = !hidden; load(); }
    else if (a == "Open") openSel(false);
    else if (a == "Edit") openSel(true);
    else if (a == "New folder") ask("mkdir", "New folder name:", "");
    else if (a == "New file") ask("touch", "New file name:", "");
    else if (a == "Terminal here") spawn("cd " + shq(cwd.string()) + " && " + g.str("terminal", "xterm"));
    else if (a == "Paste") {
        if (clip.empty()) return;
        string rel = fs::weakly_canonical(cwd, ec).lexically_relative(fs::weakly_canonical(clip, ec)).string();
        if (fs::is_directory(clip, ec) && rel.rfind("..", 0) != 0) { status = "cannot paste a folder into itself"; return; }
        fs::path to = freeName(cwd / clip.filename());
        if (cutting) {
            fs::rename(clip, to, ec);
            if (ec) status = "move failed: " + ec.message(); else clip.clear();
        } else {
            fs::copy(clip, to, fs::copy_options::recursive | fs::copy_options::copy_symlinks, ec);
            if (ec) status = "copy failed: " + ec.message();
        }
        string s = status; load(); status = s;
    } else if (a.rfind("Wallpaper: ", 0) == 0) {
        fs::path p = selPath();
        if (p.empty() || !fs::is_regular_file(p, ec)) { status = "right-click a picture first"; return; }
        saveConf("wallpaper", fs::absolute(p).string());
        saveConf("wallpaper_mode", a.substr(11));
        XEvent e = {};
        e.type = ClientMessage;
        e.xclient.window = g.root;
        e.xclient.message_type = XInternAtom(g.d, "_CB_WALLPAPER", False);
        e.xclient.format = 32;
        XSendEvent(g.d, g.root, False, SubstructureRedirectMask | SubstructureNotifyMask, &e);
        status = "wallpaper set";
    } else if (!selPath().empty()) {
        if (a == "Copy" || a == "Cut") { clip = selPath(); cutting = a == "Cut"; status = a + ": " + list[sel].name; }
        else if (a == "Rename") ask("rename", "Rename to:", list[sel].name);
        else if (a == "Delete") ask("delete", "Move '" + list[sel].name + "' to trash? type y:", "");
    }
}
static void finishPrompt() {
    std::error_code ec;
    fs::path s = selPath();
    bool badName = input.empty() || input.find('/') != string::npos || input == "." || input == "..";
    if (mode == "delete") {
        if (input == "y" && !s.empty()) {
            fs::path base = fs::path(home()) / ".local/share/Trash";
            fs::create_directories(base / "files", ec);
            fs::create_directories(base / "info", ec);
            fs::path to = freeName(base / "files" / s.filename());
            fs::rename(s, to, ec);
            if (ec) status = "not deleted: " + ec.message();
            else std::ofstream(base / "info" / (to.filename().string() + ".trashinfo"))
                     << "[Trash Info]\nPath=" << s.string() << "\n";
        }
    } else if (badName) status = "invalid name";
    else if (fs::exists(cwd / input, ec)) status = "that name already exists";
    else if (mode == "mkdir") fs::create_directory(cwd / input, ec);
    else if (mode == "touch") std::ofstream(cwd / input);
    else if (mode == "rename" && !s.empty()) fs::rename(s, cwd / input, ec);
    if (ec && status.empty()) status = ec.message();
    prompt.clear();
    string keep = status; load(); status = keep;
}

int main(int argc, char** argv) {
    setlocale(LC_ALL, "");
    if (!g.open()) return 1;
    cwd = home();
    if (argc > 1) { std::error_code ec; fs::path p = fs::absolute(argv[1], ec); if (fs::is_directory(p, ec)) cwd = p; }
    win = XCreateSimpleWindow(g.d, g.root, 0, 0, W, H, 0, 0, g.color("fm_bg", "#17191a"));
    g.setClass(win, "cbfm");
    XStoreName(g.d, win, "Files");
    Atom del = XInternAtom(g.d, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(g.d, win, &del, 1);
    XSelectInput(g.d, win, ExposureMask | ButtonPressMask | KeyPressMask | StructureNotifyMask);
    XMapWindow(g.d, win);
    load();
    Time lastClick = 0;
    int lastSel = -1;
    XEvent e;
    while (true) {
        XNextEvent(g.d, &e);
        if (e.type == ClientMessage && (Atom)e.xclient.data.l[0] == del) break;
        if (e.type == ConfigureNotify) { W = e.xconfigure.width; H = e.xconfigure.height; }
        else if (e.type == ButtonPress) {
            auto& b = e.xbutton;
            int rh = rowH();
            if (b.button == 4 || b.button == 5) {
                scrollPos += b.button == 4 ? -3 : 3;
                scrollPos = std::max(0, std::min(scrollPos, (int)list.size() - visible()));
            } else if (menuOpen) {
                menuOpen = false;
                int i = (b.y - my - 4) / rh;
                if (b.x >= mx && b.x < mx + 150 && b.y >= my + 4 && i < (int)actions.size()) act(actions[i]);
            } else if (!prompt.empty()) {
                if (b.button == 3) prompt.clear();
            } else if (b.y < 30) {
                int x = 6;
                for (auto& t : tools) {
                    int w = g.textW(t) + 16;
                    if (b.x >= x && b.x < x + w) { act(t); break; }
                    x += w + 6;
                }
            } else {
                int i = b.y >= 34 && b.y < H - 24 ? (b.y - 34) / rh + scrollPos : -1;
                sel = i >= 0 && i < (int)list.size() ? i : -1;
                if (b.button == 3) {
                    menuOpen = true;
                    mx = std::max(0, std::min(b.x, W - 152));
                    my = std::max(0, std::min(b.y, H - (int)actions.size() * rh - 10));
                } else if (sel >= 0 && sel == lastSel && b.time - lastClick < 400) openSel(false);
                lastSel = sel;
                lastClick = b.time;
            }
        } else if (e.type == KeyPress) {
            char buf[16] = {0};
            KeySym k;
            int n = XLookupString(&e.xkey, buf, sizeof buf - 1, &k, nullptr);
            if (!prompt.empty()) {
                if (k == XK_Escape) prompt.clear();
                else if (k == XK_Return) finishPrompt();
                else if (k == XK_BackSpace) { if (!input.empty()) input.pop_back(); }
                else if (n == 1 && (unsigned char)buf[0] >= 32 && (unsigned char)buf[0] < 127) input += buf[0];
            } else if (k == XK_Up || k == XK_Down) {
                if (!list.empty()) {
                    sel = std::max(0, std::min((int)list.size() - 1, sel + (k == XK_Up ? -1 : 1)));
                    if (sel < scrollPos) scrollPos = sel;
                    if (sel >= scrollPos + visible()) scrollPos = sel - visible() + 1;
                }
            } else if (k == XK_Return) openSel(false);
            else if (k == XK_BackSpace) act("Up");
            else if (k == XK_Delete) act("Delete");
            else if (k == XK_F2) act("Rename");
            else if (k == XK_F5) load();
            else if (k == XK_Escape) menuOpen = false;
        }
        paint();
    }
    XCloseDisplay(g.d);
    return 0;
}
