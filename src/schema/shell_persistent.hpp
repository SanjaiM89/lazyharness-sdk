#pragma once

#include <optional>
#include <string_view>

#include <nlohmann/json.hpp>

namespace lazycode::schema::shell_persistent {

// The single definition of a shell job's persistent marker: its field name,
// schema and model-facing wording live here only, so renaming or reshaping the
// marker is this module's one edit.
inline constexpr std::string_view field = "persistent";

// The model-facing wording for the marker, kept together so both shell
// surfaces stay in sync.
namespace wording {

inline constexpr std::string_view marker =
    "Set persistent: true only when someone will use the process after you finish your task; a process started only "
    "to help you complete the task is not persistent.";
inline constexpr std::string_view cleanup =
    "Before your final message, stop any background process you started that nobody needs after you finish.";

}  // namespace wording

// The marker as model-facing tool input fields and as persisted/API record
// fields. Both are an optional boolean named by `field`; the input one is
// annotated with the wording above, the record one is not, so model
// instructions never leak into public schemas.
using InputFields = std::optional<bool>;
using Fields = std::optional<bool>;

// The marker set to true, spread into durable data, recovery rows and job
// metadata.
struct Marker {
  std::optional<bool> persistent;

  bool operator==(const Marker &) const = default;
};

inline Marker marked() { return Marker{true}; }

// Whether an input, recovery row, metadata record or durable data carries the
// marker.
bool isMarked(const nlohmann::json &value);

// The marker's field and value when present on a record, ready to spread into
// a schema-shaped object.
Marker present(const Marker &value);

}  // namespace lazycode::schema::shell_persistent
