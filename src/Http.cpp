#include "Http.hpp"

#include <Geode/utils/string.hpp>
#include <fmt/format.h>

#include <charconv>

using namespace geode::prelude;

namespace relay::http {
    namespace {
        std::string_view statusText(int status) {
            switch (status) {
                case 200: return "OK";
                case 204: return "No Content";
                case 400: return "Bad Request";
                case 404: return "Not Found";
                case 405: return "Method Not Allowed";
                default: return "Internal Server Error";
            }
        }
    }

    std::string_view Request::header(std::string const& name) const {
        auto found = headers.find(name);
        return found == headers.end() ? std::string_view() : std::string_view(found->second);
    }

    std::string decodePath(std::string_view path) {
        std::string result;
        for (size_t index = 0; index < path.size(); index++) {
            // %2E and friends, anything thats not two hex digits after the % stays as it is
            if (path[index] == '%' && index + 2 < path.size()) {
                unsigned int byte = 0;
                auto digits = path.substr(index + 1, 2);
                auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), byte, 16);
                if (error == std::errc() && end == digits.data() + digits.size()) {
                    result += static_cast<char>(byte);
                    index += 2;
                    continue;
                }
            }
            result += path[index];
        }
        return result;
    }

    std::optional<Request> parseRequest(std::string_view head) {
        auto lines = utils::string::split(head, "\r\n");
        if (lines.empty()) return std::nullopt;

        // GET /state HTTP/1.1
        auto requestLine = utils::string::split(lines[0], ' ');
        if (requestLine.size() < 3) return std::nullopt;

        Request request;
        request.method = requestLine[0];
        // query strings get thrown away, theyre only ever cache busters like ?t=123 anyway
        auto const& target = requestLine[1];
        request.path = decodePath(std::string_view(target).substr(0, target.find('?')));
        if (request.method.empty() || !request.path.starts_with('/')) return std::nullopt;

        for (size_t index = 1; index < lines.size(); index++) {
            auto colon = lines[index].find(':');
            if (colon == std::string::npos) continue;
            auto name = utils::string::toLower(utils::string::trim(lines[index].substr(0, colon)));
            request.headers[name] = utils::string::trim(lines[index].substr(colon + 1));
        }
        return request;
    }

    // todo: keep-alive maybe, everything closes after one request rn. its fine for now
    std::string response(int status, std::string_view type, std::string_view body, bool withBody) {
        // the private network one is for chrome, it blocks real websites from talking to localhost without it
        auto text = fmt::format(
            "HTTP/1.1 {} {}\r\n"
            "Content-Type: {}\r\n"
            "Content-Length: {}\r\n"
            "Cache-Control: no-store\r\n"
            "Access-Control-Allow-Origin: *\r\n"
            "Access-Control-Allow-Methods: GET, OPTIONS\r\n"
            "Access-Control-Allow-Headers: *\r\n"
            "Access-Control-Allow-Private-Network: true\r\n"
            "Connection: close\r\n"
            "\r\n",
            status, statusText(status), type, body.size()
        );
        if (withBody) text += body;
        return text;
    }
}
