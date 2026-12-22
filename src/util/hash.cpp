#include "util/hash.hpp"

#include <openssl/evp.h>

#include <stdexcept>

namespace lazycode::util::hash {
namespace {

std::string digest(const EVP_MD *algorithm, std::string_view input) {
  unsigned char output[EVP_MAX_MD_SIZE];
  unsigned int length = 0;
  EVP_MD_CTX *context = EVP_MD_CTX_new();
  if (!context) throw std::runtime_error("hash: cannot allocate digest context");
  const bool ok = EVP_DigestInit_ex(context, algorithm, nullptr) == 1 &&
                  EVP_DigestUpdate(context, input.data(), input.size()) == 1 &&
                  EVP_DigestFinal_ex(context, output, &length) == 1;
  EVP_MD_CTX_free(context);
  if (!ok) throw std::runtime_error("hash: digest failed");
  constexpr char hex[] = "0123456789abcdef";
  std::string out;
  for (unsigned int index = 0; index < length; index++) {
    out.push_back(hex[output[index] >> 4]);
    out.push_back(hex[output[index] & 0xf]);
  }
  return out;
}

}  // namespace

std::string fast(std::string_view input) { return digest(EVP_sha1(), input); }

std::string sha256(std::string_view input) { return digest(EVP_sha256(), input); }

}  // namespace lazycode::util::hash
