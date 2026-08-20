#pragma once

#include <Geode/utils/async.hpp>

namespace relay {
    class Server {
    public:
        static Server& get();

        void restart();
        int port() const;

    private:
        geode::async::TaskHolder<void> m_listener;
        int m_port = 0;
    };
}
