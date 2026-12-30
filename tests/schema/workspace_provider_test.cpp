#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "schema/machine_identity.hpp"
#include "schema/workspace_driver.hpp"
#include "schema/workspace_provider.hpp"
#include "util/media.hpp"

namespace {

using namespace lazycode::schema::workspace;
using WorkspaceID = lazycode::schema::workspace::ID;
namespace machine = lazycode::schema::machine;
namespace util = lazycode::util;
namespace provider = lazycode::schema::workspace::provider;
namespace driver = lazycode::schema::workspace::driver;
using lazycode::Result;
using lazycode::schema::Json;
using lazycode::schema::machine::identity::InvalidKey;

struct FakeDriver final : provider::Driver {};

provider::Interface fakeProvider() {
  provider::Interface value;
  value.create = [](const provider::CreateInput &input) {
    return Result<provider::Created, provider::Error>::ok(provider::Created{Binding{{"name", input.workspaceID}}});
  };
  value.connect = [](const provider::ConnectInput &) {
    return Result<std::shared_ptr<provider::Driver>, provider::Error>::ok(std::make_shared<FakeDriver>());
  };
  value.suspendForIdle = [](const provider::SuspendInput &) { return Result<void, provider::Error>::ok(); };
  value.destroy = [](const provider::DestroyInput &) { return Result<void, provider::Error>::ok(); };
  return value;
}

driver::Interface legacyDriver() {
  driver::Interface value;
  value.create = [](const driver::CreateInput &input) {
    return Result<driver::Created, driver::Error>::ok(driver::Created{Binding{{"name", input.workspaceID}}});
  };
  value.connect = [](const driver::ConnectInput &) {
    return Result<std::shared_ptr<provider::Driver>, driver::Error>::ok(std::make_shared<FakeDriver>());
  };
  value.suspendForIdle = [](const driver::SuspendInput &) { return Result<void, driver::Error>::ok(); };
  value.destroy = [](const driver::DestroyInput &) { return Result<void, driver::Error>::ok(); };
  return value;
}

provider::HostIdentity hostIdentity(const machine::identity::Key &key) {
  return provider::HostIdentity{
      [&key]() { return Result<std::vector<uint8_t>, InvalidKey>::ok(key.publicKey); },
      [&key](std::span<const uint8_t> bytes) {
        return Result<std::vector<uint8_t>, InvalidKey>::ok(key.sign(bytes));
      },
  };
}

bool probeIdentity(const driver::IdentityService &identity, const std::vector<uint8_t> &payload,
                   std::optional<InvalidKey> &seedError) {
  const auto seed = identity.seed();
  if (seed.hasValue()) return false;
  seedError = seed.error();
  const auto pub = identity.publicKey();
  if (!pub.hasValue()) return false;
  const auto signature = identity.sign(payload);
  if (!signature.hasValue()) return false;
  return machine::identity::verify(pub.value(), payload, signature.value());
}

}  // namespace

TEST_CASE("rejects unregistered workspace providers", "[schema][workspace-provider]") {
  const auto registry = driver::registry({{"fake", legacyDriver()}});
  for (const char *name : {"missing", "constructor", "toString", "__proto__"}) {
    const auto found = registry.get(name);
    REQUIRE_FALSE(found.hasValue());
    CHECK(found.error() == driver::ProviderNotFound{name});
  }
}

TEST_CASE("provider registry resolves only exact own keys", "[schema][workspace-provider]") {
  auto source = fakeProvider();
  bool called = false;
  source.create = [&called](const provider::CreateInput &input) {
    called = true;
    return Result<provider::Created, provider::Error>::ok(provider::Created{Binding{{"name", input.workspaceID}}});
  };
  const auto registry = provider::registry({{"fake", source}});
  const auto found = registry.get("fake");
  REQUIRE(found.hasValue());
  const auto created = found.value().create(provider::CreateInput{WorkspaceID{"wrk_test"}, {}});
  REQUIRE(created.hasValue());
  CHECK(called);
  CHECK(created.value().binding == Binding{{"name", Json("wrk_test")}});

  const auto missing = registry.get("other");
  REQUIRE_FALSE(missing.hasValue());
  CHECK(missing.error() == provider::ProviderNotFound{"other"});
}

TEST_CASE("provider define preserves every callback", "[schema][workspace-provider]") {
  auto source = fakeProvider();
  std::vector<std::string> calls;
  source.create = [&calls](const provider::CreateInput &input) {
    calls.push_back("create");
    return Result<provider::Created, provider::Error>::ok(provider::Created{Binding{{"name", input.workspaceID}}});
  };
  source.connect = [&calls](const provider::ConnectInput &) {
    calls.push_back("connect");
    return Result<std::shared_ptr<provider::Driver>, provider::Error>::ok(std::make_shared<FakeDriver>());
  };
  source.suspendForIdle = [&calls](const provider::SuspendInput &) {
    calls.push_back("suspendForIdle");
    return Result<void, provider::Error>::ok();
  };
  source.destroy = [&calls](const provider::DestroyInput &) {
    calls.push_back("destroy");
    return Result<void, provider::Error>::ok();
  };
  provider::DriverOptions options;
  options.shell = "sh";
  options.caseInsensitive = true;
  options.path = util::media::PathFlavor(false);
  source.options = options;

  const auto defined = provider::define(source);
  REQUIRE(defined.options.has_value());
  CHECK(defined.options->shell == "sh");
  CHECK(defined.options->caseInsensitive == true);
  CHECK(defined.options->path == util::media::PathFlavor(false));

  const auto created = defined.create(provider::CreateInput{WorkspaceID{"wrk_one"}, {}});
  REQUIRE(created.hasValue());
  const auto connected = defined.connect(provider::ConnectInput{WorkspaceID{"wrk_one"}, Binding{}, {}, {}});
  REQUIRE(connected.hasValue());
  REQUIRE(connected.value() != nullptr);
  const auto suspended = defined.suspendForIdle(provider::SuspendInput{WorkspaceID{"wrk_one"}, Binding{}, {}});
  CHECK(suspended.hasValue());
  const auto destroyed = defined.destroy(provider::DestroyInput{WorkspaceID{"wrk_one"}, std::nullopt});
  CHECK(destroyed.hasValue());
  CHECK(calls == std::vector<std::string>{"create", "connect", "suspendForIdle", "destroy"});
}

TEST_CASE("driver toProvider narrows host identity", "[schema][workspace-provider]") {
  const auto seed = std::vector<uint8_t>(32, 7);
  const auto key = machine::identity::fromSeed(seed);
  const auto host = hostIdentity(key);
  const std::vector<uint8_t> payload{1, 2, 3};

  auto legacy = legacyDriver();
  provider::DriverOptions options;
  options.shell = "sh";
  legacy.options = options;

  std::optional<InvalidKey> createSeedError;
  std::optional<InvalidKey> connectSeedError;
  bool createVerified = false;
  bool connectVerified = false;

  legacy.create = [&](const driver::CreateInput &input) {
    createVerified = probeIdentity(input.identity, payload, createSeedError);
    return Result<driver::Created, driver::Error>::ok(driver::Created{Binding{{"name", input.workspaceID}}});
  };
  legacy.connect = [&](const driver::ConnectInput &input) {
    connectVerified = probeIdentity(input.identity, payload, connectSeedError);
    const auto pub = input.identity.publicKey();
    REQUIRE(pub.hasValue());
    CHECK(pub.value() == key.publicKey);
    return Result<std::shared_ptr<provider::Driver>, driver::Error>::ok(std::make_shared<FakeDriver>());
  };

  const auto converted = driver::toProvider(legacy);
  REQUIRE(converted.options.has_value());
  CHECK(converted.options->shell == "sh");

  const auto created = converted.create(provider::CreateInput{WorkspaceID{"wrk_test"}, host});
  REQUIRE(created.hasValue());
  const auto connected = converted.connect(provider::ConnectInput{WorkspaceID{"wrk_test"}, Binding{}, {}, host});
  REQUIRE(connected.hasValue());
  REQUIRE(connected.value() != nullptr);

  CHECK(createVerified);
  CHECK(connectVerified);
  REQUIRE(createSeedError.has_value());
  REQUIRE(connectSeedError.has_value());
  CHECK(createSeedError->file == "workspace");
  CHECK(createSeedError->reason == "seed is not exposed to workspace drivers");
  CHECK(*createSeedError == InvalidKey{"workspace", "seed is not exposed to workspace drivers"});
  CHECK(*connectSeedError == *createSeedError);
}

TEST_CASE("driver toProvider keeps suspend and destroy bindings", "[schema][workspace-provider]") {
  auto legacy = driver::make(legacyDriver());
  std::optional<Binding> saved;
  std::optional<Binding> destroyed;
  bool destroyHadBinding = true;
  legacy.suspendForIdle = [&](const driver::SuspendInput &input) {
    saved = input.binding;
    auto result = input.saveBinding(input.binding);
    if (!result) return Result<void, driver::Error>::err(result.error());
    return Result<void, driver::Error>::ok();
  };
  legacy.destroy = [&](const driver::DestroyInput &input) {
    destroyHadBinding = input.binding.has_value();
    destroyed = input.binding;
    return Result<void, driver::Error>::ok();
  };

  const auto converted = driver::toProvider(legacy);
  Binding binding{{"generation", 1}};
  bool saveCalled = false;
  const auto savedResult = converted.suspendForIdle(provider::SuspendInput{
      WorkspaceID{"wrk_test"}, binding,
      [&](const Binding &value) {
        saveCalled = value == binding;
        return Result<void, provider::Error>::ok();
      }});
  REQUIRE(savedResult.hasValue());
  CHECK(saveCalled);
  CHECK(saved == std::optional<Binding>(binding));

  const auto destroyedResult = converted.destroy(provider::DestroyInput{WorkspaceID{"wrk_test"}, std::nullopt});
  REQUIRE(destroyedResult.hasValue());
  CHECK_FALSE(destroyHadBinding);
  CHECK_FALSE(destroyed.has_value());
}
