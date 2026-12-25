#include <catch2/catch_test_macros.hpp>

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "schema/codec.hpp"
#include "schema/machine.hpp"
#include "schema/machine_identity.hpp"
#include "schema/machine_join.hpp"
#include "util/base64.hpp"
#include "util/global.hpp"

using namespace lazycode::schema;
namespace j = lazycode::schema::machine::join;
namespace ident = lazycode::schema::machine::identity;
namespace mach = lazycode::schema::machine;
namespace fs = std::filesystem;

namespace {

using OrderedJson = nlohmann::ordered_json;

std::vector<uint8_t> bytes(size_t size, uint8_t fill) { return std::vector<uint8_t>(size, fill); }

std::string base64url(const std::vector<uint8_t> &value) { return lazycode::util::bytesToBase64Url(value); }

OrderedJson url(const std::string &value) {
  OrderedJson out = OrderedJson::object();
  out["type"] = "url";
  out["url"] = value;
  return out;
}

j::Value value() {
  return j::Value{1,
                  bytes(32, 1),
                  bytes(32, 2),
                  1767225600000LL,
                  {mach::Reach{"https://home.example"}}};
}

std::string encodeRaw(const std::function<void(OrderedJson &)> &overrides = {}) {
  const j::Value sample = value();
  OrderedJson wire = OrderedJson::object();
  wire["v"] = 1;
  wire["home"] = base64url(sample.home);
  wire["secret"] = base64url(sample.secret);
  wire["expires"] = sample.expires;
  OrderedJson reach = OrderedJson::array();
  reach.push_back(url("https://home.example"));
  wire["reach"] = std::move(reach);
  if (overrides) overrides(wire);
  const std::string text = wire.dump();
  return std::string(j::PREFIX) +
         lazycode::util::bytesToBase64Url(
             std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(text.data()), text.size()));
}

struct TempDir {
  fs::path path;

  TempDir() {
    std::string pattern = (fs::temp_directory_path() / "lazycode-machine-identity-XXXXXX").string();
    std::vector<char> buffer(pattern.begin(), pattern.end());
    buffer.push_back('\0');
    const char *created = ::mkdtemp(buffer.data());
    REQUIRE(created != nullptr);
    path = created;
  }
  TempDir(const TempDir &) = delete;
  TempDir &operator=(const TempDir &) = delete;
  ~TempDir() {
    std::error_code error;
    fs::remove_all(path, error);
  }
};

lazycode::util::GlobalService globalAt(const fs::path &directory) {
  lazycode::util::GlobalService global;
  global.home = directory.string();
  global.data = directory.string();
  global.cache = directory.string();
  global.config = directory.string();
  global.state = directory.string();
  global.tmp = directory.string();
  global.bin = directory.string();
  global.log = directory.string();
  global.repos = directory.string();
  return global;
}

void writeBytes(const fs::path &file, const std::vector<uint8_t> &data) {
  fs::create_directories(file.parent_path());
  std::ofstream output(file, std::ios::binary | std::ios::trunc);
  output.write(reinterpret_cast<const char *>(data.data()), static_cast<std::streamsize>(data.size()));
}

std::vector<uint8_t> readBytes(const fs::path &file) {
  std::ifstream input(file, std::ios::binary);
  return std::vector<uint8_t>(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

std::vector<uint8_t> messageBytes() { return std::vector<uint8_t>{'h', 'e', 'l', 'l', 'o'}; }

}  // namespace

TEST_CASE("encodes and decodes its fields") {
  const std::string literal =
      "ocjoin_eyJ2IjoxLCJob21lIjoiQVFFQkFRRUJBUUVCQVFFQkFRRUJBUUVCQVFFQkFRRUJBUUVCQVFFQkFRRSIsInNlY3JldCI6IkFnSUNBZ0lDQWdJQ0FnSUNBZ0lDQWdJQ0FnSUNBZ0lDQWdJQ0FnSUNBZ0kiLCJleHBpcmVzIjoxNzY3MjI1NjAwMDAwLCJyZWFjaCI6W3sidHlwZSI6InVybCIsInVybCI6Imh0dHBzOi8vaG9tZS5leGFtcGxlIn1dfQ";
  REQUIRE(j::encode(value()) == literal);
  const auto decoded = j::decode(literal);
  REQUIRE(decoded.has_value());
  REQUIRE(*decoded == value());
}

TEST_CASE("rejects a wrong prefix") {
  const std::string literal =
      "ocjoin_eyJ2IjoxLCJob21lIjoiQVFFQkFRRUJBUUVCQVFFQkFRRUJBUUVCQVFFQkFRRUJBUUVCQVFFQkFRRSIsInNlY3JldCI6IkFnSUNBZ0lDQWdJQ0FnSUNBZ0lDQWdJQ0FnSUNBZ0lDQWdJQ0FnSUNBZ0kiLCJleHBpcmVzIjoxNzY3MjI1NjAwMDAwLCJyZWFjaCI6W3sidHlwZSI6InVybCIsInVybCI6Imh0dHBzOi8vaG9tZS5leGFtcGxlIn1dfQ";
  std::string wrong = literal;
  wrong.replace(0, std::string(j::PREFIX).size(), "opencode_");
  REQUIRE_FALSE(j::decode(wrong).has_value());
}

TEST_CASE("rejects a wrong version, key length or secret length") {
  REQUIRE_FALSE(j::decode(encodeRaw([](OrderedJson &wire) { wire["v"] = 2; })).has_value());
  REQUIRE_FALSE(j::decode(encodeRaw([](OrderedJson &wire) { wire["home"] = base64url(bytes(31, 1)); })).has_value());
  REQUIRE_FALSE(j::decode(encodeRaw([](OrderedJson &wire) { wire["secret"] = base64url(bytes(33, 2)); })).has_value());
  REQUIRE_FALSE(j::decode(encodeRaw([](OrderedJson &wire) { wire["expires"] = "soon"; })).has_value());
}

TEST_CASE("rejects a string longer than 4096 characters before decoding") {
  const std::string longJoin =
      encodeRaw([](OrderedJson &wire) {
        OrderedJson reach = OrderedJson::array();
        reach.push_back(url("https://home.example/" + std::string(4000, 'a')));
        wire["reach"] = std::move(reach);
      });
  REQUIRE(longJoin.size() > 4096);
  REQUIRE_FALSE(j::decode(longJoin).has_value());
}

TEST_CASE("rejects base64url that is not canonical") {
  REQUIRE_FALSE(j::decode(encodeRaw() + "=").has_value());
}

TEST_CASE("rejects an expiry that is not a non-negative safe integer") {
  for (const int64_t expires : {int64_t{-1}, int64_t{9007199254740992LL}}) {
    REQUIRE_FALSE(j::decode(encodeRaw([expires](OrderedJson &wire) { wire["expires"] = expires; })).has_value());
  }
  REQUIRE_FALSE(j::decode(encodeRaw([](OrderedJson &wire) { wire["expires"] = 1.5; })).has_value());
  REQUIRE_FALSE(j::decode(encodeRaw([](OrderedJson &wire) { wire["expires"] = "soon"; })).has_value());
}

TEST_CASE("drops a reach entry this worker cannot use and keeps the ones it can") {
  const std::string raw = encodeRaw([](OrderedJson &wire) {
    OrderedJson reach = OrderedJson::array();
    OrderedJson carrier = OrderedJson::object();
    carrier["type"] = "carrier";
    carrier["band"] = "x";
    reach.push_back(std::move(carrier));
    reach.push_back(url("https://home.example"));
    wire["reach"] = std::move(reach);
  });
  const auto decoded = j::decode(raw);
  REQUIRE(decoded.has_value());
  REQUIRE(decoded->reach == std::vector<mach::InviteReach>{mach::Reach{"https://home.example"}});
}

TEST_CASE("keeps an iroh entry after the URLs, and round-trips it") {
  const std::vector<mach::InviteReach> reach{mach::Reach{"https://home.example"}, mach::IrohReach{std::nullopt}};
  const auto raw = encodeRaw([](OrderedJson &wire) {
    OrderedJson entries = OrderedJson::array();
    entries.push_back(url("https://home.example"));
    OrderedJson iroh = OrderedJson::object();
    iroh["type"] = "iroh";
    entries.push_back(std::move(iroh));
    wire["reach"] = std::move(entries);
  });
  const auto decoded = j::decode(raw);
  REQUIRE(decoded.has_value());
  REQUIRE(decoded->reach == reach);

  j::Value encodedValue = value();
  encodedValue.reach = reach;
  const auto roundTrip = j::decode(j::encode(encodedValue));
  REQUIRE(roundTrip.has_value());
  REQUIRE(roundTrip->reach == reach);
}

TEST_CASE("round-trips optional custom relays on an iroh entry and omits the field when absent") {
  const std::vector<mach::InviteReach> custom{
      mach::Reach{"https://home.example"},
      mach::IrohReach{std::vector<std::string>{"https://relay.example"}}};
  j::Value customValue = value();
  customValue.reach = custom;
  const std::string encoded = j::encode(customValue);
  const auto decoded = j::decode(encoded);
  REQUIRE(decoded.has_value());
  REQUIRE(decoded->reach == custom);

  const std::vector<mach::InviteReach> plain{mach::Reach{"https://home.example"}, mach::IrohReach{std::nullopt}};
  j::Value plainValue = value();
  plainValue.reach = plain;
  const std::string plainJoin = j::encode(plainValue);
  const auto plainBytes = lazycode::util::base64UrlToBytes(
      std::string_view(plainJoin).substr(j::PREFIX.size()));
  REQUIRE(plainBytes.has_value());
  const std::string plainJson(plainBytes->begin(), plainBytes->end());
  REQUIRE(plainJson.find("relays") == std::string::npos);

  for (const char *bad :
       {"https://relay.example:abc", "https://%zz", "https://?x", "https://relay.example "}) {
    const std::string raw = encodeRaw([bad](OrderedJson &wire) {
      OrderedJson entries = OrderedJson::array();
      entries.push_back(url("https://home.example"));
      OrderedJson iroh = OrderedJson::object();
      iroh["type"] = "iroh";
      iroh["relays"] = OrderedJson::array({bad});
      entries.push_back(std::move(iroh));
      wire["reach"] = std::move(entries);
    });
    const auto dropped = j::decode(raw);
    REQUIRE(dropped.has_value());
    REQUIRE(dropped->reach == std::vector<mach::InviteReach>{mach::Reach{"https://home.example"}});
  }
}

TEST_CASE("makes a key only from a 32-byte seed") {
  REQUIRE(ident::fromSeed(bytes(32, 1)).publicKey.size() == 32);
  for (const size_t size : {size_t{31}, size_t{33}, size_t{64}}) {
    REQUIRE_THROWS_AS(ident::fromSeed(bytes(size, 1)), std::range_error);
  }
}

TEST_CASE("verifies only a 32-byte key and a 64-byte signature") {
  const ident::Key key = ident::fromSeed(bytes(32, 1));
  const std::vector<uint8_t> message = messageBytes();
  const std::vector<uint8_t> signature = key.sign(message);
  REQUIRE(ident::verify(key.publicKey, message, signature));
  for (const size_t size : {size_t{31}, size_t{33}, size_t{64}}) {
    std::vector<uint8_t> resized(size, 0);
    const size_t copied = std::min<size_t>(size, 32);
    std::copy_n(key.publicKey.begin(), copied, resized.begin());
    REQUIRE_FALSE(ident::verify(resized, message, signature));
  }
  for (const size_t size : {size_t{31}, size_t{33}, size_t{65}}) {
    std::vector<uint8_t> resized(size, 0);
    const size_t copied = std::min<size_t>(size, 64);
    std::copy_n(signature.begin(), copied, resized.begin());
    REQUIRE_FALSE(ident::verify(key.publicKey, message, resized));
  }
}

TEST_CASE("creates the home key on first use, keeps it across a rebuild, and signs with it") {
  TempDir tmp;
  const fs::path directory = tmp.path / "state";
  const fs::path file = directory / "machine" / "home-key";
  const lazycode::util::GlobalService global = globalAt(directory);

  const auto firstResult = ident::node(global).publicKey();
  REQUIRE(firstResult.hasValue());
  const std::vector<uint8_t> first = firstResult.value();
  struct stat info {};
  REQUIRE(::stat(file.c_str(), &info) == 0);
  REQUIRE(info.st_size == 32);
  REQUIRE((info.st_mode & 0777) == 0600);

  const auto secondResult = ident::node(global).publicKey();
  REQUIRE(secondResult.hasValue());
  REQUIRE(secondResult.value() == first);

  const std::vector<uint8_t> message = messageBytes();
  const auto signedResult = ident::node(global).sign(message);
  REQUIRE(signedResult.hasValue());
  REQUIRE(ident::verify(first, message, signedResult.value()));
}

TEST_CASE("fails an unusable key file without replacing it") {
  TempDir tmp;
  const fs::path directory = tmp.path / "state";
  const fs::path file = directory / "machine" / "home-key";
  writeBytes(file, bytes(31, 1));

  const auto result = ident::node(globalAt(directory)).publicKey();
  REQUIRE_FALSE(result.hasValue());
  REQUIRE(result.error().file == file.string());
  REQUIRE(result.error().message().find("expected a 32-byte key, found 31 bytes") != std::string::npos);
  REQUIRE(readBytes(file) == bytes(31, 1));
}

TEST_CASE("refuses a key file other users can read and leaves it alone") {
  TempDir tmp;
  const fs::path directory = tmp.path / "state";
  const fs::path file = directory / "machine" / "home-key";
  writeBytes(file, bytes(32, 3));
  REQUIRE(::chmod(file.c_str(), 0644) == 0);

  const auto result = ident::node(globalAt(directory)).publicKey();
  REQUIRE_FALSE(result.hasValue());
  REQUIRE(result.error().message().find("chmod 600 " + file.string()) != std::string::npos);
  REQUIRE(readBytes(file) == bytes(32, 3));
  struct stat info {};
  REQUIRE(::stat(file.c_str(), &info) == 0);
  REQUIRE((info.st_mode & 0777) == 0644);
}

TEST_CASE("loads again after a failed load once the key file is fixed, without a rebuild") {
  TempDir tmp;
  const fs::path directory = tmp.path / "state";
  const fs::path file = directory / "machine" / "home-key";
  writeBytes(file, bytes(31, 1));

  const ident::Interface service = ident::node(globalAt(directory));
  const auto broken = service.publicKey();
  REQUIRE_FALSE(broken.hasValue());

  writeBytes(file, bytes(32, 4));
  REQUIRE(::chmod(file.c_str(), 0600) == 0);
  const auto fixed = service.publicKey();
  REQUIRE(fixed.hasValue());

  const auto rebuilt = ident::node(globalAt(directory)).publicKey();
  REQUIRE(rebuilt.hasValue());
  REQUIRE(fixed.value() == rebuilt.value());
  REQUIRE(service.seed().value() == bytes(32, 4));
}

TEST_CASE("Identity kv stores and validates a base64url seed") {
  std::map<std::string, Json> table;
  ident::Kv store;
  store.get = [&table](const std::string &key) -> std::optional<Json> {
    const auto found = table.find(key);
    if (found == table.end()) return std::nullopt;
    return found->second;
  };
  store.set = [&table](const std::string &key, const Json &value) { table[key] = value; };

  const auto created = ident::kv(store).publicKey();
  REQUIRE(created.hasValue());
  REQUIRE(table.count(std::string(ident::KV_KEY)) == 1);
  const Json stored = table.at(std::string(ident::KV_KEY));
  REQUIRE(stored.is_string());
  const auto seed = lazycode::util::base64UrlToBytes(stored.get<std::string>());
  REQUIRE(seed.has_value());
  REQUIRE(seed->size() == 32);
  REQUIRE(ident::kv(store).publicKey().value() == created.value());

  table[std::string(ident::KV_KEY)] = 123;
  const auto wrongType = ident::kv(store).publicKey();
  REQUIRE_FALSE(wrongType.hasValue());
  REQUIRE(wrongType.error().reason == "stored home key is not a string");

  table[std::string(ident::KV_KEY)] = "not-a-key";
  const auto wrongSeed = ident::kv(store).publicKey();
  REQUIRE_FALSE(wrongSeed.hasValue());
  REQUIRE(wrongSeed.error().reason == "expected a 32-byte base64url key");
}

TEST_CASE("InvalidKey round-trips its tagged wire shape") {
  const ident::InvalidKey error{"C:\\key", "expected a 32-byte key, found 31 bytes"};
  const Json encoded = encode(error);
  REQUIRE(encoded["_tag"] == "Identity.InvalidKey");
  REQUIRE_FALSE(encoded.contains("message"));
  const auto decoded = decode<ident::InvalidKey>(encoded);
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value() == error);
  REQUIRE(error.message() ==
          "Cannot use the home key at C:\\key: expected a 32-byte key, found 31 bytes. Every paired machine trusts "
          "this key, so it is never replaced.");
}
