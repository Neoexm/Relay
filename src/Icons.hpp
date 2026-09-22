#pragma once

#include <Geode/Geode.hpp>

#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace relay {
    using Image = std::shared_ptr<geode::ByteVector const>;

    class Icons {
    public:
        static constexpr std::array<std::pair<std::string_view, IconType>, 9> types = {{
            {"cube", IconType::Cube},
            {"ship", IconType::Ship},
            {"ball", IconType::Ball},
            {"ufo", IconType::Ufo},
            {"wave", IconType::Wave},
            {"robot", IconType::Robot},
            {"spider", IconType::Spider},
            {"swing", IconType::Swing},
            {"jetpack", IconType::Jetpack},
        }};

        static Icons& get();

        void render();
        void renderIfChanged();
        int version() const;

        Image image(std::string_view name) const;
        std::vector<std::pair<std::string, Image>> images() const;

    private:
        std::vector<int> currentKit() const;

        mutable std::mutex m_mutex;
        std::unordered_map<std::string, Image> m_images;
        std::vector<int> m_kit;
        std::atomic<int> m_version = 0;
    };
}
