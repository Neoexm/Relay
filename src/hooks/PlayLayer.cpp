#include "Tracker.hpp"

#include <Geode/modify/PlayLayer.hpp>

using namespace geode::prelude;

class $modify(RelayPlayLayer, PlayLayer) {
    static void onModify(auto& self) {
        // noclip mods just dont call the original when they save you, so we have to go first or we never see the hit
        (void) self.setHookPriority("PlayLayer::destroyPlayer", Priority::VeryEarly);
    }

    bool init(GJGameLevel* level, bool dontCreateObjects) {
        relay::Tracker::get().levelEntering(level);
        return PlayLayer::init(level, dontCreateObjects);
    }

    void addObject(GameObject* object) {
        PlayLayer::addObject(object);

        // 31 = startpos
        if (object->m_objectID == 31) {
            relay::Tracker::get().startPosAdded(static_cast<StartPosObject*>(object));
        }
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        relay::Tracker::get().attemptStarted(this);
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        PlayLayer::destroyPlayer(player, object);

        // the game calls this with its own fake spike to check noclip isnt blocking deaths, it doesnt actually kill you. thanks robtop
        if (!player || object == m_anticheatSpike) return;

        if (player->m_isDead) {
            relay::Tracker::get().playerDied(this);
        }
        else {
            relay::Tracker::get().playerHitWithNoclip();
        }
    }

    void levelComplete() {
        PlayLayer::levelComplete();
        relay::Tracker::get().levelCompleted(this);
    }

    void onQuit() {
        relay::Tracker::get().levelExited(this);
        PlayLayer::onQuit();
    }
};
