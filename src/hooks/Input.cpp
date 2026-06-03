#include "Tracker.hpp"

#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>

using namespace geode::prelude;

class $modify(RelayGameLayer, GJBaseGameLayer) {
    // with noclip on, destroyPlayer fires every tick youre inside a spike, so noclip stuff gets counted per tick here
    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);

        if (auto layer = PlayLayer::get(); layer && static_cast<GJBaseGameLayer*>(layer) == this) {
            relay::Tracker::get().tickFinished(layer);
        }
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        GJBaseGameLayer::handleButton(down, button, isPlayer1);

        // editor playtesting goes through here too, and platformer left/right isnt a click
        if (down && button == static_cast<int>(PlayerButton::Jump) && static_cast<GJBaseGameLayer*>(PlayLayer::get()) == this) {
            relay::Tracker::get().buttonPressed();
        }
    }
};

class $modify(RelayPlayerObject, PlayerObject) {
    void incrementJumps() {
        PlayerObject::incrementJumps();

        auto layer = PlayLayer::get();
        if (layer && (this == layer->m_player1 || this == layer->m_player2)) {
            relay::Tracker::get().playerJumped();
        }
    }
};
