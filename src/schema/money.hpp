#pragma once

namespace lazycode::schema::money {

// Dollars, as used for per-million-token prices.
using USD = double;
using USDPerMillionTokens = double;

inline constexpr USD USDZero = 0;
inline constexpr USDPerMillionTokens USDPerMillionTokensZero = 0;

}  // namespace lazycode::schema::money
