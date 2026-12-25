#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::schema::codemode {

enum class DiagnosticKind {
  ParseError,
  UnsupportedSyntax,
  UnknownTool,
  InvalidToolInput,
  InvalidToolOutput,
  InvalidDataValue,
  ToolCallLimitExceeded,
  TimeoutExceeded,
  ToolFailure,
  ExecutionFailure,
  Truncated,
};

std::string_view toString(DiagnosticKind kind);
std::optional<DiagnosticKind> diagnosticKindFromString(std::string_view value);

struct Location {
  double line = 0;
  double column = 0;

  bool operator==(const Location &) const = default;
};

// A normalized program diagnostic safe to return across an agent tool
// boundary.
struct Diagnostic {
  DiagnosticKind kind = DiagnosticKind::ExecutionFailure;
  std::string message;
  std::optional<Location> location;
  std::optional<std::vector<std::string>> suggestions;

  bool operator==(const Diagnostic &) const = default;
};

struct DiagnosticInput {
  std::string kind;
  std::string message;
  std::optional<Location> location;
  std::optional<std::vector<std::string>> suggestions;

  bool operator==(const DiagnosticInput &) const = default;
};

// A language diagnostic as Code Mode's: a kind a host function made up with
// `Host.fail` becomes ExecutionFailure.
Diagnostic diagnostic(const DiagnosticInput &input);

}  // namespace lazycode::schema::codemode

namespace lazycode::schema {

template <>
struct Codec<codemode::DiagnosticKind> {
  static codemode::DiagnosticKind decode(const Json &value);
  static Json encode(codemode::DiagnosticKind value);
};

template <>
struct Codec<codemode::Location> {
  static codemode::Location decode(const Json &value);
  static Json encode(const codemode::Location &value);
};

template <>
struct Codec<codemode::Diagnostic> {
  static codemode::Diagnostic decode(const Json &value);
  static Json encode(const codemode::Diagnostic &value);
};

}  // namespace lazycode::schema
