#include "util/shell_result.hpp"

#include <cmath>
#include <map>
#include <sstream>

#include "util/background_result.hpp"
#include "util/js_text.hpp"

namespace lazycode::util::shell_result {

namespace {

using lazycode::schema::shell::Status;

const char *kMissing = "Shell command output is no longer available.";

std::string formatNumber(double value) {
  if (std::isfinite(value) && std::trunc(value) == value && std::fabs(value) < 1e21) {
    std::ostringstream out;
    out << static_cast<long long>(value);
    return out.str();
  }
  std::ostringstream out;
  out.precision(15);
  out << value;
  return out.str();
}

int signalNumber(const std::string &name) {
  static const std::map<std::string, int> signals = {
      {"SIGHUP", 1},     {"SIGINT", 2},     {"SIGQUIT", 3},    {"SIGILL", 4},     {"SIGTRAP", 5},
      {"SIGABRT", 6},    {"SIGIOT", 6},     {"SIGBUS", 7},     {"SIGFPE", 8},     {"SIGKILL", 9},
      {"SIGUSR1", 10},   {"SIGSEGV", 11},   {"SIGUSR2", 12},   {"SIGPIPE", 13},   {"SIGALRM", 14},
      {"SIGTERM", 15},   {"SIGSTKFLT", 16}, {"SIGCHLD", 17},   {"SIGCLD", 17},    {"SIGCONT", 18},
      {"SIGSTOP", 19},   {"SIGTSTP", 20},   {"SIGTTIN", 21},   {"SIGTTOU", 22},   {"SIGURG", 23},
      {"SIGXCPU", 24},   {"SIGXFSZ", 25},   {"SIGVTALRM", 26}, {"SIGPROF", 27},   {"SIGWINCH", 28},
      {"SIGIO", 29},     {"SIGPOLL", 29},   {"SIGPWR", 30},    {"SIGSYS", 31},
  };
  const auto found = signals.find(name);
  return found == signals.end() ? -1 : found->second;
}

std::string exitCode(const Output &output) {
  if (output.exit) return formatNumber(*output.exit);
  if (!output.signal) return "unknown";
  const int signal = signalNumber(*output.signal);
  if (signal < 0) return "unknown";
  return std::to_string(128 + signal) + " (" + *output.signal + ")";
}

void merge(Json &target, const Json &fields) {
  for (const auto &[key, value] : fields.items()) target[key] = value;
}

}  // namespace

std::string noOutput(std::optional<double> exit) {
  return exit && *exit == 0 ? "(no output, exit code 0)" : "(no output)";
}

const lazycode::schema::shell::Output &unavailable() {
  static const lazycode::schema::shell::Output value = [] {
    lazycode::schema::shell::Output out;
    out.output = kMissing;
    out.cursor = static_cast<int64_t>(out.output.size());
    out.size = static_cast<int64_t>(out.output.size());
    out.truncated = false;
    return out;
  }();
  return value;
}

Output output(const Result &result) {
  Output out;
  out.output = result.capture ? result.capture->output : unavailable().output;
  out.truncated = result.capture ? result.capture->truncated : false;
  if (result.info.exit) out.exit = result.info.exit;
  if (result.info.signal) out.signal = result.info.signal;
  if (result.info.status == Status::timeout) out.timeout = true;
  if (result.capture && result.capture->killed) out.killed = result.capture->killed;
  return out;
}

Interrupted interrupted(const Result &result) {
  const std::string stopping = result.info.status == Status::running ? "; it is still being stopped" : "";
  const std::string stopped = "Command interrupted by the user (shell ID: " + result.info.id + ")" + stopping + ".";
  std::string outputText;
  std::string noticeText;
  if (!result.capture) {
    outputText = unavailable().output;
    noticeText = stopped;
  } else if (result.capture->truncated) {
    outputText = result.capture->output;
    noticeText = stopped;
  } else if (result.capture->output.empty()) {
    outputText = "";
    noticeText = "[no output; output file: " + result.info.file + "]\n\n" + stopped;
  } else {
    outputText = result.capture->output;
    if (!outputText.empty() && outputText.back() == '\n') outputText.pop_back();
    noticeText = "[full output saved to " + result.info.file + "]\n\n" + stopped;
  }
  Interrupted out;
  out.output = outputText;
  out.notice = noticeText;
  out.message = outputText.empty() ? noticeText : outputText + "\n\n" + noticeText;
  return out;
}

std::optional<std::string> notice(const Output &value, std::optional<double> timeout) {
  if (value.killed) return *value.killed;
  if (value.timeout && *value.timeout) {
    std::string text = "Command timed out";
    if (timeout && *timeout != 0) text += " after " + formatNumber(*timeout / 1000.0) + " seconds";
    text += ". If it needs longer and isn't waiting for input, rerun with a larger timeout.\nExit code: " + exitCode(value);
    return text;
  }
  if (value.signal || (value.exit && *value.exit != 0)) return "Exit code: " + exitCode(value);
  return std::nullopt;
}

Json metadata(const Output &value) {
  Json out = Json::object();
  out["truncated"] = value.truncated;
  if (value.exit) out["exit"] = *value.exit;
  if (value.signal) out["signal"] = *value.signal;
  if (value.timeout) out["timeout"] = *value.timeout;
  if (value.killed) out["killed"] = true;
  return out;
}

Json backgroundMetadata(const Output &value) {
  const std::string text = value.output.empty() ? noOutput(value.exit) : value.output;
  return Json{{"outputLength", static_cast<int64_t>(jsLength(text))}};
}

Notification notification(const NotificationInput &input) {
  const std::string id = input.jobID ? *input.jobID : input.shellID;
  const std::string attributes = "kind=\"shell\" id=\"" + id + "\" state=\"" + input.state + "\" command=\"" +
                                 input.command + "\"";
  Notification out;
  out.text = background_result::render(attributes, input.text);
  Json fields = Json::object();
  fields["source"] = "shell";
  fields["shellID"] = input.shellID;
  if (input.jobID) fields["jobID"] = *input.jobID;
  fields["state"] = input.state;
  if (input.output) {
    merge(fields, metadata(*input.output));
    if (input.jobID) merge(fields, backgroundMetadata(*input.output));
  }
  out.metadata = std::move(fields);
  return out;
}

Notification userNotification(const Result &result) {
  const Output captured = output(result);
  std::optional<std::string> status;
  if (result.info.status == Status::killed) {
    status = "Cancelled";
  } else if (!(captured.exit && *captured.exit == 0)) {
    status = notice(captured).value_or("Exit code: unknown");
  }
  std::string body = captured.output.empty() ? noOutput(captured.exit) : captured.output;
  if (status && !status->empty()) body += "\n\n" + *status;
  NotificationInput input;
  input.shellID = result.info.id;
  input.command = result.info.command;
  input.state = result.info.status == Status::killed ? "cancelled" : "completed";
  input.text = body;
  input.output = captured;
  Notification message = notification(input);
  message.text = "The following shell command was executed by the user:\n" + message.text;
  return message;
}

}  // namespace lazycode::util::shell_result
