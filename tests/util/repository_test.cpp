#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

#include "util/repository.hpp"

using namespace lazycode::util::repository;

namespace {

std::string pathJoin(std::initializer_list<std::string> parts) {
  std::filesystem::path path;
  for (const std::string &part : parts) path /= part;
  return path.string();
}

std::string localFileUrl(const std::string &path) { return "file://" + path; }

}  // namespace

TEST_CASE("parses github shorthand and builds an explicit-root cache path", "[repository]") {
  const Reference reference = parseRemote("owner/repo");
  REQUIRE(reference.host == "github.com");
  REQUIRE(reference.path == "owner/repo");
  REQUIRE(reference.segments == std::vector<std::string>{"owner", "repo"});
  REQUIRE(reference.repo == "repo");
  REQUIRE(reference.remote == "https://github.com/owner/repo.git");
  REQUIRE(reference.label == "owner/repo");
  REQUIRE(cachePath("/cache", reference) == pathJoin({"/cache", "github.com", "owner", "repo"}));
  REQUIRE(cachePath("/cache", reference, std::optional<std::string>("main")) ==
          pathJoin({"/cache", "github.com", "owner", "repo@main"}));
  REQUIRE(cachePath("/cache", reference, std::optional<std::string>("feature/x")) ==
          pathJoin({"/cache", "github.com", "owner", "repo@feature%2Fx"}));
  REQUIRE(cacheIdentity(reference) == "github.com/owner/repo");
}

TEST_CASE("parses host path and scp remote references", "[repository]") {
  const Reference hostPath = parseRemote("gitlab.com/group/repo");
  REQUIRE(hostPath.host == "gitlab.com");
  REQUIRE(hostPath.path == "group/repo");
  REQUIRE(hostPath.remote == "https://gitlab.com/group/repo.git");
  REQUIRE(hostPath.label == "gitlab.com/group/repo");

  const Reference scp = parseRemote("git@github.com:owner/repo.git");
  REQUIRE(scp.host == "github.com");
  REQUIRE(scp.path == "owner/repo");
  REQUIRE(scp.remote == "git@github.com:owner/repo.git");
  REQUIRE(scp.label == "owner/repo");
}

TEST_CASE("caches a host with a port under a directory per host part", "[repository]") {
  const Reference reference = parseRemote("ssh://git@example.com:2222/owner/repo");
  REQUIRE(cachePath("/cache", reference) ==
          pathJoin({"/cache", "example.com", "2222", "owner", "repo"}));
}

TEST_CASE("keeps local file repositories distinct from remote repositories", "[repository]") {
  const std::string localPath = std::filesystem::absolute("repo.git").lexically_normal().string();
  const std::string url = localFileUrl(localPath);
  const std::optional<Reference> reference = parse(url);
  REQUIRE(reference.has_value());
  REQUIRE(reference->host == "file");
  REQUIRE(reference->protocol == std::optional<std::string>("file:"));
  REQUIRE(reference->label == localPath);
  REQUIRE(isFile(*reference));
  REQUIRE_FALSE(isRemote(*reference));
  REQUIRE_THROWS_AS(parseRemote(url), UnsupportedLocalRepositoryError);
}

TEST_CASE("rejects unsafe remote references and branches with typed errors", "[repository]") {
  REQUIRE_THROWS_AS(parseRemote("not-a-repo"), InvalidReferenceError);
  REQUIRE_THROWS_AS(parseRemote("git@github.com:../../../etc/passwd"), InvalidReferenceError);
  REQUIRE_NOTHROW(validateBranch("feature/docs.v1"));
  REQUIRE_THROWS_AS(validateBranch("-bad"), InvalidBranchError);
  REQUIRE_THROWS_AS(validateBranch("bad..branch"), InvalidBranchError);
  REQUIRE_THROWS_AS(validateBranch("bad branch"), InvalidBranchError);
}

TEST_CASE("rejects unsafe remote host segments", "[repository]") {
  const std::vector<std::string> inputs = {
      "..:repo",    "git@..:repo",       "../owner/repo", "ssh://../repo",
      "ssh://..:22/repo", "https://%2e%2e/owner/repo", ".:repo",
  };
  for (const std::string &input : inputs) {
    INFO("input: " << input);
    REQUIRE_THROWS_AS(parseRemote(input), InvalidReferenceError);
  }
}

TEST_CASE("compares cache identity independent of input spelling", "[repository]") {
  const Reference shorthand = parseRemote("owner/repo");
  REQUIRE(same(shorthand, parseRemote("https://github.com/owner/repo.git")));
  REQUIRE(same(shorthand, parseRemote("github.com/owner/repo")));
}

TEST_CASE("repository parsing normalizes prefixes, fragments and custom clone bases", "[repository]") {
  const Reference reference = parseRemote("git+https://github.com/owner/repo/#readme");
  REQUIRE(reference.host == "github.com");
  REQUIRE(reference.path == "owner/repo");
  REQUIRE(reference.remote == "https://github.com/owner/repo.git");

  const Reference github = parseRemote("github:owner/repo");
  REQUIRE(github.host == "github.com");
  REQUIRE(github.label == "owner/repo");

  const Reference ssh = parseRemote("ssh://git@example.com:2222/owner/repo");
  REQUIRE(ssh.protocol == std::optional<std::string>("ssh:"));
  REQUIRE(ssh.host == "example.com:2222");
  REQUIRE(ssh.remote == "ssh://git@example.com:2222/owner/repo");
  REQUIRE(ssh.label == "example.com:2222/owner/repo");

  REQUIRE_FALSE(parse("").has_value());
  REQUIRE_FALSE(parse("owner").has_value());
  REQUIRE_FALSE(parse("owner/repo/extra").has_value());
}
