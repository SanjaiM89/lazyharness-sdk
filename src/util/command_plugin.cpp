#include "util/command_plugin.hpp"

#include <sstream>

#include "util/command_templates.hpp"

namespace lazycode::util::command_plugin {
namespace {

bool isSpace(char ch) {
  return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\f' || ch == '\v';
}

std::string trim(const std::string &text) {
  size_t start = 0;
  while (start < text.size() && isSpace(text[start])) ++start;
  size_t end = text.size();
  while (end > start && isSpace(text[end - 1])) --end;
  return text.substr(start, end - start);
}

std::string replaceAllLiteral(std::string text, const std::string &needle, const std::string &value) {
  if (needle.empty()) return text;
  size_t at = 0;
  while ((at = text.find(needle, at)) != std::string::npos) {
    text.replace(at, needle.size(), value);
    at += value.size();
  }
  return text;
}

bool isNameChar(char ch) {
  return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
}

std::string joinWith(const std::vector<std::string> &items, const std::string &separator) {
  std::string out;
  for (size_t i = 0; i < items.size(); ++i) {
    if (i > 0) out += separator;
    out += items[i];
  }
  return out;
}

}  // namespace

std::string append(const std::string &templateText, const std::string &input) {
  const std::string value = trim(input);
  if (templateText.find("$ARGUMENTS") != std::string::npos) {
    return replaceAllLiteral(templateText, "$ARGUMENTS", value);
  }
  if (templateText.empty()) return value;
  if (value.empty()) return templateText;
  return templateText + "\n\n" + value;
}

std::string render(const std::string &templateText, const std::string &directory, const std::string &input) {
  return append(replaceAllLiteral(templateText, "${path}", directory), input);
}

std::string promptMessageText(const Content &content) {
  if (content.kind == Content::Kind::text || content.kind == Content::Kind::resourceText) return content.text;
  return {};
}

std::string sanitize(const std::string &value) {
  std::string out = value;
  for (char &ch : out) {
    if (!isNameChar(ch)) ch = '_';
  }
  return out;
}

std::string mcpCommandName(const std::string &server, const std::string &prompt) {
  return sanitize(server) + ":" + sanitize(prompt);
}

std::string missingArgumentsError(const std::string &name,
                                  const std::vector<PromptArgument> &declared,
                                  const std::vector<std::string> &args) {
  std::vector<std::string> missing;
  for (size_t index = 0; index < declared.size(); ++index) {
    if (declared[index].required && (index >= args.size())) missing.push_back(declared[index].name);
  }
  std::vector<std::string> usage;
  usage.reserve(declared.size());
  for (const auto &argument : declared) {
    usage.push_back(argument.required ? "<" + argument.name + ">" : "[" + argument.name + "]");
  }
  return "/" + name + " needs " + joinWith(missing, ", ") + ". Usage: /" + name + " " + joinWith(usage, " ");
}

std::map<std::string, std::string> promptArguments(const std::vector<PromptArgument> &declared,
                                                   const std::vector<std::string> &args) {
  std::map<std::string, std::string> out;
  for (size_t index = 0; index < declared.size(); ++index) {
    if (index >= args.size()) break;
    out[declared[index].name] = args[index];
  }
  return out;
}

std::string joinPromptMessages(const PromptResult &result) {
  std::vector<std::string> texts;
  texts.reserve(result.messages.size());
  for (const auto &message : result.messages) texts.push_back(promptMessageText(message.content));
  return trim(joinWith(texts, "\n"));
}

void install(command::Registry &registry, const InstallOptions &options) {
  const auto sendPrompt = [sessionPrompt = options.sessionPrompt](
                              const SessionPrompt &request) -> Result<void, std::string> {
    if (!sessionPrompt) return Result<void, std::string>::ok();
    return sessionPrompt(request);
  };
  const auto send = [sendPrompt](const SessionPrompt &request) -> Result<void, std::string> {
    return sendPrompt(request);
  };
  const std::string directory = options.directory;

  std::vector<McpPrompt> prompts;
  if (options.mcp.prompts) prompts = options.mcp.prompts();

  registry.transform([&](command::Editor &editor) {
    editor.add(command::Definition{
        "init",
        "guided AGENTS.md setup",
        [directory, send](const command::Invocation &input) -> Result<void, std::string> {
          SessionPrompt request;
          request.sessionID = input.sessionID;
          request.prompt = input.prompt;
          request.prompt.text =
              render(std::string(command_templates::INITIALIZE), directory, input.prompt.text);
          request.delivery = input.delivery;
          return send(request);
        },
    });
    editor.add(command::Definition{
        "review",
        "review changes [commit|branch|pr], defaults to uncommitted",
        [directory, send](const command::Invocation &input) -> Result<void, std::string> {
          SessionPrompt request;
          request.sessionID = input.sessionID;
          request.prompt = input.prompt;
          request.prompt.text =
              render(std::string(command_templates::REVIEW), directory, input.prompt.text);
          request.delivery = input.delivery;
          return send(request);
        },
    });

    const auto promptCallback = options.mcp.prompt;
    for (const auto &prompt : prompts) {
      const std::string name = mcpCommandName(prompt.server, prompt.name);
      editor.add(command::Definition{
          name,
          prompt.description,
          [promptCallback, send, prompt, name](const command::Invocation &input) -> Result<void, std::string> {
            const auto parsed = command::parseArguments(input.prompt.text);
            bool missingRequired = false;
            for (size_t index = 0; index < prompt.arguments.size(); ++index) {
              if (prompt.arguments[index].required && index >= parsed.size()) {
                missingRequired = true;
                break;
              }
            }
            if (missingRequired) return Result<void, std::string>::err(missingArgumentsError(name, prompt.arguments, parsed));

            McpPromptRequest request;
            request.server = prompt.server;
            request.name = prompt.name;
            request.args = promptArguments(prompt.arguments, parsed);
            if (!promptCallback) {
              return Result<void, std::string>::err("MCP prompt not found: " + prompt.server + ":" + prompt.name);
            }
            auto result = promptCallback(request);
            if (!result.hasValue()) {
              return Result<void, std::string>::err(
                  "MCP prompt " + prompt.server + ":" + prompt.name + " failed: " + result.error());
            }
            if (!result.value()) {
              return Result<void, std::string>::err("MCP prompt not found: " + prompt.server + ":" + prompt.name);
            }

            SessionPrompt session;
            session.sessionID = input.sessionID;
            session.prompt = input.prompt;
            session.prompt.text = joinPromptMessages(*result.value());
            session.delivery = input.delivery;
            return send(session);
          },
      });
    }
  });
}

}  // namespace lazycode::util::command_plugin
