#pragma once

#include "Text.hpp"

#include <Geode/Geode.hpp>
#include <arc/sync/mpsc.hpp>

#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace relay {
    struct Message {
        std::string type;
        std::string data;
    };

    using MessagePtr = std::shared_ptr<Message const>;

    class Feed : public cocos2d::CCObject {
    public:
        static Feed& get();

        void start();
        void refresh();
        void emit(std::string type, matjson::Value const& data);

        matjson::Value state() const;
        std::pair<MessagePtr, arc::mpsc::Receiver<MessagePtr>> subscribe();
        void disconnectAll();

        void update(float dt) override;

    private:
        using Clock = std::chrono::steady_clock;

        void publish(matjson::Value state);
        void broadcast(std::string type, std::string data);

        mutable std::mutex m_mutex;
        matjson::Value m_state = matjson::Value::object();
        std::vector<arc::mpsc::Sender<MessagePtr>> m_subscribers;

        FlatState m_flat;
        matjson::Value m_player = matjson::Value::object();
        matjson::Value m_icons = matjson::Value::object();
        geode::Ref<GJGameLevel> m_level;
        std::string m_scene = "loading";

        Clock::time_point m_lastRefresh;
        std::chrono::duration<double> m_interval{0.0};
        Clock::time_point m_lastSlowRefresh;
        Clock::time_point m_fpsStart;
        int m_frames = 0;
        int m_fps = 0;
    };
}
