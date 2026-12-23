#include "util/heap_snapshot.hpp"

#include <chrono>
#include <cstdio>
#include <ctime>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <malloc.h>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace lazycode::util::heap_snapshot {
namespace {

std::mutex permit;

std::string timestampSuffix() {
  const auto now = std::chrono::system_clock::now();
  const auto millis = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000;
  const std::time_t seconds = std::chrono::system_clock::to_time_t(now);
  std::tm broken{};
  gmtime_r(&seconds, &broken);
  char buffer[64];
  std::snprintf(buffer, sizeof(buffer), "%04d-%02d-%02dT%02d%02d%02d%03dZ", broken.tm_year + 1900,
                broken.tm_mon + 1, broken.tm_mday, broken.tm_hour, broken.tm_min, broken.tm_sec,
                static_cast<int>(millis));
  return buffer;
}

int64_t residentBytes() {
  std::ifstream input("/proc/self/statm");
  long long pages = 0;
  long long resident = 0;
  input >> pages >> resident;
  const long pageSize = ::sysconf(_SC_PAGESIZE);
  return static_cast<int64_t>(resident) * (pageSize > 0 ? pageSize : 4096);
}

}  // namespace

Result write(const std::string &directory) {
  std::lock_guard lock(permit);
  const int64_t pid = static_cast<int64_t>(::getpid());
  const std::string file =
      directory + "/heap-" + std::to_string(pid) + "-" + timestampSuffix() + ".heapsnapshot";
  const size_t slash = file.find_last_of('/');
  if (slash != std::string::npos) {
    std::error_code error;
    std::filesystem::create_directories(file.substr(0, slash), error);
    if (error) throw std::system_error(error, "mkdir heap snapshot directory");
  }
  const int fd = ::open(file.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
  if (fd < 0) throw std::system_error(errno, std::generic_category(), "create heap snapshot file");
  const struct mallinfo2 info = mallinfo2();
  Result result;
  result.path = file;
  result.pid = pid;
  result.memory.rss = residentBytes();
  result.memory.heapTotal = static_cast<int64_t>(info.arena + info.hblkhd);
  result.memory.heapUsed = static_cast<int64_t>(info.uordblks);
  result.memory.external = 0;
  result.memory.arrayBuffers = 0;
  std::ostringstream content;
  content << "<malloc version=\"2\">\n";
  content << "<arena>" << info.arena << "</arena>\n";
  content << "<ordblks>" << info.ordblks << "</ordblks>\n";
  content << "<smblks>" << info.smblks << "</smblks>\n";
  content << "<hblks>" << info.hblks << "</hblks>\n";
  content << "<hblkhd>" << info.hblkhd << "</hblkhd>\n";
  content << "<usmblks>" << info.usmblks << "</usmblks>\n";
  content << "<fsmblks>" << info.fsmblks << "</fsmblks>\n";
  content << "<uordblks>" << info.uordblks << "</uordblks>\n";
  content << "<fordblks>" << info.fordblks << "</fordblks>\n";
  content << "<keepcost>" << info.keepcost << "</keepcost>\n";
  content << "</malloc>\n";
  const std::string body = content.str();
  const ssize_t written = ::write(fd, body.data(), body.size());
  ::close(fd);
  if (written != static_cast<ssize_t>(body.size()))
    throw std::system_error(errno, std::generic_category(), "write heap snapshot file");
  return result;
}

}  // namespace lazycode::util::heap_snapshot
