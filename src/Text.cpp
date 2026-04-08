#include "Text.hpp"

#include <Geode/utils/general.hpp>
#include <Geode/utils/string.hpp>
#include <fmt/format.h>

#include <algorithm>
#include <cmath>

using namespace geode::prelude;

namespace relay {
    void flatten(matjson::Value const& value, std::string const& prefix, FlatState& out) {
        if (!value.isObject()) {
            out[prefix] = value;
            return;
        }
        for (auto const& [key, child] : value) {
            flatten(child, prefix.empty() ? key : prefix + "." + key, out);
        }
    }

    matjson::Value const* findPath(matjson::Value const& root, std::string_view path) {
        // level.name and level/name both work
        auto current = &root;
        for (auto const& part : utils::string::split(utils::string::replace(std::string(path), "/", "."), '.')) {
            if (part.empty()) continue;

            if (current->isObject()) {
                auto child = current->get(part);
                if (!child) return nullptr;
                current = &child.unwrap();
            }
            else if (current->isArray()) {
                auto index = utils::numFromString<size_t>(part);
                if (!index) return nullptr;
                auto child = current->get(index.unwrap());
                if (!child) return nullptr;
                current = &child.unwrap();
            }
            else {
                return nullptr;
            }
        }
        return current;
    }

    std::string toText(matjson::Value const& value) {
        if (value.isNull()) return "";
        if (value.isString()) return value.asString().unwrap();
        if (value.isBool()) return value.asBool().unwrap() ? "true" : "false";
        if (value.isNumber()) {
            if (value.isExactlyInt()) return fmt::to_string(value.asInt().unwrap());
            return fmt::to_string(value.asDouble().unwrap());
        }
        if (value.isArray()) {
            // one line per item so lists work in text sources
            std::string text;
            for (auto const& item : value) {
                if (!text.empty()) text += '\n';
                text += item.isObject() && item.contains("label") ? toText(item["label"]) : toText(item);
            }
            return text;
        }
        return value.dump(matjson::NO_INDENTATION);
    }

    double floorTo(double value, int decimals) {
        auto scale = std::pow(10.0, decimals);
        // the 1e-6 is because 0.29 * 100 is 28.999999 and floors to 28. floats are fun
        return std::floor(value * scale + 1e-6) / scale;
    }

    double roundTo(double value, int decimals) {
        auto scale = std::pow(10.0, decimals);
        return std::round(value * scale) / scale;
    }

    matjson::Value percentValue(double percent, int decimals) {
        if (!std::isfinite(percent)) percent = 0.0;
        auto value = floorTo(std::clamp(percent, 0.0, 100.0), decimals);
        if (decimals <= 0) return static_cast<int>(value);
        return value;
    }
}
