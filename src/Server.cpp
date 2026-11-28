#include "Server.hpp"
#include "Feed.hpp"
#include "Http.hpp"
#include "Icons.hpp"
#include "Text.hpp"
#include "WebSocket.hpp"

#include <Geode/Geode.hpp>
#include <Geode/ui/Notification.hpp>
#include <arc/future/Select.hpp>
#include <arc/net/TcpListener.hpp>
#include <arc/net/TcpStream.hpp>
#include <arc/time/Sleep.hpp>
#include <arc/time/Timeout.hpp>

using namespace geode::prelude;
using asp::time::Duration;

namespace relay {
    namespace {
        constexpr size_t maxHeadSize = 16 * 1024;

        constexpr std::string_view indexText =
            "relay\n"
            "\n"
            "/state                everything as json\n"
            "/state/<path>         one value, like /state/level.name or /state/run.percent\n"
            "/ws                   websocket, sends the state, then updates and events as they happen\n"
            "/events               the same as server sent events\n"
            "/icon/<name>.png      cube, ship, ball, ufo, wave, robot, spider, swing, jetpack or current\n";

        struct Head {
            std::string text;
            std::string rest;
        };

        arc::Future<std::optional<Head>> readHead(arc::TcpStream& stream) {
            std::string buffer;
            char chunk[2048];

            while (buffer.size() < maxHeadSize) {
                auto received = co_await arc::timeout(Duration::fromSecs(10), stream.receive(chunk, sizeof(chunk)));
                if (received.isErr()) co_return std::nullopt;

                auto count = std::move(received).unwrap();
                if (count.isErr() || count.unwrap() == 0) co_return std::nullopt;
                buffer.append(chunk, count.unwrap());

                auto end = buffer.find("\r\n\r\n");
                if (end != std::string::npos) {
                    if (end + 4 > maxHeadSize) co_return std::nullopt;
                    co_return Head{buffer.substr(0, end + 4), buffer.substr(end + 4)};
                }
            }
            co_return std::nullopt;
        }

        arc::Future<bool> send(arc::TcpStream& stream, std::string data) {
            auto sent = co_await arc::timeout(Duration::fromSecs(10), stream.sendAll(data.data(), data.size()));
            co_return sent.isOk() && sent.unwrap().isOk();
        }

        std::string eventFrame(Message const& message) {
            return fmt::format("event: {}\ndata: {}\n\n", message.type, message.data);
        }

        std::string socketFrame(Message const& message) {
            return ws::encode(ws::Opcode::Text, fmt::format(R"({{"type":"{}","data":{}}})", message.type, message.data));
        }

        arc::Future<> streamEvents(arc::TcpStream& stream) {
            auto [initial, receiver] = Feed::get().subscribe();

            auto head = std::string(
                "HTTP/1.1 200 OK\r\n"
                "Content-Type: text/event-stream\r\n"
                "Cache-Control: no-store\r\n"
                "Access-Control-Allow-Origin: *\r\n"
                "Connection: keep-alive\r\n"
                "\r\n"
                "retry: 1000\n\n"
            );
            if (!co_await send(stream, head + eventFrame(*initial))) co_return;

            while (true) {
                auto next = co_await arc::timeout(Duration::fromSecs(15), receiver.recv());
                if (next.isErr()) {
                    // nothing happened for a while, send a comment line so dead connections get noticed
                    if (!co_await send(stream, ": ping\n\n")) break;
                    continue;
                }

                auto message = std::move(next).unwrap();
                if (message.isErr()) break;
                if (!co_await send(stream, eventFrame(*message.unwrap()))) break;
            }
        }

        arc::Future<bool> handleFrames(arc::TcpStream& stream, std::string& buffer) {
            while (true) {
                ws::Frame frame;
                auto result = ws::read(buffer, frame);
                if (result == ws::ReadResult::Incomplete) co_return true;
                if (result == ws::ReadResult::Invalid) co_return false;

                if (frame.opcode == ws::Opcode::Ping) {
                    if (!co_await send(stream, ws::encode(ws::Opcode::Pong, frame.payload))) co_return false;
                }
                else if (frame.opcode == ws::Opcode::Close) {
                    co_await send(stream, ws::encode(ws::Opcode::Close, frame.payload.substr(0, 2)));
                    co_return false;
                }
                // dont care about anything else clients send, its one way
            }
        }

        arc::Future<> streamWebSocket(arc::TcpStream& stream, std::string key, std::string buffer) {
            auto [initial, receiver] = Feed::get().subscribe();

            auto handshake = fmt::format(
                "HTTP/1.1 101 Switching Protocols\r\n"
                "Upgrade: websocket\r\n"
                "Connection: Upgrade\r\n"
                "Sec-WebSocket-Accept: {}\r\n"
                "\r\n",
                ws::acceptKey(key)
            );
            if (!co_await send(stream, handshake + socketFrame(*initial))) co_return;
            if (!co_await handleFrames(stream, buffer)) co_return;

            char chunk[2048];
            while (true) {
                std::optional<MessagePtr> outgoing;
                size_t received = 0;
                bool closed = false;
                bool idle = false;

                co_await arc::select(
                    arc::selectee(receiver.recv(), [&](auto result) {
                        if (result.isOk()) outgoing = std::move(result).unwrap();
                        else closed = true;
                    }),
                    arc::selectee(stream.receive(chunk, sizeof(chunk)), [&](auto result) {
                        if (result.isOk() && result.unwrap() > 0) received = result.unwrap();
                        else closed = true;
                    }),
                    arc::selectee(arc::sleep(Duration::fromSecs(20)), [&] {
                        idle = true;
                    })
                );

                if (closed) break;
                if (outgoing && !co_await send(stream, socketFrame(**outgoing))) break;
                if (idle && !co_await send(stream, ws::encode(ws::Opcode::Ping, ""))) break;
                if (received > 0) {
                    buffer.append(chunk, received);
                    if (!co_await handleFrames(stream, buffer)) break;
                }
            }
        }

        arc::Future<> handleClient(arc::TcpStream stream) {
            (void) stream.setNoDelay(true);

            auto head = co_await readHead(stream);
            if (!head) co_return;

            auto request = http::parseRequest(head->text);
            if (!request) {
                co_await send(stream, http::response(400, "text/plain", "bad request"));
                co_return;
            }
            if (request->method == "OPTIONS") {
                co_await send(stream, http::response(204, "text/plain", ""));
                co_return;
            }
            if (request->method != "GET" && request->method != "HEAD") {
                co_await send(stream, http::response(405, "text/plain", "only GET and HEAD work here"));
                co_return;
            }

            auto const& path = request->path;
            auto withBody = request->method == "GET";
            // log::debug("{} {}", request->method, path);

            // these two stream forever, HEAD doesnt make sense for them
            if ((path == "/ws" || path == "/events") && !withBody) {
                co_await send(stream, http::response(405, "text/plain", "", false));
                co_return;
            }

            if (path == "/ws") {
                auto key = request->header("sec-websocket-key");
                if (key.empty() || utils::string::toLower(std::string(request->header("upgrade"))) != "websocket") {
                    co_await send(stream, http::response(400, "text/plain", "this is a websocket, connect with ws://"));
                    co_return;
                }
                co_await streamWebSocket(stream, std::string(key), std::move(head->rest));
                co_return;
            }

            if (path == "/events") {
                co_await streamEvents(stream);
                co_return;
            }

            if (path == "/") {
                co_await send(stream, http::response(200, "text/plain; charset=utf-8", indexText, withBody));
                co_return;
            }

            if (path == "/state") {
                auto json = Feed::get().state().dump();
                co_await send(stream, http::response(200, "application/json; charset=utf-8", json, withBody));
                co_return;
            }

            if (path.starts_with("/state/")) {
                auto state = Feed::get().state();
                auto value = findPath(state, std::string_view(path).substr(7));
                if (!value) {
                    co_await send(stream, http::response(404, "text/plain", "nothing at that path", withBody));
                }
                else if (value->isObject()) {
                    co_await send(stream, http::response(200, "application/json; charset=utf-8", value->dump(), withBody));
                }
                else {
                    co_await send(stream, http::response(200, "text/plain; charset=utf-8", toText(*value), withBody));
                }
                co_return;
            }

            if (path.starts_with("/icon/") && path.ends_with(".png")) {
                // cut off /icon/ and .png
                auto name = path.substr(6, path.size() - 10);
                if (name == "current") {
                    auto state = Feed::get().state();
                    auto mode = findPath(state, "run.mode");
                    name = mode ? toText(*mode) : "cube";
                }

                if (auto image = Icons::get().image(name)) {
                    auto body = std::string_view(reinterpret_cast<char const*>(image->data()), image->size());
                    co_await send(stream, http::response(200, "image/png", body, withBody));
                    co_return;
                }
            }

            co_await send(stream, http::response(404, "text/plain", "not found", withBody));
        }

        arc::Future<> listen(std::string address) {
            auto bound = co_await arc::TcpListener::bind(address);
            for (int retry = 0; bound.isErr() && retry < 10; ++retry) {
                // the old listener takes a sec to let go of the port after a restart
                co_await arc::sleep(Duration::fromMillis(200));
                bound = co_await arc::TcpListener::bind(address);
            }
            if (bound.isErr()) {
                auto error = fmt::format("{}", bound.unwrapErr());
                log::error("couldn't start the server on {}: {}", address, error);
                queueInMainThread([address] {
                    Notification::create(fmt::format("Relay couldn't use {}", address), NotificationIcon::Error)->show();
                });
                co_return;
            }

            auto listener = std::move(bound).unwrap();
            log::info("listening on {}", address);

            while (true) {
                auto accepted = co_await listener.accept();
                if (accepted.isErr()) {
                    log::warn("couldn't accept a connection: {}", accepted.unwrapErr());
                    co_await arc::sleep(Duration::fromMillis(100));
                    continue;
                }

                auto [stream, peer] = std::move(accepted).unwrap();
                async::spawn(handleClient(std::move(stream))).detach();
            }
        }
    }

    Server& Server::get() {
        static auto instance = new Server();
        return *instance;
    }

    void Server::restart() {
        m_listener.cancel();
        // kick everyone, otherwise they stay stuck on the old server
        Feed::get().disconnectAll();

        if (!Mod::get()->getSettingValue<bool>("server-enabled")) return;

        m_port = static_cast<int>(Mod::get()->getSettingValue<int64_t>("port"));
        auto host = Mod::get()->getSettingValue<bool>("allow-lan") ? "0.0.0.0" : "127.0.0.1";
        m_listener.spawn("relay server", listen(fmt::format("{}:{}", host, m_port)), [] {});
    }

    int Server::port() const {
        return m_port;
    }
}
