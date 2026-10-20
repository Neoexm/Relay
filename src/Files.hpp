#pragma once

#include "Icons.hpp"

#include <Geode/Geode.hpp>
#include <Geode/utils/async.hpp>

#include <map>
#include <mutex>
#include <string>

namespace relay {
    class Files {
    public:
        static Files& get();

        void restart();
        void write(matjson::Value const& changes);
        void writeIcons();

    private:
        arc::Future<> run();

        std::mutex m_mutex;
        bool m_enabled = false;
        bool m_icons = false;
        bool m_stateChanged = false;
        asp::fs::Path m_folder;
        std::string m_mode = "cube";
        std::map<std::string, std::string> m_texts;
        std::map<std::string, Image> m_images;

        geode::async::TaskHolder<void> m_writer;
    };
}
