#include "Files.hpp"
#include "Feed.hpp"
#include "Text.hpp"

#include <Geode/utils/file.hpp>
#include <arc/time/Interval.hpp>

#include <utility>

using namespace geode::prelude;

namespace relay {
    Files& Files::get() {
        static auto instance = new Files();
        return *instance;
    }

    void Files::restart() {
        auto enabled = Mod::get()->getSettingValue<bool>("files-enabled");
        {
            std::lock_guard lock(m_mutex);
            m_enabled = enabled;
            m_icons = Mod::get()->getSettingValue<bool>("files-icons");
            m_folder = Mod::get()->getSettingValue<asp::fs::Path>("files-folder");
            m_texts.clear();
            m_images.clear();
        }

        if (!enabled) {
            m_writer.cancel();
            return;
        }

        // write everything once, after that its just whatever changed
        FlatState flat;
        flatten(Feed::get().state(), "", flat);
        auto everything = matjson::Value::object();
        for (auto const& [key, value] : flat) {
            everything.set(key, value);
        }
        this->write(everything);
        this->writeIcons();

        if (!m_writer.isPending()) {
            m_writer.spawn("relay files", this->run(), [] {});
        }
    }

    void Files::write(matjson::Value const& changes) {
        std::lock_guard lock(m_mutex);
        if (!m_enabled) return;

        for (auto const& [key, value] : changes) {
            m_texts[key + ".txt"] = toText(value);

            if (key == "run.mode" && value.isString()) {
                m_mode = value.asString().unwrap();
                if (auto image = Icons::get().image(m_mode); image && m_icons) {
                    m_images["icon.current.png"] = image;
                }
            }
        }
        m_stateChanged = true;
    }

    void Files::writeIcons() {
        std::lock_guard lock(m_mutex);
        if (!m_enabled || !m_icons) return;

        for (auto const& [name, image] : Icons::get().images()) {
            m_images[fmt::format("icon.{}.png", name)] = image;
        }
        if (auto image = Icons::get().image(m_mode)) {
            m_images["icon.current.png"] = image;
        }
    }

    arc::Future<> Files::run() {
        // obs only rereads text files every so often anyway, no point going faster
        auto interval = arc::interval(asp::time::Duration::fromMillis(150));

        while (true) {
            co_await interval.tick();

            std::map<std::string, std::string> texts;
            std::map<std::string, Image> images;
            asp::fs::Path folder;
            bool stateChanged;
            {
                std::lock_guard lock(m_mutex);
                if (m_texts.empty() && m_images.empty() && !m_stateChanged) continue;
                texts.swap(m_texts);
                images.swap(m_images);
                folder = m_folder;
                stateChanged = std::exchange(m_stateChanged, false);
            }
            if (stateChanged) {
                texts["state.json"] = Feed::get().state().dump();
            }

            using Failed = std::pair<std::map<std::string, std::string>, std::map<std::string, Image>>;
            auto failed = co_await async::runtime().spawnBlocking<Failed>([folder, texts = std::move(texts), images = std::move(images)] {
                Failed failed;
                if (auto created = file::createDirectoryAll(folder); !created) {
                    log::warn("couldn't create {}: {}", folder.string(), created.unwrapErr().toString());
                    failed.first = std::move(texts);
                    failed.second = std::move(images);
                    return failed;
                }

                for (auto const& [name, text] : texts) {
                    // fails now and then while obs has the file open
                    if (!file::writeStringSafe(folder / name, text)) {
                        failed.first.emplace(name, text);
                    }
                }
                for (auto const& [name, image] : images) {
                    if (image && !file::writeBinarySafe(folder / name, *image)) {
                        log::warn("couldn't write {}", name);
                        failed.second.emplace(name, image);
                    }
                }
                return failed;
            });

            if (!failed.first.empty() || !failed.second.empty()) {
                std::lock_guard lock(m_mutex);
                for (auto& [name, text] : failed.first) {
                    m_texts.try_emplace(name, std::move(text));
                }
                for (auto& [name, image] : failed.second) {
                    m_images.try_emplace(name, std::move(image));
                }
            }
        }
    }
}
