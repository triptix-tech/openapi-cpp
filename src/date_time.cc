#include "openapi/date_time.h"

#include <cstdlib>
#include <algorithm>
#include <ostream>

#include "fmt/chrono.h"
#include "fmt/format.h"

#include "utl/verify.h"

#include "openapi/bad_request_exception.h"

#include "date/date.h"
#include "date/tz.h"

namespace openapi {

std::ostream& operator<<(std::ostream& out, date_time_t const& t) {
  utl::verify(t.offset_ == std::chrono::minutes{0}, "offset not supported yet");
  out << date::format("%FT%TZ", t.time_);
  return out;
}

date_time_t now() {
  return std::chrono::time_point_cast<std::chrono::seconds>(
      std::chrono::system_clock::now());
}

void parse(std::string_view s, date_time_t& v) {
  auto in = std::istringstream{std::string{s}};

  auto tp = date::sys_time<std::chrono::milliseconds>{};
  in >> date::parse("%FT%TZ", tp);

  if (!in.fail() && in.peek() == std::char_traits<char>::eof()) {
    v = tp;
    return;
  }

  auto offset = std::chrono::minutes{};
  in.clear();
  in.str(std::string{s});
  in >> date::parse("%FT%T%Ez", tp, offset);
  if (!in.fail() && in.peek() == std::char_traits<char>::eof()) {
    v = {tp, offset};
    return;
  }

  in.clear();
  in.str(std::string{s});
  in >> date::parse("%FT%H:%MZ", tp);
  if (!in.fail() && in.peek() == std::char_traits<char>::eof()) {
    v = tp;
    return;
  }

  in.clear();
  in.str(std::string{s});
  in >> date::parse("%FT%H:%M%Ez", tp, offset);
  if (!in.fail() && in.peek() == std::char_traits<char>::eof()) {
    v = {tp, offset};
    return;
  }

  throw bad_request_exception{
      fmt::format("failed to parse timestamp \"{}\"", s)};
}

std::size_t format_date_time(date_time_t const v,
                             char* out,
                             std::size_t const size) {
  auto const offset_total_minutes = v.offset_.count();
  auto const offset_hours = offset_total_minutes / 60;
  auto const offset_minutes = std::abs(offset_total_minutes % 60);
  auto const n =
      v.offset_.count() == 0
          ? fmt::format_to_n(out, size, "{:%FT%T}Z", v.time_).size
          : fmt::format_to_n(out, size, "{:%FT%T}{:+03d}:{:02d}",
                             v.time_ + v.offset_, offset_hours, offset_minutes)
                .size;
  return std::min(n, size);
}

std::string format_date_time(date_time_t const v) {
  char buf[64];
  return std::string{buf, format_date_time(v, buf, sizeof(buf))};
}

}  // namespace openapi