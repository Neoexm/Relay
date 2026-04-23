#include "State.hpp"
#include "Icons.hpp"
#include "Text.hpp"

#include <Geode/loader/Loader.hpp>

#include <array>
#include <cmath>

using namespace geode::prelude;

namespace relay {
    namespace {
        std::string hexColor(int index) {
            auto hex = cc3bToHexString(GameManager::get()->colorForIdx(index));
            return hex.starts_with('#') ? hex : "#" + hex;
        }

        std::string_view levelType(GJGameLevel* level) {
            switch (level->m_levelType) {
                case GJLevelType::Main: return "main";
                case GJLevelType::Editor: return "editor";
                default: return "online";
            }
        }

        std::string_view difficultyName(GJGameLevel* level) {
            if (level->m_autoLevel) return "auto";
            if (level->m_demon.value() > 0) {
                switch (level->m_demonDifficulty) {
                    case 3: return "easy demon";
                    case 4: return "medium demon";
                    case 5: return "insane demon";
                    case 6: return "extreme demon";
                    default: return "hard demon";
                }
            }

            // main levels store this differently because of course they do
            auto difficulty = level->m_levelType == GJLevelType::Main
                ? static_cast<int>(level->m_difficulty)
                : level->getAverageDifficulty();
            switch (difficulty) {
                case 1: return "easy";
                case 2: return "normal";
                case 3: return "hard";
                case 4: return "harder";
                case 5: return "insane";
                case 6: return "hard demon";
                case 7: return "easy demon";
                case 8: return "medium demon";
                case 9: return "insane demon";
                case 10: return "extreme demon";
                default: return "na";
            }
        }

        std::string_view ratingName(GJGameLevel* level) {
            switch (level->m_isEpic) {
                case 3: return "mythic";
                case 2: return "legendary";
                case 1: return "epic";
                default: break;
            }
            if (level->m_featured > 0) return "featured";
            if (level->m_stars.value() > 0) return "rated";
            return "none";
        }

        std::string_view lengthName(int length) {
            constexpr std::array<std::string_view, 6> names = {"tiny", "short", "medium", "long", "xl", "platformer"};
            if (length < 0 || length >= static_cast<int>(names.size())) return "";
            return names[length];
        }

        matjson::Value songInfo(GJGameLevel* level) {
            if (level->m_songID > 0) {
                auto song = MusicDownloadManager::sharedState()->getSongInfoObject(level->m_songID);
                return matjson::makeObject({
                    {"id", level->m_songID},
                    {"name", song ? song->m_songName : std::string()},
                    {"artist", song ? song->m_artistName : std::string()},
                    {"custom", true},
                });
            }

            auto track = level->m_audioTrack;
            return matjson::makeObject({
                {"id", track},
                {"name", LevelTools::getAudioTitle(track)},
                {"artist", LevelTools::nameForArtist(LevelTools::artistForAudio(track))},
                {"custom", false},
            });
        }

        std::string_view modeName(PlayerObject* player, bool platformer) {
            if (player->m_isShip) return platformer ? "jetpack" : "ship";
            if (player->m_isBall) return "ball";
            if (player->m_isBird) return "ufo";
            if (player->m_isDart) return "wave";
            if (player->m_isRobot) return "robot";
            if (player->m_isSpider) return "spider";
            if (player->m_isSwing) return "swing";
            return "cube";
        }

        std::string_view speedName(float speed) {
            // speeds are 0.7, 0.9, 1.1, 1.3 and 1.6 internally. dont ask
            if (speed < 0.8f) return "0.5x";
            if (speed < 1.0f) return "1x";
            if (speed < 1.2f) return "2x";
            if (speed < 1.45f) return "3x";
            return "4x";
        }

        // what run looks like outside a level, the keys have to stay the same so files and overlays dont break
        matjson::Value emptyRun(int decimals) {
            return matjson::makeObject({
                {"active", false},
                {"attempt", 0},
                {"percent", percentValue(0.0, decimals)},
                {"progress", 0.0},
                {"from", percentValue(0.0, decimals)},
                {"time", 0.0},
                {"practice", false},
                {"startpos", false},
                {"paused", false},
                {"dead", false},
                {"complete", false},
                {"checkpoints", 0},
                {"jumps", 0},
                {"clicks", 0},
                {"cps", 0},
                {"maxCps", 0},
                {"mode", "cube"},
                {"speed", "1x"},
                {"mini", false},
                {"upsideDown", false},
                {"dual", false},
                {"platformer", false},
            });
        }
    }

    GJGameLevel* focusedLevel() {
        if (auto layer = PlayLayer::get()) return layer->m_level;
        if (auto editor = LevelEditorLayer::get()) return editor->m_level;

        auto scene = CCDirector::get()->getRunningScene();
        if (!scene) return nullptr;
        if (auto info = scene->getChildByType<LevelInfoLayer>(0)) return info->m_level;
        if (auto edit = scene->getChildByType<EditLevelLayer>(0)) return edit->m_level;
        return nullptr;
    }

    std::optional<std::string_view> sceneName() {
        if (PlayLayer::get()) return "level";
        if (LevelEditorLayer::get()) return "editor";

        auto scene = CCDirector::get()->getRunningScene();
        if (!scene) return "loading";
        // mid transition, keep the old one till its done
        if (typeinfo_cast<CCTransitionScene*>(scene)) return std::nullopt;

        if (scene->getChildByType<LevelInfoLayer>(0)) return "level-info";
        if (scene->getChildByType<EditLevelLayer>(0)) return "edit-level";
        if (scene->getChildByType<MenuLayer>(0)) return "menu";
        if (scene->getChildByType<LevelSelectLayer>(0)) return "main-levels";
        if (scene->getChildByType<LevelBrowserLayer>(0)) return "browser";
        if (scene->getChildByType<GJGarageLayer>(0)) return "garage";
        if (scene->getChildByType<CreatorLayer>(0)) return "creator";
        return "other";
    }

    matjson::Value gameInfo(int fps, std::string_view scene) {
        return matjson::makeObject({
            {"version", Loader::get()->getGameVersion()},
            {"geode", Loader::get()->getVersion().toVString()},
            {"mod", Mod::get()->getVersion().toVString()},
            {"scene", scene},
            {"fps", fps},
        });
    }

    matjson::Value playerInfo() {
        auto gameManager = GameManager::get();
        auto stats = GameStatsManager::get();
        // stat ids are strings for some reason
        auto stat = [&](char const* key) {
            return stats->getStat(key);
        };

        return matjson::makeObject({
            {"name", gameManager->m_playerName},
            {"userId", gameManager->m_playerUserID.value()},
            {"accountId", GJAccountManager::get()->m_accountID},
            {"stars", stat("6")},
            {"moons", stat("28")},
            {"diamonds", stat("13")},
            {"orbs", stat("14")},
            {"totalOrbs", stat("22")},
            {"secretCoins", stat("8")},
            {"userCoins", stat("12")},
            {"demons", stat("5")},
            {"mainLevels", stat("3")},
            {"onlineLevels", stat("4")},
            {"dailies", stat("15")},
            {"mapPacks", stat("7")},
            {"jumps", stat("1")},
            {"attempts", stat("2")},
            {"likedLevels", stat("10")},
            {"ratedLevels", stat("11")},
            {"playersDestroyed", stat("9")},
        });
    }

    matjson::Value iconInfo() {
        auto gameManager = GameManager::get();
        auto icons = matjson::Value::object();
        icons.set("version", Icons::get().version());
        for (auto const& [name, type] : Icons::types) {
            icons.set(name, gameManager->activeIconForType(type));
        }

        auto color1 = gameManager->m_playerColor.value();
        auto color2 = gameManager->m_playerColor2.value();
        auto glowColor = gameManager->m_playerGlowColor.value();
        icons.set("color1", hexColor(color1));
        icons.set("color2", hexColor(color2));
        icons.set("glowColor", hexColor(glowColor));
        icons.set("color1Id", color1);
        icons.set("color2Id", color2);
        icons.set("glowColorId", glowColor);
        icons.set("glow", gameManager->m_playerGlow);
        icons.set("trail", gameManager->m_playerStreak.value());
        icons.set("shipFire", gameManager->m_playerShipFire.value());
        icons.set("deathEffect", gameManager->m_playerDeathEffect.value());
        return icons;
    }

    matjson::Value levelInfo(GJGameLevel* level) {
        if (!level) return matjson::Value::object();

        auto isMain = level->m_levelType == GJLevelType::Main;
        auto platformer = level->isPlatformer();

        return matjson::makeObject({
            {"id", level->m_levelID.value()},
            {"name", level->m_levelName},
            {"author", isMain ? std::string("RobTop") : level->m_creatorName},
            {"description", level->getUnpackedLevelDescription()},
            {"type", levelType(level)},
            {"difficulty", difficultyName(level)},
            {"stars", level->m_stars.value()},
            {"rating", ratingName(level)},
            {"length", lengthName(level->m_levelLength)},
            {"platformer", platformer},
            {"twoPlayer", level->m_twoPlayerMode},
            {"objects", level->m_objectCount.value()},
            {"coins", level->m_coins},
            {"coinsVerified", level->m_coinsVerified.value() > 0},
            {"coinsCollected", GameStatsManager::get()->getCollectedCoinsForLevel(level)},
            {"downloads", level->m_downloads},
            {"likes", level->m_likes - level->m_dislikes},
            {"version", level->m_levelVersion},
            {"daily", level->m_dailyID.value() > 0},
            {"song", songInfo(level)},
            {"best", level->m_normalPercent.value()},
            {"practiceBest", level->m_practicePercent},
            {"attempts", level->m_attempts.value()},
            {"practiceAttempts", level->m_practiceAttempts},
            {"jumps", level->m_jumps.value()},
            {"clicks", level->m_clicks.value()},
            {"completions", level->m_completions},
            {"bestTime", platformer ? roundTo(level->m_bestTime / 1000.0, 3) : 0.0},
            {"bestPoints", level->m_bestPoints},
            {"playtime", level->m_totalPlayTime},
        });
    }

    matjson::Value runInfo(PlayLayer* layer, Tracker const& tracker, int decimals) {
        if (!layer || !layer->m_player1) return emptyRun(decimals);

        auto player = layer->m_player1;
        auto const& attempt = tracker.attempt();

        double percent = layer->getCurrentPercent();
        if (!std::isfinite(percent)) percent = 0.0;

        int checkpoints = layer->m_checkpointArray ? static_cast<int>(layer->m_checkpointArray->count()) : 0;

        return matjson::makeObject({
            {"active", true},
            {"attempt", layer->m_attempts},
            {"percent", percentValue(percent, decimals)},
            {"progress", roundTo(std::clamp(percent, 0.0, 100.0) / 100.0, 4)},
            {"from", percentValue(attempt.from, decimals)},
            {"time", roundTo(layer->m_attemptTime, 2)},
            {"practice", layer->m_isPracticeMode},
            {"startpos", layer->m_startPosObject != nullptr},
            {"paused", layer->m_isPaused},
            {"dead", player->m_isDead},
            {"complete", layer->m_hasCompletedLevel},
            {"checkpoints", checkpoints},
            {"jumps", attempt.jumps},
            {"clicks", attempt.clicks},
            {"cps", tracker.clicksPerSecond()},
            {"maxCps", attempt.maxCps},
            {"mode", modeName(player, layer->m_isPlatformer)},
            {"speed", speedName(player->m_playerSpeed)},
            {"mini", player->m_vehicleSize < 1.f},
            {"upsideDown", player->m_isUpsideDown},
            {"dual", layer->m_gameState.m_isDualMode},
            {"platformer", layer->m_isPlatformer},
        });
    }
}
