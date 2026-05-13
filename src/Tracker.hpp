#pragma once

#include <Geode/Geode.hpp>

#include <chrono>
#include <deque>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace relay {
    struct Run {
        double from = 0.0;
        double to = 0.0;
        int attempt = 0;
    };

    struct Attempt {
        int number = 0;
        double from = 0.0;
        int jumps = 0;
        int clicks = 0;
        int maxCps = 0;
        bool fromStartPos = false;
        bool practice = false;
        bool over = true;

        // in physics ticks, for noclip accuracy
        int ticks = 0;
        int hitTicks = 0;
        int noclipDeaths = 0;
        double firstNoclipDeath = 0.0;
    };

    struct Session {
        int attempts = 0;
        int deaths = 0;
        int completions = 0;
        double best = 0.0;
        double playtime = 0.0;
        std::optional<Run> longest;
        std::deque<Run> recent;
    };

    std::string levelKey(GJGameLevel* level);

    class Tracker {
    public:
        static Tracker& get();

        void levelEntering(GJGameLevel* level);
        void startPosAdded(StartPosObject* object);
        void attemptStarted(PlayLayer* layer);
        void playerDied(PlayLayer* layer);
        void playerHitWithNoclip();
        void tickFinished(PlayLayer* layer);
        void playerJumped();
        void buttonPressed();
        void levelCompleted(PlayLayer* layer);
        void levelExited(PlayLayer* layer);

        void addPlaytime(double seconds);
        void resetSession();

        Attempt const& attempt() const;
        int clicksPerSecond() const;
        double noclipAccuracy() const;

        matjson::Value startPosInfo(PlayLayer* layer, int decimals) const;
        matjson::Value noclipInfo(PlayLayer* layer, int decimals) const;
        matjson::Value sessionInfo(GJGameLevel* level, int decimals) const;
        matjson::Value runsInfo(GJGameLevel* level, int decimals) const;

    private:
        using Clock = std::chrono::steady_clock;

        void finishAttempt(PlayLayer* layer, bool completed);
        void checkBest(GJGameLevel* level);
        void saveRun(GJGameLevel* level, Run const& run);
        Session& session(GJGameLevel* level);

        std::unordered_map<std::string, Session> m_sessions;
        std::vector<geode::Ref<StartPosObject>> m_startPositions;
        std::deque<Clock::time_point> m_presses;

        Attempt m_attempt;
        int m_knownBest = 0;
        bool m_hitThisTick = false;
        bool m_hitLastTick = false;
        bool m_noclipOn = false;
    };
}
