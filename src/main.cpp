#include "Feed.hpp"
#include "Files.hpp"
#include "Icons.hpp"
#include "Server.hpp"
#include "Tracker.hpp"

#include <Geode/Geode.hpp>
#include <Geode/loader/GameEvent.hpp>
#include <Geode/loader/IPC.hpp>
#include <Geode/loader/SettingV3.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/file.hpp>
#include <Geode/utils/web.hpp>
#include <arc/runtime/Runtime.hpp>

using namespace geode::prelude;

$on_mod(Loaded) {
    // the server doesnt work without this, something about arc looking for the runtime in our dll instead of geodes
    // idk why it works but fuck it
    arc::setGlobalRuntime(&async::runtime());
}

$on_game(Loaded) {
    relay::Icons::get().render();
    relay::Feed::get().start();
    relay::Server::get().restart();
    relay::Files::get().restart();

    listenForAllSettingChanges([](std::string_view key, std::shared_ptr<SettingV3>) {
        if (key == "server-enabled" || key == "port" || key == "allow-lan") {
            relay::Server::get().restart();
        }
        else if (key.starts_with("files-")) {
            relay::Files::get().restart();
        }
        else if (key == "icon-size") {
            relay::Icons::get().render();
        }
        else {
            relay::Feed::get().refresh();
        }
    });

    ButtonSettingPressedEventV3(Mod::get(), "open-server").listen([](std::string_view) {
        web::openLinkInBrowser(fmt::format("http://127.0.0.1:{}/", relay::Server::get().port()));
    }).leak();

    ButtonSettingPressedEventV3(Mod::get(), "open-folder").listen([](std::string_view) {
        auto folder = Mod::get()->getSettingValue<asp::fs::Path>("files-folder");
        (void) file::createDirectoryAll(folder);
        file::openFolder(folder);
    }).leak();

    ButtonSettingPressedEventV3(Mod::get(), "reset-session").listen([](std::string_view) {
        relay::Tracker::get().resetSession();
    }).leak();

    // lets other mods grab the state over ipc, probably nobody will ever use this lol
    ipc::listen("state", [](matjson::Value const&) {
        return relay::Feed::get().state();
    });
}
