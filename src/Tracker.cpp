#include "Tracker.hpp"
#include "Feed.hpp"
#include "Text.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

using namespace geode::prelude;

namespace relay {
    namespace {
        // max recent runs kept around, the setting only changes how many show
        constexpr size_t keptRuns = 50;

        matjson::Value runValue(Run const& run, int decimals) {
            auto from = percentValue(run.from, decimals);
            auto to = percentValue(run.to, decimals);
            return matjson::makeObject({
                {"from", from},
                {"to", to},
                {"label", fmt::format("{}-{}%", toText(from), toText(to))},
            });
        }

        double runLength(Run const& run) {
            return run.to - run.from;
        }

        double currentPercent(PlayLayer* layer) {
            double percent = layer->getCurrentPercent();
            return std::isfinite(percent) ? std::clamp(percent, 0.0, 100.0) : 0.0;
        }
    }

    std::string levelKey(GJGameLevel* level) {
        switch (level->m_levelType) {
            case GJLevelType::Main: return fmt::format("main-{}", level->m_levelID.value());
            case GJLevelType::Editor: return fmt::format("editor-{}", level->m_levelName);
            default: return fmt::to_string(level->m_levelID.value());
        }
    }

    Tracker& Tracker::get() {
        static auto instance = new Tracker();
        return *instance;
    }

    void Tracker::levelEntering(GJGameLevel* level) {
        m_startPositions.clear();
        m_presses.clear();
        m_attempt = Attempt{};
        m_knownBest = level->m_normalPercent.value();
        m_noclipOn = false;

        Feed::get().emit("level-enter", matjson::makeObject({
            {"id", level->m_levelID.value()},
            {"name", level->m_levelName},
        }));
    }

    void Tracker::startPosAdded(StartPosObject* object) {
        m_startPositions.push_back(object);
    }

    void Tracker::attemptStarted(PlayLayer* layer) {
        this->checkBest(layer->m_level);
        if (!m_attempt.over && m_attempt.number == layer->m_attempts) return;

        m_attempt = Attempt{
            .number = layer->m_attempts,
            .from = currentPercent(layer),
            .fromStartPos = layer->m_startPosObject != nullptr,
            .practice = layer->m_isPracticeMode,
            .over = false,
        };
        m_presses.clear();
        m_hitThisTick = false;
        m_hitLastTick = false;
        m_noclipOn = false;
        this->session(layer->m_level).attempts++;

        auto& feed = Feed::get();
        feed.refresh();
        feed.emit("attempt", matjson::makeObject({
            {"attempt", m_attempt.number},
            {"from", roundTo(m_attempt.from, 2)},
            {"practice", m_attempt.practice},
            {"startpos", m_attempt.fromStartPos},
        }));
    }

    void Tracker::playerDied(PlayLayer* layer) {
        // you actually died so noclip must be off (for now)
        m_noclipOn = false;
        this->finishAttempt(layer, false);
    }

    void Tracker::playerHitWithNoclip() {
        m_hitThisTick = true;
    }

    void Tracker::tickFinished(PlayLayer* layer) {
        bool hit = std::exchange(m_hitThisTick, false);
        if (m_attempt.over || layer->m_hasCompletedLevel || layer->m_levelEndAnimationStarted) return;

        m_attempt.ticks++;
        if (hit) {
            m_attempt.hitTicks++;
            m_noclipOn = true;
        }

        // sitting inside a spike for 10 ticks is still one death, not 10
        bool newDeath = hit && !m_hitLastTick;
        m_hitLastTick = hit;
        if (!newDeath) return;

        m_attempt.noclipDeaths++;
        auto percent = currentPercent(layer);
        // log::debug("noclip death {} at {}", m_attempt.noclipDeaths, percent);
        if (m_attempt.noclipDeaths == 1) {
            m_attempt.firstNoclipDeath = percent;
        }

        Feed::get().emit("noclip-death", matjson::makeObject({
            {"deaths", m_attempt.noclipDeaths},
            {"percent", roundTo(percent, 2)},
        }));
    }

    void Tracker::playerJumped() {
        if (!m_attempt.over) {
            m_attempt.jumps++;
        }
    }

    void Tracker::buttonPressed() {
        if (m_attempt.over) return;

        auto now = Clock::now();
        while (!m_presses.empty() && now - m_presses.front() > std::chrono::seconds(1)) {
            m_presses.pop_front();
        }
        m_presses.push_back(now);

        m_attempt.clicks++;
        m_attempt.maxCps = std::max(m_attempt.maxCps, static_cast<int>(m_presses.size()));
    }

    void Tracker::levelCompleted(PlayLayer* layer) {
        this->finishAttempt(layer, true);
    }

    void Tracker::levelExited(PlayLayer* layer) {
        m_attempt.over = true;
        m_startPositions.clear();

        if (auto saved = Mod::get()->saveData(); !saved) {
            log::warn("couldn't save best runs: {}", saved.unwrapErr());
        }

        Feed::get().emit("level-exit", matjson::makeObject({
            {"id", layer->m_level->m_levelID.value()},
            {"name", layer->m_level->m_levelName},
        }));
    }

    void Tracker::finishAttempt(PlayLayer* layer, bool completed) {
        // dual can kill both players, only count the first
        if (m_attempt.over) return;
        m_attempt.over = true;

        auto level = layer->m_level;
        auto& session = this->session(level);
        auto to = completed ? 100.0 : currentPercent(layer);
        auto legit = !m_attempt.practice && m_attempt.noclipDeaths == 0;
        if (!completed) {
            session.deaths++;
        }
        else if (legit) {
            session.completions++;
        }

        // platformer doesnt really have from-to runs so skip it
        if (legit && !layer->m_isPlatformer) {
            Run run{m_attempt.from, to, m_attempt.number};
            if (!m_attempt.fromStartPos) {
                session.best = std::max(session.best, to);
            }
            if (!session.longest || runLength(run) > runLength(*session.longest)) {
                session.longest = run;
            }
            session.recent.push_front(run);
            if (session.recent.size() > keptRuns) {
                session.recent.pop_back();
            }
            this->saveRun(level, run);
        }

        auto& feed = Feed::get();
        feed.refresh();
        feed.emit(completed ? "complete" : "death", matjson::makeObject({
            {"attempt", m_attempt.number},
            {"from", roundTo(m_attempt.from, 2)},
            {"percent", roundTo(to, 2)},
            {"time", roundTo(layer->m_attemptTime, 2)},
            {"jumps", m_attempt.jumps},
            {"clicks", m_attempt.clicks},
            {"noclipDeaths", m_attempt.noclipDeaths},
            {"practice", m_attempt.practice},
            {"startpos", m_attempt.fromStartPos},
        }));

        this->checkBest(level);
    }

    void Tracker::checkBest(GJGameLevel* level) {
        auto best = level->m_normalPercent.value();
        if (best <= m_knownBest) return;

        auto previous = m_knownBest;
        m_knownBest = best;
        Feed::get().emit("new-best", matjson::makeObject({
            {"percent", best},
            {"previous", previous},
        }));
    }

    void Tracker::saveRun(GJGameLevel* level, Run const& run) {
        // saved as level -> start % -> best end %, so every startpos gets its own best run
        auto& saved = Mod::get()->getSaveContainer();
        if (!saved["best-runs"].isObject()) {
            saved["best-runs"] = matjson::Value::object();
        }
        auto& levels = saved["best-runs"];

        auto key = levelKey(level);
        if (!levels[key].isObject()) {
            levels[key] = matjson::Value::object();
        }
        auto& runs = levels[key];

        auto from = fmt::to_string(static_cast<int>(std::floor(run.from)));
        if (run.to > runs[from].asDouble().unwrapOr(-1.0)) {
            runs[from] = roundTo(run.to, 2);
        }
    }

    Session& Tracker::session(GJGameLevel* level) {
        return m_sessions[levelKey(level)];
    }

    void Tracker::addPlaytime(double seconds) {
        auto layer = PlayLayer::get();
        if (!layer || layer->m_isPaused || layer->m_hasCompletedLevel) return;
        this->session(layer->m_level).playtime += seconds;
    }

    void Tracker::resetSession() {
        m_sessions.clear();
        Feed::get().refresh();
    }

    Attempt const& Tracker::attempt() const {
        return m_attempt;
    }

    int Tracker::clicksPerSecond() const {
        auto cutoff = Clock::now() - std::chrono::seconds(1);
        return static_cast<int>(std::count_if(m_presses.begin(), m_presses.end(), [&](auto time) {
            return time > cutoff;
        }));
    }

    double Tracker::noclipAccuracy() const {
        if (m_attempt.ticks == 0) return 100.0;
        return static_cast<double>(m_attempt.ticks - m_attempt.hitTicks) / m_attempt.ticks * 100.0;
    }

    matjson::Value Tracker::startPosInfo(PlayLayer* layer, int decimals) const {
        auto list = matjson::Value::array();
        int index = 0;
        std::string name;

        if (layer) {
            std::vector<StartPosObject*> sorted;
            for (auto const& object : m_startPositions) {
                sorted.push_back(object.data());
            }
            std::sort(sorted.begin(), sorted.end(), [](StartPosObject* left, StartPosObject* right) {
                return left->getPositionX() < right->getPositionX();
            });

            for (size_t position = 0; position < sorted.size(); ++position) {
                auto object = sorted[position];
                auto objectName = object->m_startSettings ? object->m_startSettings->m_startPosName : std::string();
                auto percent = layer->m_levelLength > 0.f ? object->getPositionX() / layer->m_levelLength * 100.0 : 0.0;
                auto value = percentValue(percent, decimals);

                list.push(matjson::makeObject({
                    {"percent", value},
                    {"name", objectName},
                    {"label", objectName.empty() ? toText(value) + "%" : objectName},
                }));

                if (object == layer->m_startPosObject) {
                    index = static_cast<int>(position) + 1;
                    name = objectName;
                }
            }
        }

        return matjson::makeObject({
            {"active", index > 0},
            {"index", index},
            {"count", static_cast<int>(list.size())},
            {"percent", percentValue(index > 0 ? m_attempt.from : 0.0, decimals)},
            {"name", name},
            {"list", list},
        });
    }

    matjson::Value Tracker::noclipInfo(PlayLayer* layer, int decimals) const {
        // cant ask eclipse or whatever if noclip is on, we only find out once it saves you
        // until then its all blank so nothing shows up in obs
        if (!layer || !m_noclipOn) {
            return matjson::makeObject({
                {"active", false},
                {"deaths", ""},
                {"accuracy", ""},
                {"firstDeath", ""},
            });
        }

        // keeps the last attempts numbers until you respawn
        return matjson::makeObject({
            {"active", true},
            {"deaths", m_attempt.noclipDeaths},
            {"accuracy", roundTo(this->noclipAccuracy(), 2)},
            {"firstDeath", m_attempt.noclipDeaths > 0 ? percentValue(m_attempt.firstNoclipDeath, decimals) : matjson::Value("")},
        });
    }

    matjson::Value Tracker::sessionInfo(GJGameLevel* level, int decimals) const {
        if (!level) return matjson::Value::object();

        static Session const empty;
        auto found = m_sessions.find(levelKey(level));
        auto const& session = found == m_sessions.end() ? empty : found->second;

        return matjson::makeObject({
            {"attempts", session.attempts},
            {"deaths", session.deaths},
            {"completions", session.completions},
            {"best", percentValue(session.best, decimals)},
            {"longest", session.longest ? runValue(*session.longest, decimals) : matjson::makeObject({{"from", 0}, {"to", 0}, {"label", ""}})},
            {"playtime", roundTo(session.playtime, 1)},
        });
    }

    matjson::Value Tracker::runsInfo(GJGameLevel* level, int decimals) const {
        if (!level) return matjson::Value::object();

        auto key = levelKey(level);
        auto bestCount = static_cast<size_t>(Mod::get()->getSettingValue<int64_t>("best-runs"));
        auto recentCount = static_cast<size_t>(Mod::get()->getSettingValue<int64_t>("recent-runs"));

        std::vector<Run> best;
        auto const& saved = Mod::get()->getSaveContainerConst();
        if (auto levels = saved.get("best-runs")) {
            if (auto runs = levels.unwrap().get(key)) {
                for (auto const& [from, to] : runs.unwrap()) {
                    auto start = utils::numFromString<int>(from);
                    auto end = to.asDouble();
                    if (start && end) {
                        best.push_back(Run{static_cast<double>(start.unwrap()), end.unwrap()});
                    }
                }
            }
        }
        std::sort(best.begin(), best.end(), [](Run const& left, Run const& right) {
            return runLength(left) > runLength(right);
        });

        auto bestList = matjson::Value::array();
        for (size_t index = 0; index < best.size() && index < bestCount; ++index) {
            bestList.push(runValue(best[index], decimals));
        }

        auto recentList = matjson::Value::array();
        if (auto found = m_sessions.find(key); found != m_sessions.end()) {
            auto const& recent = found->second.recent;
            for (size_t index = 0; index < recent.size() && index < recentCount; ++index) {
                auto value = runValue(recent[index], decimals);
                value.set("attempt", recent[index].attempt);
                recentList.push(value);
            }
        }

        return matjson::makeObject({
            {"best", bestList},
            {"recent", recentList},
        });
    }
}
