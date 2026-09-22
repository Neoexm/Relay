#include "Icons.hpp"
#include "Files.hpp"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include <stb_image_write.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <optional>

using namespace geode::prelude;

namespace relay {
    namespace {
        // simpleplayers content size is wrong for robots and spiders, so just measure every sprite in it
        void collectBounds(CCNode* node, float& minX, float& minY, float& maxX, float& maxY) {
            if (!node->isVisible()) return;

            if (auto sprite = typeinfo_cast<CCSprite*>(node)) {
                auto size = sprite->getContentSize();
                if (size.width > 0.f && size.height > 0.f) {
                    auto box = CCRectApplyAffineTransform(CCRect(0.f, 0.f, size.width, size.height), sprite->nodeToWorldTransform());
                    minX = std::min(minX, box.getMinX());
                    minY = std::min(minY, box.getMinY());
                    maxX = std::max(maxX, box.getMaxX());
                    maxY = std::max(maxY, box.getMaxY());
                }
            }

            if (auto children = node->getChildren()) {
                for (auto child : CCArrayExt<CCNode*>(children)) {
                    collectBounds(child, minX, minY, maxX, maxY);
                }
            }
        }

        void appendBytes(void* context, void* data, int size) {
            auto bytes = static_cast<ByteVector*>(context);
            auto start = static_cast<uint8_t*>(data);
            bytes->insert(bytes->end(), start, start + size);
        }

        std::optional<ByteVector> renderIcon(IconType type, int id, ccColor3B primary, ccColor3B secondary, std::optional<ccColor3B> glow, int pixels) {
            auto player = SimplePlayer::create(1);
            if (!player) return std::nullopt;

            player->updatePlayerFrame(id, type);
            player->setColors(primary, secondary);
            if (glow) {
                player->setGlowOutline(*glow);
            }
            else {
                player->disableGlowOutline();
            }

            // its not in a scene so world space is just the players own space here
            float minX = FLT_MAX, minY = FLT_MAX, maxX = -FLT_MAX, maxY = -FLT_MAX;
            collectBounds(player, minX, minY, maxX, maxY);
            if (minX >= maxX || minY >= maxY) return std::nullopt;

            // render textures take points not pixels, without the scale factor the pngs come out the wrong size
            auto canvas = std::max(1, static_cast<int>(std::lround(pixels / CCDirector::get()->getContentScaleFactor())));
            auto scale = canvas * 0.92f / std::max(maxX - minX, maxY - minY);
            auto center = ccp((minX + maxX) / 2.f, (minY + maxY) / 2.f);
            player->setScale(scale);
            player->setPosition(ccp(canvas / 2.f, canvas / 2.f) - center * scale);

            auto texture = CCRenderTexture::create(canvas, canvas, kCCTexture2DPixelFormat_RGBA8888);
            if (!texture) return std::nullopt;
            texture->beginWithClear(0.f, 0.f, 0.f, 0.f);
            player->visit();
            texture->end();

            auto image = texture->newCCImage(true);
            if (!image) return std::nullopt;

            int width = image->getWidth();
            int height = image->getHeight();
            std::vector<uint8_t> pixelData(image->getData(), image->getData() + static_cast<size_t>(width) * height * 4);
            image->release();

            // edges came out dark without this, render textures are premultiplied and pngs arent
            for (size_t index = 0; index < pixelData.size(); index += 4) {
                auto alpha = pixelData[index + 3];
                if (alpha == 0 || alpha == 255) continue;
                for (size_t channel = 0; channel < 3; ++channel) {
                    pixelData[index + channel] = static_cast<uint8_t>(std::min(255, pixelData[index + channel] * 255 / alpha));
                }
            }

            ByteVector png;
            if (!stbi_write_png_to_func(appendBytes, &png, width, height, 4, pixelData.data(), width * 4)) {
                return std::nullopt;
            }
            return png;
        }
    }

    Icons& Icons::get() {
        static auto instance = new Icons();
        return *instance;
    }

    std::vector<int> Icons::currentKit() const {
        auto gameManager = GameManager::get();
        std::vector<int> kit;
        for (auto const& [name, type] : types) {
            kit.push_back(gameManager->activeIconForType(type));
        }
        kit.push_back(gameManager->m_playerColor.value());
        kit.push_back(gameManager->m_playerColor2.value());
        kit.push_back(gameManager->m_playerGlowColor.value());
        kit.push_back(gameManager->m_playerGlow);
        kit.push_back(static_cast<int>(Mod::get()->getSettingValue<int64_t>("icon-size")));
        return kit;
    }

    void Icons::render() {
        auto gameManager = GameManager::get();
        auto size = static_cast<int>(Mod::get()->getSettingValue<int64_t>("icon-size"));
        auto primary = gameManager->colorForIdx(gameManager->m_playerColor.value());
        auto secondary = gameManager->colorForIdx(gameManager->m_playerColor2.value());

        std::optional<ccColor3B> glow;
        if (gameManager->m_playerGlow) {
            glow = gameManager->colorForIdx(gameManager->m_playerGlowColor.value());
        }

        std::unordered_map<std::string, Image> images;
        for (auto const& [name, type] : types) {
            auto png = renderIcon(type, gameManager->activeIconForType(type), primary, secondary, glow, size);
            if (png) {
                images[std::string(name)] = std::make_shared<ByteVector const>(std::move(*png));
            }
            else {
                log::warn("couldn't render the {} icon", name);
            }
        }

        {
            std::lock_guard lock(m_mutex);
            m_images = std::move(images);
        }
        m_kit = this->currentKit();
        m_version++;

        Files::get().writeIcons();
    }

    void Icons::renderIfChanged() {
        if (this->currentKit() != m_kit) {
            this->render();
        }
    }

    int Icons::version() const {
        return m_version;
    }

    Image Icons::image(std::string_view name) const {
        std::lock_guard lock(m_mutex);
        auto found = m_images.find(std::string(name));
        return found == m_images.end() ? nullptr : found->second;
    }

    std::vector<std::pair<std::string, Image>> Icons::images() const {
        std::lock_guard lock(m_mutex);
        return {m_images.begin(), m_images.end()};
    }
}
