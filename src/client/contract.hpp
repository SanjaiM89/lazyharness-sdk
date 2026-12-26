#pragma once

// `packages/client/src/contract.ts` re-exports the protocol client helpers.
// C++ callers use the declarations directly from `protocol/client.hpp`:
// `clientApi`, `clientNamespace`, `groupNames`, `effectOmitEndpoints` and
// `promiseOmitEndpoints`.
#include "protocol/client.hpp"
