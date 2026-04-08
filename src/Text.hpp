#pragma once

#include <matjson.hpp>

#include <map>
#include <string>
#include <string_view>

namespace relay {
    using FlatState = std::map<std::string, matjson::Value>;

    // turns nested objects into level.name style keys, arrays stay as is
    void flatten(matjson::Value const& value, std::string const& prefix, FlatState& out);
    matjson::Value const* findPath(matjson::Value const& root, std::string_view path);
    std::string toText(matjson::Value const& value);

    double floorTo(double value, int decimals);
    double roundTo(double value, int decimals);
    matjson::Value percentValue(double percent, int decimals);
}
