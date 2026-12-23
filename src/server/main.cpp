#include <iostream>
#include <string>

#include "protocol/api_registry.hpp"

// The server entrypoint. The HTTP surface is still being ported; the OpenAPI
// dump already serves the protocol's whole operation table for the gate.
int main(int argc, char **argv) {
  for (int index = 1; index < argc; ++index) {
    const std::string argument = argv[index];
    if (argument == "--dump-openapi") {
      std::cout << lazycode::protocol::makeDefaultApi().toOpenApi().dump(2) << std::endl;
      return 0;
    }
  }
  std::cerr << "usage: opencode_server --dump-openapi" << std::endl;
  return 1;
}
