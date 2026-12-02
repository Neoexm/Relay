#include "Feed.hpp"
#include "Files.hpp"
#include "Icons.hpp"
#include "State.hpp"
#include "Tracker.hpp"

#include <algorithm>
#include <cmath>

using namespace geode::prelude;

namespace relay {
    Feed& Feed::get() {
        static auto instance = new Feed();
        return *instance;
    }

    void Feed::start() {
        auto now = Clock::now();
        m_lastRefresh = now;
        m_fpsStart = now;
        CCDirector::get()->getScheduler()->scheduleUpdateForTarget(this, 0, false);
    }

    void Feed::update(float) {
        auto now = Clock::now();

        m_frames++;
        if (now - m_fpsStart >= std::chrono::milliseconds(500)) {
            auto seconds = std::chrono::duration<double>(now - m_fpsStart).count();
            m_fps = static_cast<int>(std::lround(m_frames / seconds));
            m_frames = 0;
            m_fpsStart = now;
        }

        if (now - m_lastRefresh < m_interval) {
            return;
        }

        Tracker::get().addPlaytime(std::chrono::duration<double>(now - m_lastRefresh).count());
        m_lastRefresh = now;

        if (now - m_lastSlowRefresh >= std::chrono::seconds(1)) {
            m_lastSlowRefresh = now;
            Icons::get().renderIfChanged();
            m_player = playerInfo();
            m_icons = iconInfo();
        }

        this->refresh();

        auto rate = std::max<int64_t>(Mod::get()->getSettingValue<int64_t>("update-rate"), 1);
        m_interval = std::chrono::duration<double>(1.0 / rate);
        // no point going fast in menus
        if (!PlayLayer::get()) {
            m_interval = std::max(m_interval, std::chrono::duration<double>(0.25));
        }
    }

    void Feed::refresh() {
        auto layer = PlayLayer::get();
        if (auto level = focusedLevel()) {
            m_level = level;
        }
        if (auto scene = sceneName()) {
            m_scene = *scene;
        }

        auto decimals = static_cast<int>(Mod::get()->getSettingValue<int64_t>("percent-decimals"));
        auto& tracker = Tracker::get();

        this->publish(matjson::makeObject({
            {"game", gameInfo(m_fps, m_scene)},
            {"player", m_player},
            {"icons", m_icons},
            {"level", levelInfo(m_level)},
            {"run", runInfo(layer, tracker, decimals)},
            {"startpos", tracker.startPosInfo(layer, decimals)},
            {"noclip", tracker.noclipInfo(layer, decimals)},
            {"session", tracker.sessionInfo(m_level, decimals)},
            {"runs", tracker.runsInfo(m_level, decimals)},
        }));
    }

    void Feed::publish(matjson::Value state) {
        FlatState flat;
        flatten(state, "", flat);

        auto changes = matjson::Value::object();
        for (auto const& [key, value] : flat) {
            auto previous = m_flat.find(key);
            if (previous == m_flat.end() || previous->second != value) {
                changes.set(key, value);
            }
        }
        for (auto const& [key, value] : m_flat) {
            if (!flat.contains(key)) {
                changes.set(key, nullptr);
            }
        }
        m_flat = std::move(flat);

        {
            std::lock_guard lock(m_mutex);
            m_state = std::move(state);
            if (changes.size() > 0) {
                this->broadcast("update", changes.dump(matjson::NO_INDENTATION));
            }
        }
        if (changes.size() > 0) {
            Files::get().write(changes);
        }
    }

    void Feed::emit(std::string type, matjson::Value const& data) {
        std::lock_guard lock(m_mutex);
        this->broadcast(std::move(type), data.dump(matjson::NO_INDENTATION));
    }

    void Feed::broadcast(std::string type, std::string data) {
        auto message = std::make_shared<Message const>(Message{std::move(type), std::move(data)});
        // full queue means the client stopped reading, drop it and the connection closes itself
        std::erase_if(m_subscribers, [&](auto const& subscriber) {
            return subscriber.trySend(message).isErr();
        });
    }

    matjson::Value Feed::state() const {
        std::lock_guard lock(m_mutex);
        return m_state;
    }

    std::pair<MessagePtr, arc::mpsc::Receiver<MessagePtr>> Feed::subscribe() {
        auto channel = arc::mpsc::channel<MessagePtr>(512);

        std::lock_guard lock(m_mutex);
        m_subscribers.push_back(std::move(channel.tx));
        auto initial = std::make_shared<Message const>(Message{"state", m_state.dump(matjson::NO_INDENTATION)});
        return {std::move(initial), std::move(channel.rx)};
    }

    void Feed::disconnectAll() {
        std::lock_guard lock(m_mutex);
        m_subscribers.clear();
    }
}
