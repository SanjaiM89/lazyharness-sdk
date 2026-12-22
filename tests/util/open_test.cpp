#include <catch2/catch_test_macros.hpp>

#include <stdexcept>
#include <string>

#include "util/open.hpp"

namespace {

class FakeOpener : public lazycode::util::Opener {
 public:
  void open(const std::string &target) override { opened.push_back(target); }
  std::vector<std::string> opened;
};

void expectRejected(const std::string &input) {
  FakeOpener opener;
  try {
    lazycode::util::openUrl(input, opener);
    FAIL("expected openUrl to reject: " << input);
  } catch (const std::invalid_argument &error) {
    REQUIRE(std::string(error.what()).find("Only http and https links") != std::string::npos);
  }
  REQUIRE(opener.opened.empty());
}

}  // namespace

TEST_CASE("rejects values that are not URLs", "[open]") {
  expectRejected("not a url");
  expectRejected("");
}

TEST_CASE("rejects non-http schemes", "[open]") {
  expectRejected("file:///etc/hosts");
  expectRejected("javascript:alert(1)");
  expectRejected("ms-msdt:/id PCWDiagnostic");
  expectRejected("\\\\server\\share\\file.html");
}
