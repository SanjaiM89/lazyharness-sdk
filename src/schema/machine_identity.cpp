#include "schema/machine_identity.hpp"

#include <fcntl.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <filesystem>
#include <memory>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <utility>

#include "platform/file_ops.hpp"
#include "util/base64.hpp"

namespace lazycode::schema::machine::identity {

std::string InvalidKey::message() const {
  return "Cannot use the home key at " + file + ": " + reason +
         ". Every paired machine trusts this key, so it is never replaced.";
}

namespace {

constexpr size_t SEED_BYTES = 32;
constexpr size_t KEY_BYTES = 32;
constexpr size_t SIGNATURE_BYTES = 64;
constexpr std::string_view FILE = "machine/home-key";

struct PkeyDeleter {
  void operator()(EVP_PKEY *value) const { EVP_PKEY_free(value); }
};
struct MdCtxDeleter {
  void operator()(EVP_MD_CTX *value) const { EVP_MD_CTX_free(value); }
};
using PkeyPtr = std::unique_ptr<EVP_PKEY, PkeyDeleter>;
using MdCtxPtr = std::unique_ptr<EVP_MD_CTX, MdCtxDeleter>;

PkeyPtr privateKey(std::span<const uint8_t> seed) {
  PkeyPtr key(EVP_PKEY_new_raw_private_key(EVP_PKEY_ED25519, nullptr, seed.data(), seed.size()));
  if (!key) throw std::runtime_error("identity: could not create Ed25519 private key");
  return key;
}

std::vector<uint8_t> signWith(EVP_PKEY *key, std::span<const uint8_t> bytes) {
  MdCtxPtr context(EVP_MD_CTX_new());
  if (!context || EVP_DigestSignInit(context.get(), nullptr, nullptr, nullptr, key) != 1) {
    throw std::runtime_error("identity: could not initialize Ed25519 signing");
  }
  const unsigned char *data =
      bytes.empty() ? reinterpret_cast<const unsigned char *>("") : bytes.data();
  std::vector<uint8_t> signature(SIGNATURE_BYTES);
  size_t length = signature.size();
  if (EVP_DigestSign(context.get(), signature.data(), &length, data, bytes.size()) != 1 ||
      length != SIGNATURE_BYTES) {
    throw std::runtime_error("identity: could not sign with Ed25519 key");
  }
  return signature;
}

std::vector<uint8_t> randomSeed() {
  std::vector<uint8_t> seed(SEED_BYTES);
  if (RAND_bytes(seed.data(), static_cast<int>(seed.size())) != 1) {
    throw std::runtime_error("identity: could not generate a random seed");
  }
  return seed;
}

InvalidKey invalid(const std::string &file, std::string reason) {
  return InvalidKey{file, std::move(reason)};
}

std::string octal(mode_t value) {
  std::ostringstream out;
  out << std::oct << static_cast<unsigned>(value);
  return out.str();
}

struct Loaded {
  Key key;
  std::vector<uint8_t> seed;
};

std::optional<Loaded> derive(const std::string &file, std::span<const uint8_t> seed, InvalidKey &error) {
  if (seed.size() != SEED_BYTES) {
    error = invalid(file, "expected a " + std::to_string(SEED_BYTES) + "-byte key, found " +
                              std::to_string(seed.size()) + " bytes");
    return std::nullopt;
  }
  struct stat info {};
  if (::stat(file.c_str(), &info) != 0) {
    error = invalid(file, std::string("could not be read: ") + std::strerror(errno));
    return std::nullopt;
  }
  const mode_t mode = info.st_mode;
  if ((mode & 0077) != 0) {
    error = invalid(file, "its mode " + octal(mode & 0777) + " lets other users read it; run \"chmod 600 " + file +
                              "\"");
    return std::nullopt;
  }
  Loaded loaded;
  loaded.key = fromSeed(seed);
  loaded.seed.assign(seed.begin(), seed.end());
  return loaded;
}

// Creates missing parent components with mode 0700, leaving existing ones as
// they are, like Node's mkdir(path, { recursive: true, mode: 0o700 }).
bool ensureParentDirectory(const std::filesystem::path &directory, std::string &error) {
  std::filesystem::path current;
  for (const auto &part : directory) {
    current /= part;
    if (current.empty()) continue;
    struct stat info {};
    if (::stat(current.c_str(), &info) == 0) {
      if (!S_ISDIR(info.st_mode)) {
        error = "not a directory: " + current.string();
        return false;
      }
      continue;
    }
    if (errno != ENOENT) {
      error = std::strerror(errno);
      return false;
    }
    if (::mkdir(current.c_str(), 0700) != 0) {
      if (errno == EEXIST) continue;
      error = std::strerror(errno);
      return false;
    }
  }
  return true;
}

Result<Loaded, InvalidKey> createFile(const std::string &file) {
  const std::vector<uint8_t> seed = randomSeed();
  const std::filesystem::path parent = std::filesystem::path(file).parent_path();
  std::string error;
  if (!ensureParentDirectory(parent, error)) {
    return Result<Loaded, InvalidKey>::err(invalid(file, "could not be created: " + error));
  }
  if (!lazycode::platform::file_ops::writePrivateExclusive(file, seed.data(), seed.size(), error)) {
    return Result<Loaded, InvalidKey>::err(invalid(file, "could not be created: " + error));
  }
  InvalidKey problem;
  auto loaded = derive(file, seed, problem);
  if (!loaded) return Result<Loaded, InvalidKey>::err(std::move(problem));
  return Result<Loaded, InvalidKey>::ok(std::move(*loaded));
}

bool readAll(int fd, std::vector<uint8_t> &out, std::string &error) {
  uint8_t buffer[65536];
  while (true) {
    const ssize_t count = ::read(fd, buffer, sizeof(buffer));
    if (count < 0) {
      error = std::string("could not be read: ") + std::strerror(errno);
      return false;
    }
    if (count == 0) return true;
    out.insert(out.end(), buffer, buffer + count);
  }
}

Result<Loaded, InvalidKey> loadFile(const std::string &file) {
  const int fd = ::open(file.c_str(), O_RDONLY);
  if (fd < 0) {
    const int error = errno;
    if (error == ENOENT) return createFile(file);
    return Result<Loaded, InvalidKey>::err(invalid(file, std::string("could not be read: ") + std::strerror(error)));
  }
  std::vector<uint8_t> seed;
  std::string readError;
  const bool read = readAll(fd, seed, readError);
  ::close(fd);
  if (!read) return Result<Loaded, InvalidKey>::err(invalid(file, readError));
  InvalidKey problem;
  auto loaded = derive(file, seed, problem);
  if (!loaded) return Result<Loaded, InvalidKey>::err(std::move(problem));
  return Result<Loaded, InvalidKey>::ok(std::move(*loaded));
}

struct ServiceState {
  std::mutex mutex;
  std::optional<Loaded> loaded;
  std::function<Result<Loaded, InvalidKey>()> loader;
};

Result<Loaded, InvalidKey> current(ServiceState &state) {
  std::lock_guard lock(state.mutex);
  if (state.loaded) return Result<Loaded, InvalidKey>::ok(*state.loaded);
  auto loaded = state.loader();
  if (!loaded) return Result<Loaded, InvalidKey>::err(loaded.error());
  state.loaded = loaded.value();
  return loaded;
}

Interface makeService(std::function<Result<Loaded, InvalidKey>()> loader) {
  auto state = std::make_shared<ServiceState>();
  state->loader = std::move(loader);

  Interface out;
  out.publicKey = [state]() -> Result<std::vector<uint8_t>, InvalidKey> {
    auto loaded = current(*state);
    if (!loaded) return Result<std::vector<uint8_t>, InvalidKey>::err(loaded.error());
    return Result<std::vector<uint8_t>, InvalidKey>::ok(loaded.value().key.publicKey);
  };
  out.sign = [state](std::span<const uint8_t> bytes) -> Result<std::vector<uint8_t>, InvalidKey> {
    auto loaded = current(*state);
    if (!loaded) return Result<std::vector<uint8_t>, InvalidKey>::err(loaded.error());
    try {
      return Result<std::vector<uint8_t>, InvalidKey>::ok(loaded.value().key.sign(bytes));
    } catch (const std::exception &) {
      return Result<std::vector<uint8_t>, InvalidKey>::err(
          invalid("<identity>", "could not sign with the home key"));
    }
  };
  out.seed = [state]() -> Result<std::vector<uint8_t>, InvalidKey> {
    auto loaded = current(*state);
    if (!loaded) return Result<std::vector<uint8_t>, InvalidKey>::err(loaded.error());
    return Result<std::vector<uint8_t>, InvalidKey>::ok(loaded.value().seed);
  };
  return out;
}

}  // namespace

Key fromSeed(std::span<const uint8_t> seed) {
  if (seed.size() != SEED_BYTES) {
    throw std::range_error("An Ed25519 seed is " + std::to_string(SEED_BYTES) + " bytes, not " +
                           std::to_string(seed.size()));
  }
  PkeyPtr privateKeyValue = privateKey(seed);
  std::vector<uint8_t> publicKey(KEY_BYTES);
  size_t length = publicKey.size();
  if (EVP_PKEY_get_raw_public_key(privateKeyValue.get(), publicKey.data(), &length) != 1 ||
      length != KEY_BYTES) {
    throw std::runtime_error("identity: could not derive Ed25519 public key");
  }
  const std::vector<uint8_t> storedSeed(seed.begin(), seed.end());
  Key out;
  out.publicKey = std::move(publicKey);
  out.sign = [storedSeed](std::span<const uint8_t> bytes) {
    PkeyPtr key = privateKey(storedSeed);
    return signWith(key.get(), bytes);
  };
  return out;
}

bool verify(std::span<const uint8_t> publicKey, std::span<const uint8_t> bytes,
            std::span<const uint8_t> signature) {
  if (publicKey.size() != KEY_BYTES || signature.size() != SIGNATURE_BYTES) return false;
  PkeyPtr key(EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, nullptr, publicKey.data(), publicKey.size()));
  if (!key) return false;
  MdCtxPtr context(EVP_MD_CTX_new());
  if (!context || EVP_DigestVerifyInit(context.get(), nullptr, nullptr, nullptr, key.get()) != 1) return false;
  const unsigned char *data =
      bytes.empty() ? reinterpret_cast<const unsigned char *>("") : bytes.data();
  return EVP_DigestVerify(context.get(), signature.data(), signature.size(), data, bytes.size()) == 1;
}

Interface node(const util::GlobalService &global) {
  const std::string file = (std::filesystem::path(global.state) / FILE).string();
  return makeService([file]() { return loadFile(file); });
}

Interface kv(const Kv &store) {
  return makeService([store]() -> Result<Loaded, InvalidKey> {
    const std::string key(identity::KV_KEY);
    std::optional<Json> existing;
    if (store.get) existing = store.get(key);
    if (!existing) {
      const std::vector<uint8_t> seed = randomSeed();
      if (store.set) store.set(key, Json(util::bytesToBase64Url(seed)));
      Loaded loaded;
      loaded.key = fromSeed(seed);
      loaded.seed = seed;
      return Result<Loaded, InvalidKey>::ok(std::move(loaded));
    }
    if (!existing->is_string()) {
      return Result<Loaded, InvalidKey>::err(invalid(key, "stored home key is not a string"));
    }
    auto seed = util::base64UrlToBytes(existing->get<std::string>());
    if (!seed || seed->size() != SEED_BYTES) {
      return Result<Loaded, InvalidKey>::err(invalid(key, "expected a 32-byte base64url key"));
    }
    Loaded loaded;
    loaded.key = fromSeed(*seed);
    loaded.seed = *seed;
    return Result<Loaded, InvalidKey>::ok(std::move(loaded));
  });
}

}  // namespace lazycode::schema::machine::identity

namespace lazycode::schema {

machine::identity::InvalidKey Codec<machine::identity::InvalidKey>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("_tag") != machine::identity::InvalidKey::type) {
    fields.fail("_tag", "expected " + std::string(machine::identity::InvalidKey::type));
  }
  machine::identity::InvalidKey out;
  out.file = fields.required<std::string>("file");
  out.reason = fields.required<std::string>("reason");
  return out;
}

Json Codec<machine::identity::InvalidKey>::encode(const machine::identity::InvalidKey &value) {
  Json out = Json::object();
  out["_tag"] = machine::identity::InvalidKey::type;
  out["file"] = value.file;
  out["reason"] = value.reason;
  return out;
}

}  // namespace lazycode::schema
