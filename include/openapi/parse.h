#pragma once

#include "boost/url/params_view.hpp"

#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "utl/parser/arg_parser.h"
#include "utl/verify.h"

#include "openapi/bad_request_exception.h"
#include "openapi/date_time.h"

namespace openapi {

template <typename T>
struct is_optional : std::false_type {};

template <typename T>
struct is_optional<std::optional<T>> : std::true_type {};

template <typename T>
constexpr inline auto const is_optional_v = is_optional<T>::value;

template <class T>
concept Primitive =
    std::is_same_v<T, std::int64_t> || std::is_same_v<T, double> ||
    std::is_same_v<T, bool> || std::is_same_v<T, std::string>;

template <Primitive T>
void parse(std::string_view s, T& v) {
  auto cs = utl::cstr{s};
  utl::parse_arg(cs, v);
}

template <typename T>
concept Enum = std::is_scoped_enum_v<T>;

template <Enum T>
T parse_enum(std::string_view const s) {
  auto v = T{};
  parse_enum(s, v);
  return v;
}

template <Enum T>
void parse(std::string_view s, T& v) {
  try {
    parse_enum(s, v);
  } catch (std::exception const& e) {
    throw bad_request_exception{e.what()};
  }
}

inline void parse(std::string_view s, std::string_view& v) { v = s; }

template <typename T>
void parse(std::string_view s, std::vector<T>& v) {
  utl::for_each_token(
      s, ',', [&](auto&& token) { parse(token.view(), v.emplace_back()); });
}

template <typename T>
void parse(std::string_view s, std::optional<T>& v) {
  auto x = T{};
  parse(s, x);
  v = x;
}

template <typename T>
T parse_param(boost::urls::params_view const& params,
              std::string_view name,
              std::optional<T> const& default_value = std::nullopt,
              bool const allow_missing = false) {
  auto const it = params.find(name);
  if (it != params.end()) {
    auto v = T{};
    try {
      parse((*it).value, v);
    } catch (bad_request_exception const& e) {
      throw bad_request_exception{
          fmt::format("parameter \"{}\": {}", name, e.what())};
    }
    return v;
  } else {
    if constexpr (!is_optional_v<T>) {
      if (!default_value.has_value() && !allow_missing) {
        throw bad_request_exception{fmt::format("missing parameter: {}", name)};
      }
    }
  }
  return default_value.has_value() ? T{*default_value} : T{};
}

template <typename Make>
auto parse_field_filter(boost::urls::params_view const& params, Make&& make)
    -> std::optional<decltype(make(std::string_view{}, std::string_view{}))> {
  auto const with = params.find("withFields");
  auto const without = params.find("withoutFields");
  if (with == params.end() && without == params.end()) {
    return std::nullopt;
  }
  return make(with == params.end() ? std::string{} : (*with).value,
              without == params.end() ? std::string{} : (*without).value);
}

}  // namespace openapi