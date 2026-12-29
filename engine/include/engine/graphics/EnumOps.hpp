#pragma once

#include <type_traits>

namespace engine::graphics {

template <typename E> inline constexpr bool kEnableBitmaskOps = false;

template <typename E>
concept BitmaskEnum = std::is_enum_v<E> && kEnableBitmaskOps<E>;

template <BitmaskEnum E> constexpr E operator~(E a) noexcept {
  using U = std::underlying_type_t<E>;
  return static_cast<E>(~static_cast<U>(a));
}

template <BitmaskEnum E> constexpr E operator|(E a, E b) noexcept {
  using U = std::underlying_type_t<E>;
  return static_cast<E>(static_cast<U>(a) | static_cast<U>(b));
}

template <BitmaskEnum E> constexpr E operator&(E a, E b) noexcept {
  using U = std::underlying_type_t<E>;
  return static_cast<E>(static_cast<U>(a) & static_cast<U>(b));
}

template <BitmaskEnum E> constexpr E operator^(E a, E b) noexcept {
  using U = std::underlying_type_t<E>;
  return static_cast<E>(static_cast<U>(a) ^ static_cast<U>(b));
}

template <BitmaskEnum E> constexpr E &operator|=(E &a, E b) noexcept {
  a = a | b;
  return a;
}

template <BitmaskEnum E> constexpr E &operator&=(E &a, E b) noexcept {
  a = a & b;
  return a;
}

template <BitmaskEnum E> constexpr E &operator^=(E &a, E b) noexcept {
  a = a ^ b;
  return a;
}

} // namespace engine::graphics
