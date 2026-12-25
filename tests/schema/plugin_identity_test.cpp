#include <catch2/catch_test_macros.hpp>

#include <string>

#include "schema/plugin_identity.hpp"

using namespace lazycode::schema;

TEST_CASE("renders the model identity block after the agent prompt content") {
  CHECK(plugin_identity::identity(plugin_identity::Model{
            .name = "Muse Spark",
            .ref = model::Ref{.id = "meta/muse-spark-1.1", .providerID = "test", .variant = std::nullopt},
        }) == "# Your Model\n- Name: Muse Spark\n- Provider ID: test\n- Model ID: meta/muse-spark-1.1");
}

TEST_CASE("uses the fallback model name and reference independently") {
  CHECK(plugin_identity::identity(plugin_identity::Model{
            .name = "unknown-model",
            .ref = model::Ref{.id = "unknown-model", .providerID = "test", .variant = std::nullopt},
        }) == "# Your Model\n- Name: unknown-model\n- Provider ID: test\n- Model ID: unknown-model");

  CHECK(plugin_identity::identity(plugin_identity::Model{
            .name = "Provider Display",
            .ref = model::Ref{.id = "model-id", .providerID = "provider-id", .variant = std::string("high")},
        }) == "# Your Model\n- Name: Provider Display\n- Provider ID: provider-id\n- Model ID: model-id");
}
