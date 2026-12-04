#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <chrono>
#include "Data.hpp"
#include "UI.hpp"

using namespace geode::prelude;
using namespace bk;

class $modify(BKPlayLayer, PlayLayer) {
    struct Tracked { Box* b = nullptr; bool counted = false; };
    struct Fields {
        Profile* prof = nullptr;
        std::vector<Tracked> tracked;          // boxes this run can complete
        std::vector<std::string> pending;      // messages shown only after a death / level end
        float startPct = 0.f;
        bool needStart = false;
        bool valid = true;
        int gen = -1;
        std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now();
    };

    float tolerance() { return (float)Mod::get()->getSettingValue<double>("tolerance"); }

    // (re)find the profile bound to this level; also keeps boxes in sync with the level's startpos objects
    void resolveProfile() {
        auto& f = *m_fields.operator->();
        auto& st = Store::get();
        f.gen = st.generation;
        f.tracked.clear();
        int key = levelKey(m_level);
        f.prof = st.forLevel(key);
        f.needStart = f.prof != nullptr;
        if (f.prof && f.prof->autoSync && !f.prof->levelIDs.empty() && f.prof->levelIDs[0] == key) {
            auto sp = detectStartposes(this);
            if (!sp.empty()) {
                std::vector<float> pts{0.f}; pts.insert(pts.end(), sp.begin(), sp.end()); pts.push_back(100.f);
                if (!approxEq(pts, f.prof->points)) {
                    f.prof->points = pts;
                    f.prof->generate();            // back to stage 1; deaths and best runs are kept
                    st.save();
                    Notification::create("Startposes changed: stages reset (deaths kept)", NotificationIcon::Info)->show();
                }
            }
        }
    }
    void refreshIfChanged() {
        if (m_fields->gen != Store::get().generation) resolveProfile();
    }

    // show queued messages in one toast (called on death / level end, never mid-run)
    void flushNotes() {
        auto& f = *m_fields.operator->();
        if (f.pending.empty()) return;
        std::string s;
        for (auto& m : f.pending) { if (!s.empty()) s += "  |  "; s += m; }
        f.pending.clear();
        Notification::create(s, f.valid ? NotificationIcon::Success : NotificationIcon::Warning, 3.f)->show();
    }

    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        resolveProfile();
    }

    void invalidate(char const* why) {
        auto& f = *m_fields.operator->();
        if (!f.valid) return;
        f.valid = false;
        f.tracked.clear();
        f.pending.push_back(std::string("Run not counted: ") + why);
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        refreshIfChanged();
        auto& f = *m_fields.operator->();
        if (!f.prof) return;
        flushNotes();
        f.needStart = true; f.tracked.clear();
        f.valid = !m_isPracticeMode;
        f.last = std::chrono::steady_clock::now();
    }

    // a run can complete every unfinished box of the current stage that starts at or after where the run began
    void beginRun() {
        auto& f = *m_fields.operator->();
        f.needStart = false;
        f.startPct = this->getCurrentPercent();
        f.tracked.clear();
        if (!f.valid) return;
        float tol = tolerance();
        for (auto* b : f.prof->ordered(f.prof->stage))
            if (!b->done && f.startPct <= b->from + tol) f.tracked.push_back({b, false});
    }

    void completeBox(Box* b) {
        auto& f = *m_fields.operator->();
        if (b->done) return;
        b->done = true;
        f.pending.push_back(fmt::format("Done: {} - {} ({} att)", fmtPoint(b->from), fmtPoint(b->to), b->attempts));
        if (f.prof->advance()) f.pending.push_back(fmt::format("Stage {} unlocked!", f.prof->stage));
        if (f.prof->finished()) f.pending.push_back("Blitzkrieg complete!");
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        refreshIfChanged();
        auto& f = *m_fields.operator->();
        if (!f.prof || m_player1->m_isDead) return;
        auto now = std::chrono::steady_clock::now();
        double real = std::chrono::duration<double>(now - f.last).count();
        f.last = now;
        if (real > 0.25) real = 0.0;                // ignore pauses / lag spikes
        if (f.needStart) { beginRun(); return; }
        // speedhack: scheduler time scale must stay 1.0
        if (std::abs(CCDirector::get()->getScheduler()->getTimeScale() - 1.f) > 0.001f) invalidate("speedhack");
        if (!f.valid || f.tracked.empty()) return;
        float pct = this->getCurrentPercent();
        float tol = tolerance();
        bool changed = false;
        for (auto& t : f.tracked) {
            auto* b = t.b;
            if (b->done) continue;
            if (!t.counted && pct >= b->from - tol) { t.counted = true; b->attempts++; }
            if (t.counted && pct < b->to) b->seconds += real;
            if (t.counted && b->to < 99.99f && pct >= b->to) { completeBox(b); changed = true; }
        }
        if (changed) Store::get().save();
    }

    void recordRun(float to) {
        auto& f = *m_fields.operator->();
        if (!f.valid || to - f.startPct < 10.f) return;
        f.prof->runs.push_back({f.startPct, to});
    }

    void destroyPlayer(PlayerObject* p, GameObject* obj) {
        bool wasDead = p->m_isDead;
        float pct = this->getCurrentPercent();
        PlayLayer::destroyPlayer(p, obj);
        refreshIfChanged();
        auto& f = *m_fields.operator->();
        if (!f.prof || wasDead || obj == m_anticheatSpike || f.needStart) return;
        if (p->m_isDead) {
            if (f.valid) f.prof->deaths.push_back(pct);
            recordRun(pct);
            Store::get().save();
            flushNotes();                           // messages appear only now, after the death
        } else if (!m_isPracticeMode) {
            // a hazard collision was reported but the player survived: invincibility / noclip
            invalidate("noclip / invincibility");
        }
    }

    void levelComplete() {
        refreshIfChanged();
        auto& f = *m_fields.operator->();
        if (f.prof && !f.needStart) {
            if (f.valid) {
                for (auto& t : f.tracked) {
                    if (t.b->done) continue;
                    if (!t.counted) { t.counted = true; t.b->attempts++; }
                    if (t.b->to >= 99.99f) completeBox(t.b);
                }
            }
            recordRun(100.f);
            Store::get().save();
            flushNotes();
        }
        PlayLayer::levelComplete();
    }
};

class $modify(BKPause, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        // 2.209 redesigned the pause menu, so don't rely on its node IDs:
        // add our own menu in the right-hand button column, under the last vanilla button.
        auto win = CCDirector::get()->getWinSize();
        auto top = CCLabelBMFont::create("BK", "bigFont.fnt");
        auto spr = CircleButtonSprite::create(top, CircleBaseColor::Green, CircleBaseSize::Small);
        auto b = CCMenuItemSpriteExtra::create(spr, this, menu_selector(BKPause::onBK));
        auto menu = CCMenu::create();
        menu->setID("bk-menu"_spr);
        menu->setPosition({win.width - 36.f, win.height * 0.365f});
        menu->addChild(b);
        this->addChild(menu, 100);
    }
    void onBK(CCObject*) {
        auto pl = PlayLayer::get();
        if (!pl) return;
        if (auto p = Store::get().forLevel(levelKey(pl->m_level))) BlitzPopup::create(p)->show();
        else LevelsPopup::create()->show();   // no profile bound here: browse / create / bind
    }
};

class $modify(BKMenu, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        if (auto menu = this->getChildByID("bottom-menu")) {
            auto spr = ButtonSprite::create("BK", 30, true, "bigFont.fnt", "GJ_button_01.png", 30.f, .6f);
            auto b = CCMenuItemSpriteExtra::create(spr, this, menu_selector(BKMenu::onBKList));
            menu->addChild(b);
            menu->updateLayout();
        }
        return true;
    }
    void onBKList(CCObject*) { LevelsPopup::create()->show(); }
};
