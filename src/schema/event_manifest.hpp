#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "schema/durable_event_manifest.hpp"
#include "schema/event.hpp"

namespace lazycode::schema::event_manifest {

const std::vector<event::Definition> &ServerDefinitions();
const std::map<std::string, event::Definition> &Server();
bool isServer(std::string_view type);

const std::vector<event::Definition> &Definitions();
const std::map<std::string, event::Definition> &Latest();

using durable_event_manifest::Durable;

}  // namespace lazycode::schema::event_manifest
