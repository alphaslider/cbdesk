// Right-click menu: parsed from menu.xml, categories filled from .desktop files.
#pragma once
#include "common.h"
#include <dirent.h>
#include <set>

struct MenuItem {
    string label, exec, action;
    bool sep = false, sub = false;
    vector<MenuItem> kids;
};

inline string unxml(string s) {
    const char* from[] = {"&lt;", "&gt;", "&quot;", "&apos;", "&amp;"};
    const char* to[] = {"<", ">", "\"", "'", "&"};
    for (int i = 0; i < 5; i++)
        for (size_t p = 0; (p = s.find(from[i], p)) != string::npos; p++)
            s.replace(p, string(from[i]).size(), to[i]);
    return s;
}
inline std::map<string, string> attrs(const string& t) {
    std::map<string, string> m;
    size_t p = 0;
    while ((p = t.find('=', p)) != string::npos) {
        size_t k = t.find_last_of(" \t\n", p);
        size_t q = p + 1;
        if (k == string::npos || q >= t.size() || (t[q] != '"' && t[q] != '\'')) { p++; continue; }
        size_t e = t.find(t[q], q + 1);
        if (e == string::npos) break;
        m[t.substr(k + 1, p - k - 1)] = unxml(t.substr(q + 1, e - q - 1));
        p = e + 1;
    }
    return m;
}

struct App { string name, exec; std::set<string> cats; };

inline vector<App> scanApps(const string& term) {
    vector<App> out;
    std::set<string> seen;
    for (string dir : {home() + "/.local/share/applications", string("/usr/local/share/applications"),
                       string("/usr/share/applications")}) {
        DIR* d = opendir(dir.c_str());
        if (!d) continue;
        while (dirent* e = readdir(d)) {
            string fn = e->d_name;
            if (fn.size() < 9 || fn.substr(fn.size() - 8) != ".desktop" || !seen.insert(fn).second) continue;
            if (fn == "cbdesk.desktop") continue;
            std::ifstream f(dir + "/" + fn);
            string l, cats, path;
            App a;
            bool main = false, hide = false, inTerm = false;
            while (std::getline(f, l)) {
                if (!l.empty() && l[0] == '[') { main = l.rfind("[Desktop Entry]", 0) == 0; continue; }
                if (!main) continue;
                if (l.rfind("Name=", 0) == 0) a.name = trim(l.substr(5));
                else if (l.rfind("Exec=", 0) == 0) a.exec = trim(l.substr(5));
                else if (l.rfind("Categories=", 0) == 0) cats = l.substr(11);
                else if (l == "NoDisplay=true" || l == "Hidden=true") hide = true;
                else if (l == "Terminal=true") inTerm = true;
                else if (l.rfind("Path=", 0) == 0) path = trim(l.substr(5));
            }
            if (hide || a.name.empty() || a.exec.empty()) continue;
            // Strip field codes such as %F and %U.
            for (size_t p; (p = a.exec.find('%')) != string::npos;) a.exec.erase(p, 2);
            if (inTerm) a.exec = term + " -e " + a.exec;
            if (!path.empty()) a.exec = "cd " + shq(path) + " && " + a.exec;
            std::stringstream ss(cats);
            string c;
            while (std::getline(ss, c, ';')) a.cats.insert(c);
            out.push_back(a);
        }
        closedir(d);
    }
    std::sort(out.begin(), out.end(), [](const App& a, const App& b) { return a.name < b.name; });
    return out;
}

// Each app is listed in the first category (in menu order) that matches it.
inline void fillApps(vector<MenuItem>& items, const vector<App>& apps, const string& want,
                     std::set<string>& used) {
    for (auto& a : apps) {
        if (used.count(a.name)) continue;
        bool hit = want == "Other";
        std::stringstream ss(want);
        string c;
        while (std::getline(ss, c, ',')) if (a.cats.count(c)) hit = true;
        if (!hit) continue;
        MenuItem m;
        m.label = a.name;
        m.exec = a.exec;
        items.push_back(m);
        used.insert(a.name);
    }
}

inline vector<MenuItem> loadMenu(const string& term) {
    std::ifstream f(cfgDir() + "/menu.xml");
    std::stringstream ss;
    ss << f.rdbuf();
    string x = ss.str();
    for (size_t p; (p = x.find("<!--")) != string::npos;) {
        size_t e = x.find("-->", p);
        x.erase(p, e == string::npos ? string::npos : e + 3 - p);
    }
    vector<App> apps = scanApps(term);
    std::set<string> used;
    MenuItem top;
    vector<MenuItem*> stack = {&top};
    size_t p = 0;
    while ((p = x.find('<', p)) != string::npos) {
        // Find the closing '>' while skipping quoted attribute values.
        size_t e = p + 1;
        char q = 0;
        for (; e < x.size(); e++) {
            if (q) { if (x[e] == q) q = 0; }
            else if (x[e] == '"' || x[e] == '\'') q = x[e];
            else if (x[e] == '>') break;
        }
        if (e >= x.size()) break;
        string t = x.substr(p + 1, e - p - 1);
        p = e + 1;
        if (t.empty() || t[0] == '?') continue;
        if (t == "/menu") { if (stack.size() > 1) stack.pop_back(); continue; }
        string tag = t.substr(0, t.find_first_of(" \t\n/"));
        auto a = attrs(t);
        MenuItem m;
        m.label = a["label"];
        if (tag == "menu" && !m.label.empty()) {
            m.sub = true;
            stack.back()->kids.push_back(m);
            if (t.back() != '/') stack.push_back(&stack.back()->kids.back());
        } else if (tag == "item") {
            m.exec = a["exec"];
            m.action = a["action"];
            stack.back()->kids.push_back(m);
        } else if (tag == "separator") {
            m.sep = true;
            stack.back()->kids.push_back(m);
        } else if (tag == "apps") {
            fillApps(stack.back()->kids, apps, a["category"], used);
        }
    }
    if (top.kids.empty()) {  // Broken or missing file: keep a way out.
        MenuItem t1, t2;
        t1.label = "Terminal"; t1.exec = term;
        t2.label = "Exit desktop"; t2.action = "exit";
        top.kids = {t1, t2};
    }
    return top.kids;
}
