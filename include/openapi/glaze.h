#pragma once

#include <cstddef>
#include <cstdint>
#include <algorithm>
#include <exception>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "glaze/glaze.hpp"

#include "utl/verify.h"

#include "openapi/date_time.h"
#include "openapi/field_filter.h"

template <>
struct glz::to<glz::JSON, openapi::date_time_t> {
  template <auto Opts>
  static void op(openapi::date_time_t const& value,
                 glz::is_context auto&&,
                 auto&& b,
                 auto& ix) {
    char buf[66];
    buf[0] = '"';
    auto const n = std::min(fmt::format_to_n(buf + 1, 64U, "{}", value).size,
                            std::size_t{64U});
    buf[n + 1] = '"';
    glz::dump(std::string_view{buf, n + 2U}, b, ix);
  }
};

namespace openapi {

inline thread_local std::string glaze_read_error;

template <auto Opts, typename T, typename Fn>
void glaze_read_string(T& value,
                       glz::is_context auto&& ctx,
                       auto&& it,
                       auto&& end,
                       glz::error_code const error,
                       Fn&& convert) {
  auto s = std::string{};
  glz::parse<glz::JSON>::op<Opts>(s, ctx, it, end);
  if (bool(ctx.error)) {
    return;
  }
  try {
    convert(s, value);
  } catch (std::exception const& e) {
    glaze_read_error = e.what();
    ctx.error = error;
    ctx.custom_error_message = glaze_read_error;
  }
}

template <typename T>
struct glaze_enum_reader {
  template <auto Opts>
  static void op(T& value, glz::is_context auto&& ctx, auto&& it, auto&& end) {
    glaze_read_string<Opts>(
        value, ctx, it, end, glz::error_code::unexpected_enum,
        [](std::string_view const s, T& x) { parse_enum(s, x); });
  }
};

}  // namespace openapi

template <>
struct glz::from<glz::JSON, openapi::date_time_t> {
  template <auto Opts>
  static void op(openapi::date_time_t& value,
                 glz::is_context auto&& ctx,
                 auto&& it,
                 auto&& end) {
    openapi::glaze_read_string<Opts>(
        value, ctx, it, end, glz::error_code::parse_error,
        [](std::string_view const s, openapi::date_time_t& x) {
          openapi::parse(s, x);
        });
  }
};

namespace openapi {

struct glaze_opts : glz::opts {
  bool escape_control_characters = true;
};

constexpr auto glaze_read_opts = [] {
  auto o = glz::opts{};
  o.null_terminated = false;
  o.error_on_unknown_keys = false;
  o.error_on_missing_keys = true;
  return o;
}();

template <typename T>
void glaze_read(std::string_view const s, T& x) {
  auto const ec = glz::read<glaze_read_opts>(x, s);
  if (ec) {
    throw std::runtime_error{ec.custom_error_message.empty()
                                 ? glz::format_error(ec, s)
                                 : std::string{ec.custom_error_message}};
  }
}

template <typename T>
struct element {
  using type = T;
};

template <typename T>
struct element<std::optional<T>> : element<T> {};

template <typename T>
struct element<std::vector<T>> : element<T> {};

template <typename Tables, typename Filter>
struct glaze_write_context : glz::context {
  template <typename T, std::size_t I>
  auto skip_member(auto const&) {
    struct skip {
      explicit operator bool() const { return is_skipped_; }
      ~skip() {
        if (is_write_all_) {
          ctx_.keep_all_ = false;
        }
      }
      glaze_write_context& ctx_;
      bool is_skipped_;
      bool is_write_all_;
    };
    if (filter_ == nullptr) {
      return skip{*this, false, false};
    }
    static constexpr auto key = static_cast<std::uint16_t>(
        std::ranges::lower_bound(Tables::names, glz::reflect<T>::keys[I]) -
        begin(Tables::names));
    static constexpr auto child =
        Tables::template type_id<typename element<glz::field_t<T, I>>::type>;
    auto const d = filter_->template decide<key, child>(keep_all_);
    auto const is_write_all = d == field_decision::kWriteAll;
    keep_all_ = keep_all_ || is_write_all;
    return skip{*this, d == field_decision::kSkip, is_write_all};
  }

  Filter const* filter_{nullptr};
  bool keep_all_{false};
};

template <typename Tables, typename T, typename Filter>
std::string glaze_write(T const& x, Filter const* const filter) {
  thread_local auto size_hint = std::size_t{1024U};
  auto out = std::string{};
  out.resize_and_overwrite(size_hint,
                           [](char*, std::size_t const n) { return n; });
  auto ctx = glaze_write_context<Tables, Filter>{};
  ctx.filter_ = filter;
  auto const ec = glz::write<glaze_opts{}>(x, out, ctx);
  utl::verify(!ec, "glaze write failed");
  size_hint =
      std::max(size_hint - size_hint / 8U, out.size() + out.size() / 4U);
  return out;
}

}  // namespace openapi
