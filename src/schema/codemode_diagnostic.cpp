#include "schema/codemode_diagnostic.hpp"

namespace lazycode::schema::codemode {

std::string_view toString(DiagnosticKind kind) {
  switch (kind) {
    case DiagnosticKind::ParseError: return "ParseError";
    case DiagnosticKind::UnsupportedSyntax: return "UnsupportedSyntax";
    case DiagnosticKind::UnknownTool: return "UnknownTool";
    case DiagnosticKind::InvalidToolInput: return "InvalidToolInput";
    case DiagnosticKind::InvalidToolOutput: return "InvalidToolOutput";
    case DiagnosticKind::InvalidDataValue: return "InvalidDataValue";
    case DiagnosticKind::ToolCallLimitExceeded: return "ToolCallLimitExceeded";
    case DiagnosticKind::TimeoutExceeded: return "TimeoutExceeded";
    case DiagnosticKind::ToolFailure: return "ToolFailure";
    case DiagnosticKind::ExecutionFailure: return "ExecutionFailure";
    case DiagnosticKind::Truncated: return "Truncated";
  }
  return "ExecutionFailure";
}

std::optional<DiagnosticKind> diagnosticKindFromString(std::string_view value) {
  for (const DiagnosticKind kind : {DiagnosticKind::ParseError, DiagnosticKind::UnsupportedSyntax,
                                    DiagnosticKind::UnknownTool, DiagnosticKind::InvalidToolInput,
                                    DiagnosticKind::InvalidToolOutput, DiagnosticKind::InvalidDataValue,
                                    DiagnosticKind::ToolCallLimitExceeded, DiagnosticKind::TimeoutExceeded,
                                    DiagnosticKind::ToolFailure, DiagnosticKind::ExecutionFailure,
                                    DiagnosticKind::Truncated}) {
    if (toString(kind) == value) return kind;
  }
  return std::nullopt;
}

Diagnostic diagnostic(const DiagnosticInput &input) {
  return Diagnostic{
      .kind = diagnosticKindFromString(input.kind).value_or(DiagnosticKind::ExecutionFailure),
      .message = input.message,
      .location = input.location,
      .suggestions = input.suggestions,
  };
}

}  // namespace lazycode::schema::codemode

namespace lazycode::schema {
namespace cm = codemode;

cm::DiagnosticKind Codec<cm::DiagnosticKind>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  const auto kind = cm::diagnosticKindFromString(text);
  if (!kind) detail::mismatch("a diagnostic kind", value);
  return *kind;
}

Json Codec<cm::DiagnosticKind>::encode(cm::DiagnosticKind value) { return std::string(cm::toString(value)); }

cm::Location Codec<cm::Location>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cm::Location out;
  out.line = fields.required<double>("line");
  out.column = fields.required<double>("column");
  return out;
}

Json Codec<cm::Location>::encode(const cm::Location &value) {
  return Json{{"line", value.line}, {"column", value.column}};
}

cm::Diagnostic Codec<cm::Diagnostic>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cm::Diagnostic out;
  out.kind = fields.required<cm::DiagnosticKind>("kind");
  out.message = fields.required<std::string>("message");
  out.location = fields.optional<cm::Location>("location");
  out.suggestions = fields.optional<std::vector<std::string>>("suggestions");
  return out;
}

Json Codec<cm::Diagnostic>::encode(const cm::Diagnostic &value) {
  Json out = Json::object();
  out["kind"] = encodeValue(value.kind);
  out["message"] = value.message;
  put(out, "location", value.location);
  put(out, "suggestions", value.suggestions);
  return out;
}

}  // namespace lazycode::schema
