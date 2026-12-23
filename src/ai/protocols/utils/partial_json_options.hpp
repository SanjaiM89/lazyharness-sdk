#pragma once

namespace lazycode::ai::protocols::utils::partial_json {

// Bit flags controlling which values may be parsed partially.
struct Allow {
  // Partial strings like `"hello \u12` parsed as `"hello `.
  static constexpr int STR = 0b000000001;
  // Partial numbers like `123.` parsed as `123`.
  static constexpr int NUM = 0b000000010;
  // Partial arrays like `[1, 2,` parsed as `[1, 2]`.
  static constexpr int ARR = 0b000000100;
  // Partial objects like `{"a": 1, "b":` parsed as `{"a": 1}`.
  static constexpr int OBJ = 0b000001000;
  // `nu` parsed as `null`.
  static constexpr int NULL_ = 0b000010000;
  // `tr` parsed as `true`, `fa` as `false`.
  static constexpr int BOOL = 0b000100000;
  // `Na` parsed as `NaN` (capitalized because glibc defines NAN).
  static constexpr int NaN = 0b001000000;
  // `Inf` parsed as `Infinity` (capitalized because glibc defines INFINITY).
  static constexpr int Infinity = 0b010000000;
  // `-Inf` parsed as `-Infinity`.
  static constexpr int _INFINITY = 0b100000000;

  static constexpr int INF = Infinity | _INFINITY;
  static constexpr int SPECIAL = NULL_ | BOOL | INF | NaN;
  static constexpr int ATOM = STR | NUM | SPECIAL;
  static constexpr int COLLECTION = ARR | OBJ;
  static constexpr int ALL = ATOM | COLLECTION;
};

inline constexpr int STR = Allow::STR;
inline constexpr int NUM = Allow::NUM;
inline constexpr int ARR = Allow::ARR;
inline constexpr int OBJ = Allow::OBJ;
inline constexpr int NULL_VALUE = Allow::NULL_;
inline constexpr int BOOL = Allow::BOOL;
inline constexpr int NaN = Allow::NaN;
inline constexpr int Infinity = Allow::Infinity;
inline constexpr int NEGATIVE_INFINITY = Allow::_INFINITY;
inline constexpr int INF = Allow::INF;
inline constexpr int SPECIAL = Allow::SPECIAL;
inline constexpr int ATOM = Allow::ATOM;
inline constexpr int COLLECTION = Allow::COLLECTION;
inline constexpr int ALL = Allow::ALL;

}  // namespace lazycode::ai::protocols::utils::partial_json
