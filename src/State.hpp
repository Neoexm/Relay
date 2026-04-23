#pragma once

#include "Tracker.hpp"

#include <Geode/Geode.hpp>

#include <optional>
#include <string_view>

namespace relay {
    // whatever level is on screen, playing it, editing it or just on its page
    GJGameLevel* focusedLevel();
    std::optional<std::string_view> sceneName();

    matjson::Value gameInfo(int fps, std::string_view scene);
    matjson::Value playerInfo();
    matjson::Value iconInfo();
    matjson::Value levelInfo(GJGameLevel* level);
    matjson::Value runInfo(PlayLayer* layer, Tracker const& tracker, int decimals);
}
