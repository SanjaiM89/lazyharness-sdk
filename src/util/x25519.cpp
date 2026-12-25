#include "util/x25519.hpp"

#include <cmath>
#include <string>
#include <stdexcept>

namespace lazycode::util::x25519 {
namespace {

using Field = std::array<double, 16>;

constexpr Field A24 = {0xdb41, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

int32_t toInt32(double value) {
  if (!std::isfinite(value)) return 0;
  double t = std::trunc(value);
  t = std::fmod(t, 4294967296.0);
  if (t < 0) t += 4294967296.0;
  const uint32_t bits = static_cast<uint32_t>(t);
  return static_cast<int32_t>(bits);
}

void carry(Field &o) {
  double c = 1;
  for (int i = 0; i < 16; ++i) {
    const double v = o[i] + c + 65535;
    c = std::floor(v / 65536);
    o[i] = v - c * 65536;
  }
  o[0] += c - 1 + 37 * (c - 1);
}

void select(Field &p, Field &q, int bit) {
  const int32_t mask = ~(bit - 1);
  for (int i = 0; i < 16; ++i) {
    const int32_t pi = toInt32(p[i]);
    const int32_t qi = toInt32(q[i]);
    const int32_t t = mask & (pi ^ qi);
    p[i] = pi ^ t;
    q[i] = qi ^ t;
  }
}

void add(Field &o, const Field &a, const Field &b) {
  for (int i = 0; i < 16; ++i) o[i] = a[i] + b[i];
}

void sub(Field &o, const Field &a, const Field &b) {
  for (int i = 0; i < 16; ++i) o[i] = a[i] - b[i];
}

void mul(Field &o, const Field &a, const Field &b) {
  std::array<double, 31> product{};
  for (int i = 0; i < 16; ++i)
    for (int j = 0; j < 16; ++j) product[i + j] += a[i] * b[j];
  for (int i = 0; i < 15; ++i) product[i] += 38 * product[i + 16];
  for (int i = 0; i < 16; ++i) o[i] = product[i];
  carry(o);
  carry(o);
}

void square(Field &o, const Field &a) { mul(o, a, a); }

void invert(Field &o, const Field &a) {
  Field c = a;
  for (int i = 253; i >= 0; --i) {
    square(c, c);
    if (i != 2 && i != 4) mul(c, c, a);
  }
  o = c;
}

Field unpack(std::span<const uint8_t> bytes) {
  Field o{};
  for (int i = 0; i < 16; ++i) o[i] = bytes[2 * i] + (bytes[2 * i + 1] << 8);
  o[15] = toInt32(o[15]) & 0x7fff;
  return o;
}

Key pack(const Field &n) {
  Field t = n;
  Field m{};
  carry(t);
  carry(t);
  carry(t);
  for (int j = 0; j < 2; ++j) {
    m[0] = t[0] - 0xffed;
    for (int i = 1; i < 15; ++i) {
      m[i] = t[i] - 0xffff - ((toInt32(m[i - 1]) >> 16) & 1);
      m[i - 1] = toInt32(m[i - 1]) & 0xffff;
    }
    m[15] = t[15] - 0x7fff - ((toInt32(m[14]) >> 16) & 1);
    const int borrow = (toInt32(m[15]) >> 16) & 1;
    m[14] = toInt32(m[14]) & 0xffff;
    select(t, m, 1 - borrow);
  }
  Key out{};
  for (int i = 0; i < 16; ++i) {
    out[2 * i] = static_cast<uint8_t>(toInt32(t[i]) & 0xff);
    out[2 * i + 1] = static_cast<uint8_t>((toInt32(t[i]) >> 8) & 0xff);
  }
  return out;
}

}  // namespace

Key scalarMult(std::span<const uint8_t> k, std::span<const uint8_t> u) {
  if (k.size() != 32 || u.size() != 32) {
    throw std::range_error("X25519 inputs must be 32 bytes, got " + std::to_string(k.size()) + " and " +
                           std::to_string(u.size()));
  }
  Key scalar{};
  for (size_t i = 0; i < 32; ++i) scalar[i] = k[i];
  scalar[0] &= 248;
  scalar[31] = static_cast<uint8_t>((scalar[31] & 127) | 64);
  const Field x1 = unpack(u);
  Field x2{1};
  Field z2{};
  Field x3 = x1;
  Field z3{1};
  Field a{}, aa{}, b{}, bb{}, e{}, c{}, d{}, da{}, cb{};
  int swap = 0;
  for (int t = 254; t >= 0; --t) {
    const int bit = (scalar[t >> 3] >> (t & 7)) & 1;
    swap ^= bit;
    select(x2, x3, swap);
    select(z2, z3, swap);
    swap = bit;
    add(a, x2, z2);
    square(aa, a);
    sub(b, x2, z2);
    square(bb, b);
    sub(e, aa, bb);
    add(c, x3, z3);
    sub(d, x3, z3);
    mul(da, d, a);
    mul(cb, c, b);
    add(x3, da, cb);
    square(x3, x3);
    sub(z3, da, cb);
    square(z3, z3);
    mul(z3, z3, x1);
    mul(x2, aa, bb);
    mul(z2, A24, e);
    add(z2, z2, aa);
    mul(z2, z2, e);
  }
  select(x2, x3, swap);
  select(z2, z3, swap);
  invert(z2, z2);
  mul(x2, x2, z2);
  return pack(x2);
}

Key derivePublicKey(std::span<const uint8_t> privateKey) { return scalarMult(privateKey, BASE); }

std::optional<Key> sharedSecret(std::span<const uint8_t> privateKey, std::span<const uint8_t> peerPublicKey) {
  if (privateKey.size() != 32 || peerPublicKey.size() != 32) return std::nullopt;
  return scalarMult(privateKey, peerPublicKey);
}

}  // namespace lazycode::util::x25519
