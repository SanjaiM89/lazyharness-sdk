#pragma once

#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace lazycode::util::repository {

struct Reference {
  std::string host;
  std::string path;
  std::vector<std::string> segments;
  std::string repo;
  std::string remote;
  std::string label;
  std::optional<std::string> protocol;

  bool operator==(const Reference &) const = default;
};

class InvalidReferenceError : public std::runtime_error {
 public:
  InvalidReferenceError(std::string repository, const std::string &message)
      : std::runtime_error(message), repository(std::move(repository)) {}
  std::string repository;
};

class UnsupportedLocalRepositoryError : public std::runtime_error {
 public:
  UnsupportedLocalRepositoryError(std::string repository, const std::string &message)
      : std::runtime_error(message), repository(std::move(repository)) {}
  std::string repository;
};

class InvalidBranchError : public std::runtime_error {
 public:
  InvalidBranchError(std::string branch, const std::string &message)
      : std::runtime_error(message), branch(std::move(branch)) {}
  std::string branch;
};

// Parses a git URL, host/path reference, GitHub owner/repo shorthand, scp
// remote, or file URL. Returns nullopt when the input is not a safe reference.
std::optional<Reference> parse(const std::string &input);

// Like parse, but throws InvalidReferenceError or
// UnsupportedLocalRepositoryError instead of returning nullopt.
Reference parseRemote(const std::string &input);

// Rejects branch names that begin with "-" or contain "..", or characters
// outside alphanumerics, "/", "_", ".", and "-".
void validateBranch(const std::string &branch);

bool isFile(const Reference &reference);
bool isRemote(const Reference &reference);

// Cache directory for a reference, with host ":" segments split into
// directories and an optional branch percent-encoded as "@branch".
std::string cachePath(const std::string &root, const Reference &reference,
                      const std::optional<std::string> &branch = std::nullopt);

std::string cacheIdentity(const Reference &reference);
bool same(const Reference &left, const Reference &right);

}  // namespace lazycode::util::repository
