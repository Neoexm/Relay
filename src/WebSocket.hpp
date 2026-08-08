#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace relay::ws {
    enum class Opcode : uint8_t {
        Continuation = 0x0,
        Text = 0x1,
        Binary = 0x2,
        Close = 0x8,
        Ping = 0x9,
        Pong = 0xA,
    };

    struct Frame {
        Opcode opcode = Opcode::Text;
        std::string payload;
    };

    enum class ReadResult {
        Incomplete,
        Done,
        Invalid,
    };

    std::string acceptKey(std::string_view key);
    std::string encode(Opcode opcode, std::string_view payload);
    ReadResult read(std::string& buffer, Frame& frame);
}
