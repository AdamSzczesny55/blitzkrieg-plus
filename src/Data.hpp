#pragma once
#include <Geode/Geode.hpp>
#include <algorithm>
#include <list>
#include <functional>
#include <map>
#include <random>
#include <sstream>

using namespace geode::prelude;

namespace bk {

// Unsaved / editor levels have ID 0, so derive a stable negative key from the name.
inline int levelKey(GJGameLevel* l) {
    int id = l->m_levelID.value();
    if (id != 0) return id;
    return -(int)(std::hash<std::string>{}(std::string(l->m_levelName)) % 1000000000u) - 1;
}

struct Run { float from = 0, to = 0; };

struct Box {
    float from = 0, to = 100;
    int stage = 1, attempts = 0;
    double seconds = 0;
    bool done = false;
};

inline std::string fmtPoint(float v) {
    auto s = fmt::format("{:.2f}", v);
    if (s.find('.') != std::string::npos) {
        while (s.back() == '0') s.pop_back();
        if (s.back() == '.') s.pop_back();
    }
    return s + "%";
}
inline std::string fmtRun(float a, float b) {
    if (a <= 0.01f) return fmtPoint(b);
    return fmtPoint(a) + " - " + fmtPoint(b);
}
inline std::string fmtTime(double s) {
    int t = (int)s;
    return fmt::format("{}:{:02}", t / 60, t % 60);
}

struct Profile {
    std::string name;
    std::vector<int> levelIDs;
    std::vector<float> points{0.f, 100.f};   // 0, startposes..., 100
    std::vector<Box> boxes;
    std::vector<Run> runs;                   // all valid runs of 10%+
    std::vector<float> deaths;
    int stage = 1;
    int sortMode = 0;                        // 0 descending, 1 ascending, 2 shuffled
    int seed = 1337;
    bool autoSync = true;                    // follow the level's startpos objects

    int stageCount() const { return std::max(1, (int)points.size() - 1); }

    void generate() {
        boxes.clear();
        int n = stageCount();
        for (int k = 1; k <= n; k++)
            for (int i = n - k; i >= 0; i--) {
                Box b; b.from = points[i]; b.to = points[i + k]; b.stage = k;
                boxes.push_back(b);
            }
        stage = 1;
    }
    void resetProgress() {
        for (auto& b : boxes) { b.attempts = 0; b.seconds = 0; b.done = false; }
        stage = 1;
    }
    std::vector<Box*> ordered(int st) {
        std::vector<Box*> v;
        for (auto& b : boxes) if (b.stage == st) v.push_back(&b);
        if (sortMode == 1) std::reverse(v.begin(), v.end());
        else if (sortMode == 2) { std::mt19937 g(seed + st); std::shuffle(v.begin(), v.end(), g); }
        return v;
    }
    Box* current() {
        for (auto* b : ordered(stage)) if (!b->done) return b;
        return nullptr;
    }
    int stageAttempts(int st) const { int n = 0; for (auto& b : boxes) if (b.stage == st) n += b.attempts; return n; }
    double stageSeconds(int st) const { double n = 0; for (auto& b : boxes) if (b.stage == st) n += b.seconds; return n; }
    int stageDone(int st) const { int n = 0; for (auto& b : boxes) if (b.stage == st && b.done) n++; return n; }
    int stageTotal(int st) const { int n = 0; for (auto& b : boxes) if (b.stage == st) n++; return n; }
    bool stageComplete(int st) const { return stageTotal(st) > 0 && stageDone(st) == stageTotal(st); }
    bool finished() const { return stageComplete(stageCount()); }
    // moves to the next stage when the current one is complete; returns true if it moved
    bool advance() {
        bool moved = false;
        while (stage < stageCount() && stageComplete(stage)) { stage++; moved = true; }
        return moved;
    }

    // best runs: longest runs, shown ascending by end percent
    std::vector<Run> top(size_t n) const {
        auto v = runs;
        std::sort(v.begin(), v.end(), [](Run const& a, Run const& b) { return (a.to - a.from) > (b.to - b.from); });
        if (v.size() > n) v.resize(n);
        std::sort(v.begin(), v.end(), [](Run const& a, Run const& b) { return a.to < b.to; });
        return v;
    }
    // fewest runs that chain from 0% to 100% (greedy interval cover). Empty if impossible.
    std::vector<Run> bestCover() const {
        std::vector<Run> out;
        float reach = 0.f;
        while (reach < 99.999f) {
            const Run* best = nullptr;
            for (auto& r : runs)
                if (r.from <= reach + 0.001f && r.to > reach && (!best || r.to > best->to)) best = &r;
            if (!best) return {};
            out.push_back(*best);
            reach = best->to;
        }
        return out;
    }
};

inline bool approxEq(std::vector<float> const& a, std::vector<float> const& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++) if (std::abs(a[i] - b[i]) > 0.05f) return false;
    return true;
}

struct Entry { int levelID = 0; std::string name; int emoji = 1; std::string profile; };

inline std::vector<std::string> split(std::string const& s, char c) {
    std::vector<std::string> out; std::string cur;
    for (char ch : s) { if (ch == c) { out.push_back(cur); cur.clear(); } else cur += ch; }
    out.push_back(cur);
    return out;
}
template <class T> std::string join(std::vector<T> const& v) {
    std::ostringstream o;
    for (size_t i = 0; i < v.size(); i++) { if (i) o << ','; o << v[i]; }
    return o.str();
}
inline std::string clean(std::string s) { for (auto& c : s) if (c == '|' || c == '\n' || c == ',') c = ' '; return s; }

class Store {
public:
    std::list<Profile> profiles;           // list: pointers stay valid on push_back
    int generation = 0;                    // bumped whenever profiles change, so open levels re-read them
    std::vector<Entry> entries;
    std::map<int, std::string> active;     // levelID -> profile name

    static Store& get() { static Store s; static bool loaded = false; if (!loaded) { loaded = true; s.load(); } return s; }

    void remove(std::string const& n) {
        profiles.remove_if([&](Profile const& p) { return p.name == n; });
        entries.erase(std::remove_if(entries.begin(), entries.end(), [&](Entry const& e) { return e.profile == n; }), entries.end());
        for (auto it = active.begin(); it != active.end();) { if (it->second == n) it = active.erase(it); else ++it; }
        generation++;
        save();
    }
    Profile* find(std::string const& n) { for (auto& p : profiles) if (p.name == n) return &p; return nullptr; }
    Profile* forLevel(int id) {
        auto it = active.find(id);
        if (it != active.end()) if (auto p = find(it->second)) return p;
        for (auto& p : profiles) if (std::find(p.levelIDs.begin(), p.levelIDs.end(), id) != p.levelIDs.end()) return &p;
        return nullptr;
    }

    void save() {
        std::ostringstream o;
        for (auto& p : profiles) {
            o << "P|" << clean(p.name) << '|' << join(p.levelIDs) << '|' << join(p.points) << '|' << p.stage << '|' << p.sortMode << '|' << (int)p.autoSync << '\n';
            for (auto& b : p.boxes) o << "B|" << b.from << '|' << b.to << '|' << b.stage << '|' << b.attempts << '|' << b.seconds << '|' << (int)b.done << '\n';
            for (auto& r : p.runs) o << "R|" << r.from << '|' << r.to << '\n';
            o << "D|" << join(p.deaths) << '\n';
        }
        for (auto& e : entries) o << "E|" << e.levelID << '|' << clean(e.name) << '|' << e.emoji << '|' << clean(e.profile) << '\n';
        for (auto& [k, v] : active) o << "A|" << k << '|' << clean(v) << '\n';
        Mod::get()->setSavedValue<std::string>("data", o.str());
    }

    void load() {
        auto data = Mod::get()->getSavedValue<std::string>("data", "");
        Profile* cur = nullptr;
        for (auto& line : split(data, '\n')) {
            auto f = split(line, '|');
            if (f.empty() || f[0].empty()) continue;
            try {
                if (f[0] == "P" && f.size() >= 6) {
                    profiles.emplace_back(); cur = &profiles.back();
                    cur->name = f[1];
                    cur->levelIDs.clear(); for (auto& s : split(f[2], ',')) if (!s.empty()) cur->levelIDs.push_back(std::stoi(s));
                    cur->points.clear(); for (auto& s : split(f[3], ',')) if (!s.empty()) cur->points.push_back(std::stof(s));
                    cur->stage = std::stoi(f[4]); cur->sortMode = std::stoi(f[5]);
                    if (f.size() >= 7) cur->autoSync = f[6] == "1";
                } else if (f[0] == "B" && cur && f.size() >= 7) {
                    Box b; b.from = std::stof(f[1]); b.to = std::stof(f[2]); b.stage = std::stoi(f[3]);
                    b.attempts = std::stoi(f[4]); b.seconds = std::stod(f[5]); b.done = f[6] == "1";
                    cur->boxes.push_back(b);
                } else if (f[0] == "R" && cur && f.size() >= 3) {
                    cur->runs.push_back({std::stof(f[1]), std::stof(f[2])});
                } else if (f[0] == "D" && cur && f.size() >= 2) {
                    for (auto& s : split(f[1], ',')) if (!s.empty()) cur->deaths.push_back(std::stof(s));
                } else if (f[0] == "E" && f.size() >= 5) {
                    entries.push_back({std::stoi(f[1]), f[2], std::stoi(f[3]), f[4]});
                } else if (f[0] == "A" && f.size() >= 3) {
                    active[std::stoi(f[1])] = f[2];
                }
            } catch (...) {}
        }
    }
};

} // namespace bk
