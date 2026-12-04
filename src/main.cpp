#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <chrono>
#include "Data.hpp"
#include "UI.hpp"

using namespace geode::prelude;
using namespace bk;

static std::vector<float> detectStartposes(PlayLayer* pl) {
    std::vector<float> v;
    // NOTE: member name may differ between GD/Geode versions
    for (auto* o : CCArrayExt<StartPosObject*>(pl->m_startPosObjects))
        v.push_back(o->getPositionX() / pl->m_levelLength * 100.f);
    std::sort(v.begin(), v.end());
    return v;
}

class $modify(BKPlayLayer, PlayLayer) {
    struct Fields {
        Profile* prof = nullptr;
        Box* box = nullptr;
        float startPct = 0.f;
        bool needStart = false;
        bool counting = false;
        bool valid = true;
        std::string why;
        std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now();
        CCLabelBMFont* hud = nullptr;
    };

    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        auto& f = *m_fields.operator->();
        f.prof = Store::get().forLevel(m_level->m_levelID.value());
        f.hud = CCLabelBMFont::create("", "chatFont.fnt");
        f.hud->setAnchorPoint({0.f, 1.f});
        f.hud->setScale(.6f);
        f.hud->setOpacity(190);
        f.hud->setPosition({6.f, CCDirector::get()->getWinSize().height - 6.f});
        m_uiLayer->addChild(f.hud, 100);
        refreshHud();
    }

    void refreshHud() {
        auto& f = *m_fields.operator->();
        if (!f.hud) return;
        if (!f.prof) { f.hud->setString(""); return; }
        std::string s;
        if (auto* b = f.prof->current())
            s = fmt::format("Stage {}/{} | {} - {} | att {} ({}/{})", f.prof->stage, f.prof->stageCount(),
                fmtPoint(b->from), fmtPoint(b->to), b->attempts, f.prof->stageDone(f.prof->stage), f.prof->stageTotal(f.prof->stage));
        else s = "Blitzkrieg complete!";
        if (!f.valid) s += "\nRUN INVALID: " + f.why;
        f.hud->setString(s.c_str());
        f.hud->setColor(f.valid ? ccColor3B{255, 255, 255} : ccColor3B{255, 80, 80});
    }

    void invalidate(char const* why) {
        auto& f = *m_fields.operator->();
        if (!f.valid) return;
        f.valid = false; f.why = why;
        refreshHud();
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        auto& f = *m_fields.operator->();
        if (!f.prof) return;
        f.needStart = true; f.counting = false; f.box = nullptr;
        f.valid = !m_isPracticeMode;
        f.why = m_isPracticeMode ? "practice mode" : "";
        f.last = std::chrono::steady_clock::now();
        refreshHud();
    }

    void beginRun() {
        auto& f = *m_fields.operator->();
        f.needStart = false;
        f.startPct = this->getCurrentPercent();
        f.box = f.prof->current();
        float tol = (float)Mod::get()->getSettingValue<double>("tolerance");
        f.counting = f.valid && f.box && f.startPct <= f.box->from + tol;
        if (f.counting) f.box->attempts++;
        refreshHud();
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto& f = *m_fields.operator->();
        if (!f.prof || m_player1->m_isDead) return;
        auto now = std::chrono::steady_clock::now();
        double real = std::chrono::duration<double>(now - f.last).count();
        f.last = now;
        if (real > 0.25) real = 0.0;                // ignore pauses / lag spikes
        if (f.needStart) { beginRun(); return; }
        // speedhack: scheduler time scale must stay 1.0
        if (std::abs(CCDirector::get()->getScheduler()->getTimeScale() - 1.f) > 0.001f) invalidate("speedhack");
        if (f.counting && f.valid) {
            f.box->seconds += real;
            float pct = this->getCurrentPercent();
            if (f.box->to < 99.99f && pct >= f.box->to) completeBox();
        }
    }

    void completeBox() {
        auto& f = *m_fields.operator->();
        if (!f.box || f.box->done) return;
        f.box->done = true;
        f.counting = false;
        Notification::create(fmt::format("Done: {} - {} ({} att)", fmtPoint(f.box->from), fmtPoint(f.box->to), f.box->attempts), NotificationIcon::Success)->show();
        if (f.prof->advance()) Notification::create(fmt::format("Stage {} unlocked!", f.prof->stage), NotificationIcon::Success)->show();
        if (f.prof->finished()) Notification::create("Blitzkrieg complete!", NotificationIcon::Success)->show();
        Store::get().save();
        refreshHud();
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
        auto& f = *m_fields.operator->();
        if (!f.prof || wasDead || obj == m_anticheatSpike || f.needStart) return;
        if (p->m_isDead) {
            if (f.valid) f.prof->deaths.push_back(pct);
            recordRun(pct);
            Store::get().save();
            refreshHud();
        } else if (!m_isPracticeMode) {
            // a hazard collision was reported but the player survived: invincibility / noclip
            invalidate("noclip / invincibility");
        }
    }

    void levelComplete() {
        auto& f = *m_fields.operator->();
        if (f.prof && !f.needStart) {
            if (f.counting && f.valid && f.box && f.box->to >= 99.99f) completeBox();
            recordRun(100.f);
            Store::get().save();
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
        int id = pl->m_level->m_levelID.value();
        if (auto p = Store::get().forLevel(id)) BlitzPopup::create(p)->show();
        else EditPopup::create(nullptr, id, detectStartposes(pl), pl->m_level->m_levelName)->show();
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
