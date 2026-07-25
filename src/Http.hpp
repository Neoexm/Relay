#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace relay::http {
    struct Request {
        std::string method;
        std::string path;
        std::unordered_map<std::string, std::string> headers;

        std::string_view header(std::string const& name) const;
    };

    std::optional<Request> parseRequest(std::string_view head);
    std::string response(int status, std::string_view type, std::string_view body, bool withBody = true);
    std::string decodePath(std::string_view path);
}
