#include "WebSocket.hpp"

#include <Geode/utils/base64.hpp>

#include <Windows.h>
#include <bcrypt.h>

#include <array>

#pragma comment(lib, "bcrypt.lib")

namespace relay::ws {
    namespace {
        constexpr std::string_view handshakeGuid = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
        constexpr uint64_t maxPayload = 64 * 1024;
    }

    // the handshake needs sha1, windows already has it so just use that
    // todo: this needs something else if relay ever goes to android or mac
    std::string acceptKey(std::string_view key) {
        auto input = std::string(key) + std::string(handshakeGuid);
        std::array<uint8_t, 20> digest{};

        BCRYPT_ALG_HANDLE algorithm = nullptr;
        BCRYPT_HASH_HANDLE hash = nullptr;
        if (BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA1_ALGORITHM, nullptr, 0))) {
            if (BCRYPT_SUCCESS(BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0))) {
                BCryptHashData(hash, reinterpret_cast<PUCHAR>(input.data()), static_cast<ULONG>(input.size()), 0);
                BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0);
                BCryptDestroyHash(hash);
            }
            BCryptCloseAlgorithmProvider(algorithm, 0);
        }

        return geode::utils::base64::encode(digest, geode::utils::base64::Base64Variant::Normal);
    }

    std::string encode(Opcode opcode, std::string_view payload) {
        std::string frame;
        frame.reserve(payload.size() + 10);
        frame += static_cast<char>(0x80 | static_cast<uint8_t>(opcode));

        auto size = static_cast<uint64_t>(payload.size());
        if (size < 126) {
            frame += static_cast<char>(size);
        }
        else if (size <= 0xFFFF) {
            frame += static_cast<char>(126);
            frame += static_cast<char>(size >> 8);
            frame += static_cast<char>(size & 0xFF);
        }
        else {
            frame += static_cast<char>(127);
            for (int shift = 56; shift >= 0; shift -= 8) {
                frame += static_cast<char>((size >> shift) & 0xFF);
            }
        }

        frame += payload;
        return frame;
    }

    ReadResult read(std::string& buffer, Frame& frame) {
        auto byteAt = [&](size_t index) {
            return static_cast<uint8_t>(buffer[index]);
        };

        if (buffer.size() < 2) return ReadResult::Incomplete;
        // clients always mask, if its not masked somethings off
        if (!(byteAt(1) & 0x80)) return ReadResult::Invalid;
        // no extensions get agreed on in the handshake so the rsv bits have to be 0
        if (byteAt(0) & 0x70) return ReadResult::Invalid;

        auto opcode = byteAt(0) & 0x0F;
        bool control = opcode >= 0x8;
        if ((opcode > 0x2 && opcode < 0x8) || opcode > 0xA) return ReadResult::Invalid;

        uint64_t length = byteAt(1) & 0x7F;
        size_t offset = 2;
        if (length == 126) {
            if (buffer.size() < 4) return ReadResult::Incomplete;
            length = byteAt(2) << 8 | byteAt(3);
            offset = 4;
        }
        else if (length == 127) {
            if (buffer.size() < 10) return ReadResult::Incomplete;
            length = 0;
            for (size_t index = 2; index < 10; ++index) {
                length = length << 8 | byteAt(index);
            }
            offset = 10;
        }

        if (length > maxPayload) return ReadResult::Invalid;
        // pings, pongs and closes cant be split up or go over 125 bytes
        if (control && (!(byteAt(0) & 0x80) || length > 125)) return ReadResult::Invalid;
        if (opcode == 0x8 && length == 1) return ReadResult::Invalid;
        if (buffer.size() < offset + 4 + length) return ReadResult::Incomplete;

        std::array<uint8_t, 4> mask = {byteAt(offset), byteAt(offset + 1), byteAt(offset + 2), byteAt(offset + 3)};
        offset += 4;

        frame.opcode = static_cast<Opcode>(opcode);
        frame.payload = buffer.substr(offset, length);
        for (size_t index = 0; index < frame.payload.size(); ++index) {
            frame.payload[index] = static_cast<char>(frame.payload[index] ^ mask[index % 4]);
        }

        buffer.erase(0, offset + length);
        return ReadResult::Done;
    }
}
