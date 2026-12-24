#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lazycode::util::pty_protocol {

// Replay can be megabytes; send it in bounded frames.
inline constexpr size_t REPLAY_CHUNK = 64 * 1024;

// One control frame: a 0x00 byte followed by UTF-8 JSON `{"cursor":...}`.
std::vector<uint8_t> metaFrame(int64_t cursor);

std::vector<std::string> chunks(std::string_view data);

// Inbound client frames are UTF-8 text or binary; invalid UTF-8 input is
// dropped (returns nullopt).
std::optional<std::string> decodeInput(std::string_view text);
std::optional<std::string> decodeInput(std::span<const uint8_t> message);

}  // namespace lazycode::util::pty_protocol
