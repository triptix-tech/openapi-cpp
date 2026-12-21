#pragma once

#include <cstddef>
#include <cstdint>
#include <algorithm>
#include <array>
#include <bitset>
#include <string_view>

namespace openapi {

enum class field_decision : std::uint8_t { kSkip, kWrite, kWriteAll };

template <std::size_t NKeys, std::size_t NTypes>
struct field_filter {
  template <std::uint16_t Key, std::int16_t Child>
  field_decision decide(bool const keep_all) const {
    if (without_[Key]) {
      return field_decision::kSkip;
    }
    if (!has_with_ || keep_all) {
      return field_decision::kWrite;
    }
    if (with_[Key]) {
      return field_decision::kWriteAll;
    }
    if constexpr (Child >= 0) {
      return is_ancestor_[static_cast<std::size_t>(Child)]
                 ? field_decision::kWrite
                 : field_decision::kSkip;
    } else {
      return field_decision::kSkip;
    }
  }

  std::bitset<NKeys> without_;
  std::bitset<NKeys> with_;
  std::bitset<NTypes> is_ancestor_;
  bool has_with_{false};
};

template <std::size_t NKeys, std::size_t NTypes>
field_filter<NKeys, NTypes> make_field_filter(
    std::string_view const with_fields,
    std::string_view const without_fields,
    std::array<std::string_view, NKeys> const& names,
    std::array<std::bitset<NKeys>, NTypes> const& subtree_keys) {
  auto f = field_filter<NKeys, NTypes>{};

  auto const parse = [&](std::string_view list, std::bitset<NKeys>& bits) {
    auto n = 0U;
    while (!list.empty()) {
      auto const comma = list.find(',');
      auto const name = list.substr(0U, comma);
      list = comma == std::string_view::npos ? std::string_view{}
                                             : list.substr(comma + 1U);
      if (name.empty()) {
        continue;
      }
      ++n;
      auto const it = std::lower_bound(begin(names), end(names), name);
      if (it != end(names) && *it == name) {
        bits.set(static_cast<std::size_t>(it - begin(names)));
      }
    }
    return n;
  };
  parse(without_fields, f.without_);
  f.has_with_ = parse(with_fields, f.with_) != 0U;

  if (f.has_with_) {
    for (auto t = 0U; t != NTypes; ++t) {
      f.is_ancestor_[t] = (subtree_keys[t] & f.with_).any();
    }
  }
  return f;
}

}  // namespace openapi
