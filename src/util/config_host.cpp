#include "util/config_host.hpp"

#include <pwd.h>
#include <unistd.h>

#include <stdexcept>
#include <vector>

#include "util/process.hpp"

namespace lazycode::util::config_host {
namespace {

bool isJsSpace(char32_t codepoint) {
  switch (codepoint) {
    case 0x0009:
    case 0x000A:
    case 0x000B:
    case 0x000C:
    case 0x000D:
    case 0x0020:
    case 0x00A0:
    case 0x1680:
    case 0x2028:
    case 0x2029:
    case 0x202F:
    case 0x205F:
    case 0x3000:
    case 0xFEFF:
      return true;
    default:
      return codepoint >= 0x2000 && codepoint <= 0x200A;
  }
}

// Decodes the UTF-8 code point ending just before `end`, also returning its
// start offset.
char32_t previousCodepoint(const std::string &text, size_t &end) {
  size_t start = end - 1;
  while (start > 0 && (static_cast<unsigned char>(text[start]) & 0xC0) == 0x80) --start;
  const auto lead = static_cast<unsigned char>(text[start]);
  size_t length = 1;
  char32_t value = lead;
  if ((lead & 0xE0) == 0xC0) {
    length = 2;
    value = lead & 0x1F;
  } else if ((lead & 0xF0) == 0xE0) {
    length = 3;
    value = lead & 0x0F;
  } else if ((lead & 0xF8) == 0xF0) {
    length = 4;
    value = lead & 0x07;
  }
  if (start + length > end) {
    end = start;
    return lead;
  }
  for (size_t index = 1; index < length; ++index) {
    value = (value << 6) | (static_cast<unsigned char>(text[start + index]) & 0x3F);
  }
  end = start;
  return value;
}

std::string trimEnd(std::string text) {
  size_t end = text.size();
  while (end > 0) {
    size_t probe = end;
    if (!isJsSpace(previousCodepoint(text, probe))) break;
    end = probe;
  }
  text.resize(end);
  return text;
}

bool parseAt(const std::string &output, size_t start, size_t &valueStart) {
  size_t index = start;
  const size_t spaces = index;
  while (index < output.size() && output[index] == ' ') ++index;
  if (index == spaces) return false;
  if (output.compare(index, 6, "Config") != 0) return false;
  index += 6;
  const size_t middle = index;
  while (index < output.size() && output[index] == ' ') ++index;
  if (index == middle) return false;
  if (output.compare(index, 6, "REG_SZ") != 0) return false;
  index += 6;
  if (index + 4 > output.size()) return false;
  for (size_t offset = 0; offset < 4; ++offset) {
    if (output[index + offset] != ' ') return false;
  }
  valueStart = index + 4;
  return true;
}

}  // namespace

std::string windowsDirectory() { return "C:\\Windows"; }

std::string userName() {
  long size = ::sysconf(_SC_GETPW_R_SIZE_MAX);
  if (size <= 0) size = 16384;
  std::vector<char> buffer(static_cast<size_t>(size));
  struct passwd entry {};
  struct passwd *result = nullptr;
  int status = ::getpwuid_r(::geteuid(), &entry, buffer.data(), buffer.size(), &result);
  while (status == ERANGE) {
    buffer.resize(buffer.size() * 2);
    status = ::getpwuid_r(::geteuid(), &entry, buffer.data(), buffer.size(), &result);
  }
  if (status != 0 || result == nullptr || result->pw_name == nullptr) {
    throw std::runtime_error("cannot determine the effective user's account name");
  }
  return result->pw_name;
}

std::optional<std::string> parseRegistryConfig(const std::string &output) {
  size_t start = 0;
  while (start <= output.size()) {
    size_t valueStart = 0;
    if (parseAt(output, start, valueStart)) return trimEnd(output.substr(valueStart));
    const size_t newline = output.find('\n', start);
    if (newline == std::string::npos) break;
    start = newline + 1;
  }
  return std::nullopt;
}

asio::awaitable<Result<std::optional<std::string>, std::string>> registryConfig(platform::Spawner &spawner) {
  process::AppProcess appProcess(spawner);
  platform::Command command;
  command.command = windowsDirectory() + "\\System32\\reg.exe";
  command.args = {"query", "HKLM\\SOFTWARE\\Policies\\opencode", "/v", "Config", "/reg:64"};
  process::RunOptions options;
  options.timeout = std::chrono::milliseconds(10000);
  auto result = co_await appProcess.run(std::move(command), std::move(options));
  if (!result.hasValue()) {
    co_return Result<std::optional<std::string>, std::string>::err(result.error().what());
  }
  const process::RunResult &run = result.value();
  if (run.exitCode == 1) co_return Result<std::optional<std::string>, std::string>::ok(std::nullopt);
  if (run.exitCode != 0) {
    co_return Result<std::optional<std::string>, std::string>::err(
        "reg.exe exited " + std::to_string(run.exitCode) + (run.stderrText.empty() ? "" : ": " + run.stderrText));
  }
  const auto value = parseRegistryConfig(run.stdoutText);
  if (!value) {
    co_return Result<std::optional<std::string>, std::string>::err("reg.exe returned no Config REG_SZ value");
  }
  co_return Result<std::optional<std::string>, std::string>::ok(*value);
}

}  // namespace lazycode::util::config_host
