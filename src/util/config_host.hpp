#pragma once

#include <optional>
#include <string>

#include <asio.hpp>

#include "platform/spawner.hpp"
#include "util/result.hpp"

namespace lazycode::util::config_host {

// Windows' default directory, used when the build has no kernel32 FFI bridge.
std::string windowsDirectory();

// The effective user's account name from the user database, never $USER.
std::string userName();

// Reads the Config REG_SZ data from `reg.exe query <key> /v Config` output.
// The value runs to the end of the output, so embedded line breaks are kept
// while trailing whitespace is removed.
std::optional<std::string> parseRegistryConfig(const std::string &output);

// Reads HKLM\SOFTWARE\Policies\opencode\Config through reg.exe, treating exit
// code 1 (missing key or value) as no deployed policy.
asio::awaitable<Result<std::optional<std::string>, std::string>> registryConfig(platform::Spawner &spawner);

}  // namespace lazycode::util::config_host
