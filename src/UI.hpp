#pragma once
#include "Data.hpp"
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/ui/TextArea.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/utils/cocos.hpp>
#include <functional>
#include <set>

namespace bk {

// GD emoji frames: frame names are a best guess, falls back to a default icon.
inline CCSprite* emojiSprite(int id) {
    for (auto const& n : std::vector<std::string>{fmt::format("emoji_{:02}.png", id), fmt::format("emoji_{:03}.png", id), fmt::format("emoji{:02}.png", id)})
        if (auto f = CCSpriteFrameCache::get()->spriteFrameByName(n.c_str())) return CCSprite::createWithSpriteFrame(f);
    return CCSprite::createWithSpriteFrameName("GJ_likeBtn_001.png");
}

inline ScrollLayer* makeScroll(CCSize size) {
    auto s = ScrollLayer::create(size);
    s->m_contentLayer->setLayout(ColumnLayout::create()->setAxisReverse(true)->setAxisAlignment(AxisAlignment::End)->setAutoGrowAxis(size.height)->setGap(3.f));
    return s;
}

inline std::vector<float> detectStartposes(PlayLayer* pl) {
    std::vector<float> v;
    for (auto* o : CCArrayExt<StartPosObject*>(pl->m_startPosObjects)) {
        float p = std::round(o->getPositionX() / pl->m_levelLength * 10000.f) / 100.f;
        if (p > 0.01f && p < 99.99f) v.push_back(p);
    }
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
    return v;
}
inline std::vector<float> detectHere() {
    auto pl = PlayLayer::get();
    return pl ? detectStartposes(pl) : std::vector<float>{};
}

inline CCMenuItemSpriteExtra* btn(char const* text, int width, std::function<void()> cb, float scale = .75f) {
    auto spr = ButtonSprite::create(text, width, true, "bigFont.fnt", "GJ_button_01.png", 25.f, .6f);
    spr->setScale(scale);
    return CCMenuItemExt::createSpriteExtra(spr, [cb](CCMenuItemSpriteExtra*) { cb(); });
}

inline CCLabelBMFont* label(std::string const& t, char const* font, float scale, CCPoint pos, CCPoint anchor = {0, .5f}) {
    auto l = CCLabelBMFont::create(t.c_str(), font);
    l->setScale(scale); l->setAnchorPoint(anchor); l->setPosition(pos);
    return l;
}

inline CCNode* rowBase(float w, float h, int opacity = 60) {
    auto n = CCNode::create();
    n->setContentSize({w, h});
    auto bg = CCScale9Sprite::create("square02b_001.png");
    bg->setColor({0, 0, 0}); bg->setOpacity(opacity);
    bg->setScale(.5f); bg->setContentSize({w * 2, h * 2});
    bg->setPosition({w / 2, h / 2});
    n->addChild(bg);
    return n;
}

inline std::vector<float> parseFloats(std::string const& s) {
    std::vector<float> v;
    for (auto& p : split(s, ',')) { try { if (!p.empty()) v.push_back(std::stof(p)); } catch (...) {} }
    return v;
}

class DeathsPopup : public Popup {
protected:
    Profile* m_p = nullptr;
    std::set<int> m_open;
    CCNode* m_list = nullptr;

    bool init(Profile* p) {
        if (!Popup::init(340.f, 250.f)) return false;
        m_p = p;
        setTitle("Deaths");
        refresh();
        return true;
    }
    void refresh() {
        if (m_list) m_list->removeFromParent();
        std::map<int, std::vector<float>> groups;
        for (float d : m_p->deaths) groups[(int)std::floor(d)].push_back(d);
        auto scroll = makeScroll({300, 200});
        m_list = scroll;
        for (auto it = groups.rbegin(); it != groups.rend(); ++it) {
            int pct = it->first; auto& v = it->second;
            bool open = m_open.count(pct) > 0;
            std::string decimals;
            if (open) { auto s = v; std::sort(s.begin(), s.end()); for (float d : s) decimals += fmt::format("{:.2f}%  ", d); }
            float h = open ? 28.f + 12.f * std::ceil(decimals.size() / 48.f) : 24.f;
            auto row = rowBase(300, h);
            row->addChild(label(fmt::format("{}% x{}", pct, v.size()), "bigFont.fnt", .5f, {10, h - 12}));
            if (open) {
                auto area = TextArea::create(decimals, "chatFont.fnt", .8f, 270, {0, 1}, 12, false, 0);
                area->setAnchorPoint({0, 1}); area->setPosition({10, h - 22});
                row->addChild(area);
            }
            auto menu = CCMenu::create(); menu->setPosition({0, 0});
            auto arrow = CCSprite::createWithSpriteFrameName(open ? "edit_upBtn_001.png" : "edit_downBtn_001.png");
            arrow->setScale(.8f);
            auto b = CCMenuItemExt::createSpriteExtra(arrow, [this, pct](CCMenuItemSpriteExtra*) {
                if (m_open.count(pct)) m_open.erase(pct); else m_open.insert(pct);
                this->refresh();
            });
            b->setPosition({280, h - 12});
            menu->addChild(b); row->addChild(menu);
            scroll->m_contentLayer->addChild(row);
        }
        scroll->m_contentLayer->updateLayout();
        scroll->scrollToTop();
        m_mainLayer->addChildAtPosition(scroll, Anchor::Center, {0, -8});
    }
public:
    static DeathsPopup* create(Profile* p) {
        auto r = new DeathsPopup();
        if (r->init(p)) { r->autorelease(); return r; }
        delete r; return nullptr;
    }
};

class BestPopup : public Popup {
protected:
    bool init(Profile* p) {
        if (!Popup::init(300.f, 250.f)) return false;
        setTitle("Best runs");
        std::string t = "Best runs:\n";
        auto top = p->top(5);
        if (top.empty()) t += "(none yet - runs of 10%+ are recorded)\n";
        for (auto& r : top) t += fmtRun(r.from, r.to) + "\n";
        auto cover = p->bestCover();
        if (!cover.empty()) {
            t += fmt::format("\nLevel done in {} run{}!\n", cover.size(), cover.size() == 1 ? "" : "s");
            for (auto& r : cover) t += "* " + fmtRun(r.from, r.to) + "\n";
        }
        auto area = TextArea::create(t, "chatFont.fnt", 1.f, 260, {.5f, .5f}, 18, false, 0);
        m_mainLayer->addChildAtPosition(area, Anchor::Center, {0, -10});
        return true;
    }
public:
    static BestPopup* create(Profile* p) {
        auto r = new BestPopup();
        if (r->init(p)) { r->autorelease(); return r; }
        delete r; return nullptr;
    }
};

class LevelSearchPopup : public Popup, public LevelManagerDelegate {
protected:
    TextInput* m_q = nullptr;
    CCNode* m_list = nullptr;
    CCLabelBMFont* m_status = nullptr;
    std::function<void(int)> m_pick;

    bool init(std::function<void(int)> pick) {
        if (!Popup::init(360.f, 280.f)) return false;
        m_pick = std::move(pick);
        setTitle("Search uploaded levels");
        m_q = TextInput::create(220, "Level name or ID");
        m_mainLayer->addChildAtPosition(m_q, Anchor::Center, {-50, 92});
        m_buttonMenu->addChildAtPosition(btn("Search", 60, [this] { doSearch(); }, .65f), Anchor::Center, {125, 92});
        m_status = label("", "chatFont.fnt", .8f, {0, 0}, {.5f, .5f});
        m_mainLayer->addChildAtPosition(m_status, Anchor::Center, {0, 68});
        return true;
    }
    void doSearch() {
        std::string q = m_q->getString();
        if (q.empty()) return;
        m_status->setString("Searching...");
        auto glm = GameLevelManager::get();
        glm->m_levelManagerDelegate = this;
        glm->getOnlineLevels(GJSearchObject::create(SearchType::Search, q));
    }
    void show(CCArray* levels) {
        if (m_list) m_list->removeFromParent();
        auto scroll = makeScroll({330, 150});
        m_list = scroll;
        int n = 0;
        for (auto* lv : CCArrayExt<GJGameLevel*>(levels)) {
            int id = lv->m_levelID.value();
            auto row = rowBase(330, 30);
            auto nm = label(std::string(lv->m_levelName), "bigFont.fnt", .5f, {8, 19});
            utils::limitNodeWidth(nm, 220.f, .5f, .2f);
            row->addChild(nm);
            row->addChild(label(fmt::format("by {}  |  ID {}", std::string(lv->m_creatorName), id), "chatFont.fnt", .6f, {8, 7}));
            auto menu = CCMenu::create(); menu->setPosition({0, 0});
            auto add = btn("Add", 40, [this, id] {
                if (m_pick) m_pick(id);
                Notification::create(fmt::format("Added level {}", id), NotificationIcon::Success)->show();
            }, .55f);
            add->setPosition({300, 15});
            menu->addChild(add); row->addChild(menu);
            scroll->m_contentLayer->addChild(row);
            n++;
        }
        m_status->setString(n ? fmt::format("{} results", n).c_str() : "No levels found");
        scroll->m_contentLayer->updateLayout();
        scroll->scrollToTop();
        m_mainLayer->addChildAtPosition(scroll, Anchor::Center, {0, -22});
    }
    void loadLevelsFinished(CCArray* levels, char const*) override { show(levels); }
    void loadLevelsFinished(CCArray* levels, char const*, int) override { show(levels); }
    void loadLevelsFailed(char const*) override { m_status->setString("Search failed"); }
    void loadLevelsFailed(char const*, int) override { m_status->setString("Search failed"); }
public:
    ~LevelSearchPopup() {
        auto glm = GameLevelManager::get();
        if (glm->m_levelManagerDelegate == this) glm->m_levelManagerDelegate = nullptr;
    }
    static LevelSearchPopup* create(std::function<void(int)> pick) {
        auto r = new LevelSearchPopup();
        if (r->init(std::move(pick))) { r->autorelease(); return r; }
        delete r; return nullptr;
    }
};

class EditPopup : public Popup {
protected:
    Profile* m_p = nullptr;
    int m_levelID = 0;
    std::vector<float> m_det;
    std::function<void()> m_done;
    TextInput *m_name, *m_list, *m_emoji, *m_sp, *m_ids;

    TextInput* field(char const* title, float y, std::string const& val, char const* filter = nullptr) {
        m_mainLayer->addChildAtPosition(label(title, "bigFont.fnt", .4f, {0, 0}, {0, .5f}), Anchor::Center, {-150, y + 21});
        auto in = TextInput::create(300, title);
        if (filter) in->setFilter(filter);
        in->setString(val);
        m_mainLayer->addChildAtPosition(in, Anchor::Center, {0, y});
        return in;
    }
    bool init(Profile* p, int levelID, std::vector<float> det, std::string levelName, std::function<void()> done) {
        if (!Popup::init(360.f, 290.f)) return false;
        m_p = p; m_levelID = levelID; m_det = std::move(det); m_done = std::move(done);
        setTitle(p ? "Edit profile" : "Create profile");
        Entry* e = nullptr;
        if (p) for (auto& x : Store::get().entries) if (x.profile == p->name) e = &x;
        std::vector<float> pts;
        if (p) { for (size_t i = 1; i + 1 < p->points.size(); i++) pts.push_back(p->points[i]); } else pts = m_det;
        std::string ids = p ? join(p->levelIDs) : (levelID != 0 ? std::to_string(levelID) : std::string());
        m_name  = field("Profile name", 84, p ? p->name : levelName);
        m_list  = field("Name in level list", 40, e ? e->name : levelName);
        m_emoji = field("Emoji number", -4, std::to_string(e ? e->emoji : 1), "0123456789");
        m_sp    = field("Startpos % (comma separated)", -48, join(pts), "0123456789.,");
        m_ids   = field("Bound level IDs (comma separated)", -92, ids, "-0123456789,");
        Ref<EditPopup> self = this;
        m_buttonMenu->addChildAtPosition(btn("Search", 60, [self] {
            LevelSearchPopup::create([self](int id) {
                std::string cur = self->m_ids->getString();
                auto toks = split(cur, ',');
                if (std::find(toks.begin(), toks.end(), std::to_string(id)) != toks.end()) return;
                self->m_ids->setString(cur.empty() ? std::to_string(id) : cur + "," + std::to_string(id));
            })->show();
        }, .55f), Anchor::Center, {132, -71});
        m_buttonMenu->addChildAtPosition(btn("Save", 70, [this] { onSave(); }), Anchor::Bottom, {0, 20});
        return true;
    }
    void onSave() {
        auto& st = Store::get();
        std::string name = m_name->getString();
        if (name.empty()) { Notification::create("Name required", NotificationIcon::Error)->show(); return; }
        if (auto other = st.find(name); other && other != m_p) { Notification::create("Name already used", NotificationIcon::Error)->show(); return; }
        std::vector<float> sp;
        for (float v : parseFloats(m_sp->getString())) if (v > 0.f && v < 100.f) sp.push_back(v);
        std::sort(sp.begin(), sp.end());
        sp.erase(std::unique(sp.begin(), sp.end()), sp.end());
        std::vector<float> pts{0.f}; pts.insert(pts.end(), sp.begin(), sp.end()); pts.push_back(100.f);
        std::vector<int> ids;
        for (float v : parseFloats(m_ids->getString())) { int i = (int)v; if (std::find(ids.begin(), ids.end(), i) == ids.end()) ids.push_back(i); }
        if (ids.empty() && m_levelID != 0) ids.push_back(m_levelID);
        bool matchesDet = !m_det.empty() && approxEq(sp, m_det);
        Profile* p = m_p;
        std::string old;
        if (!p) {
            st.profiles.emplace_back(); p = &st.profiles.back();
            p->points = pts; p->generate(); p->autoSync = matchesDet;
        } else {
            old = p->name;
            if (!approxEq(p->points, pts)) { p->points = pts; p->generate(); p->autoSync = matchesDet; }
        }
        p->name = name;
        if (!old.empty() && old != name) {
            for (auto& e : st.entries) if (e.profile == old) e.profile = name;
            for (auto& [k, v] : st.active) if (v == old) v = name;
        }
        p->levelIDs = ids;
        for (int id : ids) st.active[id] = name;
        Entry* e = nullptr;
        for (auto& x : st.entries) if (x.profile == name) e = &x;
        if (!e) { st.entries.push_back({}); e = &st.entries.back(); }
        e->profile = name; e->levelID = ids.empty() ? 0 : ids[0];
        std::string ln = m_list->getString(); e->name = ln.empty() ? name : ln;
        auto em = parseFloats(m_emoji->getString()); e->emoji = em.empty() ? 1 : (int)em[0];
        st.generation++;
        st.save();
        Notification::create("Profile saved", NotificationIcon::Success)->show();
        auto done = m_done;
        this->onClose(nullptr);
        if (done) done();
    }
public:
    static EditPopup* create(Profile* p, int id, std::vector<float> det, std::string lname, std::function<void()> done = {}) {
        auto r = new EditPopup();
        if (r->init(p, id, std::move(det), std::move(lname), std::move(done))) { r->autorelease(); return r; }
        delete r; return nullptr;
    }
};

class BlitzPopup : public Popup {
protected:
    Profile* m_p = nullptr;
    int m_view = 1;
    CCNode* m_list = nullptr;
    CCLabelBMFont *m_stageLbl = nullptr, *m_info = nullptr;

    bool init(Profile* p) {
        if (!Popup::init(380.f, 280.f)) return false;
        m_p = p; m_view = p->stage;
        setTitle(p->name);
        auto left = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
        auto right = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png"); right->setFlipX(true);
        auto lb = CCMenuItemExt::createSpriteExtra(left, [this](CCMenuItemSpriteExtra*) { if (m_view > 1) { m_view--; refresh(); } });
        auto rb = CCMenuItemExt::createSpriteExtra(right, [this](CCMenuItemSpriteExtra*) { if (m_view < m_p->stageCount()) { m_view++; refresh(); } });
        m_buttonMenu->addChildAtPosition(lb, Anchor::Center, {-120, 92});
        m_buttonMenu->addChildAtPosition(rb, Anchor::Center, {120, 92});
        m_stageLbl = label("", "bigFont.fnt", .6f, {0, 0}, {.5f, .5f});
        m_mainLayer->addChildAtPosition(m_stageLbl, Anchor::Center, {0, 92});
        m_info = label("", "chatFont.fnt", .8f, {0, 0}, {.5f, .5f});
        m_mainLayer->addChildAtPosition(m_info, Anchor::Center, {0, 66});

        m_buttonMenu->addChildAtPosition(btn("Best", 50, [this] { BestPopup::create(m_p)->show(); }), Anchor::Bottom, {-128, 22});
        m_buttonMenu->addChildAtPosition(btn("Deaths", 60, [this] { DeathsPopup::create(m_p)->show(); }), Anchor::Bottom, {-64, 22});
        m_buttonMenu->addChildAtPosition(btn("Sort", 45, [this] { m_p->sortMode = (m_p->sortMode + 1) % 3; if (m_p->sortMode == 2) m_p->seed = rand(); Store::get().save(); refresh(); }), Anchor::Bottom, {0, 22});
        m_buttonMenu->addChildAtPosition(btn("Edit", 45, [this] { EditPopup::create(m_p, m_p->levelIDs.empty() ? 0 : m_p->levelIDs[0], detectHere(), m_p->name, [this] { this->refresh(); })->show(); }), Anchor::Bottom, {64, 22});
        m_buttonMenu->addChildAtPosition(btn("Reset", 55, [this] {
            geode::createQuickPopup("Reset", "Reset all stage progress for this profile?", "No", "Yes", [this](auto, bool yes) {
                if (!yes) return;
                m_p->resetProgress(); Store::get().save(); m_view = 1; refresh();
            });
        }), Anchor::Bottom, {128, 22});
        refresh();
        return true;
    }
    void updateHeader() {
        m_stageLbl->setString(fmt::format("Stage {}/{}{}", m_view, m_p->stageCount(), m_view == m_p->stage ? "" : (m_view < m_p->stage ? " (done)" : "")).c_str());
        m_info->setString(fmt::format("Done {}/{}   Attempts: {}   Time: {}", m_p->stageDone(m_view), m_p->stageTotal(m_view), m_p->stageAttempts(m_view), fmtTime(m_p->stageSeconds(m_view))).c_str());
    }
    void refresh() {
        m_view = std::clamp(m_view, 1, m_p->stageCount());
        updateHeader();
        if (m_list) m_list->removeFromParent();
        auto scroll = makeScroll({340, 110});
        m_list = scroll;
        for (auto* b : m_p->ordered(m_view)) scroll->m_contentLayer->addChild(row(b));
        scroll->m_contentLayer->updateLayout();
        scroll->scrollToTop();
        m_mainLayer->addChildAtPosition(scroll, Anchor::Center, {0, -10});
    }
    CCNode* row(Box* b) {
        auto n = rowBase(340, 26, b->done ? 110 : 60);
        auto l = label(fmtPoint(b->from) + " - " + fmtPoint(b->to), "bigFont.fnt", .5f, {10, 13});
        if (b->done) l->setColor({90, 255, 90});
        n->addChild(l);
        n->addChild(label(fmt::format("Att: {}", b->attempts), "chatFont.fnt", .8f, {170, 13}));
        n->addChild(label(fmtTime(b->seconds), "chatFont.fnt", .8f, {240, 13}));
        auto menu = CCMenu::create(); menu->setPosition({0, 0});
        auto t = CCMenuItemExt::createTogglerWithStandardSprites(.5f, [this, b](CCMenuItemToggler* tg) {
            b->done = !tg->isToggled();           // callback fires before the toggle flips
            m_p->advance();
            Store::get().save();
            updateHeader();
        });
        t->toggle(b->done);
        t->setPosition({318, 13});
        menu->addChild(t); n->addChild(menu);
        return n;
    }
public:
    static BlitzPopup* create(Profile* p) {
        auto r = new BlitzPopup();
        if (r->init(p)) { r->autorelease(); return r; }
        delete r; return nullptr;
    }
};

class LevelsPopup : public Popup {
protected:
    CCNode* m_list = nullptr;

    bool init() {
        if (!Popup::init(360.f, 260.f)) return false;
        setTitle("Blitzkrieg profiles");
        m_buttonMenu->addChildAtPosition(btn("New profile", 110, [this] {
            auto pl = PlayLayer::get();
            auto done = [this] { this->build(); };
            if (pl) EditPopup::create(nullptr, levelKey(pl->m_level), detectStartposes(pl), std::string(pl->m_level->m_levelName), done)->show();
            else EditPopup::create(nullptr, 0, {}, "", done)->show();
        }, .7f), Anchor::Bottom, {0, 20});
        build();
        return true;
    }
    void build() {
        if (m_list) m_list->removeFromParent();
        auto& st = Store::get();
        auto pl = PlayLayer::get();
        int key = pl ? levelKey(pl->m_level) : 0;
        auto scroll = makeScroll({320, 165});
        m_list = scroll;
        for (auto& p : st.profiles) {
            Entry* e = nullptr;
            for (auto& x : st.entries) if (x.profile == p.name) e = &x;
            std::string pname = p.name;
            bool boundHere = pl && st.forLevel(key) == &p;
            auto row = rowBase(320, 34);
            auto em = emojiSprite(e ? e->emoji : 1);
            em->setScale(std::min(24.f / em->getContentWidth(), 24.f / em->getContentHeight()));
            em->setPosition({20, 17}); row->addChild(em);
            auto nm = label(e ? e->name : p.name, "bigFont.fnt", .5f, {40, 23});
            utils::limitNodeWidth(nm, 130.f, .5f, .2f);
            row->addChild(nm);
            auto sub = label(fmt::format("Stage {}/{} | {}/{} | Att {}{}", p.stage, p.stageCount(), p.stageDone(p.stage), p.stageTotal(p.stage), p.stageAttempts(p.stage), boundHere ? " | bound here" : ""), "chatFont.fnt", .6f, {40, 9});
            if (boundHere) sub->setColor({90, 255, 90});
            row->addChild(sub);
            auto menu = CCMenu::create(); menu->setPosition({0, 0});
            if (pl && !boundHere) {
                auto bind = btn("Bind", 40, [this, pname, key] {
                    auto& s2 = Store::get();
                    if (auto pr = s2.find(pname)) {
                        if (std::find(pr->levelIDs.begin(), pr->levelIDs.end(), key) == pr->levelIDs.end()) pr->levelIDs.push_back(key);
                        s2.active[key] = pname;
                        s2.generation++; s2.save();
                        Notification::create("Bound to this level", NotificationIcon::Success)->show();
                        this->build();
                    }
                }, .5f);
                bind->setPosition({195, 17}); menu->addChild(bind);
            }
            auto open = btn("Open", 40, [pname] { if (auto pr = Store::get().find(pname)) BlitzPopup::create(pr)->show(); }, .5f);
            open->setPosition({247, 17}); menu->addChild(open);
            auto del = btn("X", 20, [this, pname] {
                geode::createQuickPopup("Delete profile", fmt::format("Delete \"{}\"?\nIts progress and deaths will be lost.", pname), "No", "Delete", [this, pname](auto, bool yes) {
                    if (!yes) return;
                    Store::get().remove(pname);
                    this->build();
                });
            }, .5f);
            del->setPosition({295, 17}); menu->addChild(del);
            row->addChild(menu);
            scroll->m_contentLayer->addChild(row);
        }
        if (st.profiles.empty()) m_mainLayer->addChildAtPosition(label("No profiles yet.", "chatFont.fnt", .9f, {0, 0}, {.5f, .5f}), Anchor::Center, {0, 0});
        scroll->m_contentLayer->updateLayout();
        scroll->scrollToTop();
        m_mainLayer->addChildAtPosition(scroll, Anchor::Center, {0, 0});
    }
public:
    static LevelsPopup* create() {
        auto r = new LevelsPopup();
        if (r->init()) { r->autorelease(); return r; }
        delete r; return nullptr;
    }
};

} // namespace bk
