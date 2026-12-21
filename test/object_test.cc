#include <string>
#include <string_view>

#include "gtest/gtest.h"

#include "yaml-cpp/yaml.h"

#include "cista/hash.h"

#include "boost/url.hpp"

#include "utl/verify.h"

#include "openapi/gen_types.h"
#include "openapi/parse.h"

#include "pet-api/pet-api.h"

using namespace openapi;
using namespace pet;

TEST(openapi, roundtrip) {
  auto const val = Item{
      .x_ = StatusEnum::OFF, .y_ = Pets{PetsEnum::A, PetsEnum::B}, .z_ = 0};
  auto vx = Item{};
  from_json(to_json(val), vx);
  EXPECT_EQ(val, vx);
}

TEST(openapi, param_enum) {
  auto const v = parse_param<std::optional<StatusEnum>>(
      boost::urls::url_view{"/items?status=OFF"}.params(), "status");
  ASSERT_TRUE(v.has_value());
  EXPECT_EQ(StatusEnum::OFF, *v);
}

TEST(openapi, param_enum_unknown_value) {
  try {
    parse_param<std::optional<StatusEnum>>(
        boost::urls::url_view{"/items?status=OF"}.params(), "status");
    FAIL() << "expected bad_request_exception";
  } catch (bad_request_exception const& e) {
    EXPECT_EQ(R"(parameter "status": invalid value "OF" for enum StatusEnum, )"
              R"(expected one of: ON, OFF)",
              std::string_view{e.what()});
  }
}

// Enums are also converted from JSON for responses and internal decoding,
// where an unknown value is not the client's fault.
TEST(openapi, json_enum_unknown_value_is_no_bad_request) {
  try {
    auto item = Item{};
    from_json(R"({"x": "OF", "y": ["A"]})", item);
    FAIL() << "expected exception";
  } catch (bad_request_exception const&) {
    FAIL() << "enum error from JSON must not be a bad request";
  } catch (std::exception const& e) {
    EXPECT_EQ(
        R"(invalid value "OF" for enum StatusEnum, expected one of: ON, OFF)",
        std::string_view{e.what()});
  }
}

// Shop with a nested Point (location), an optional second Point (entrance)
// and a list of Items. The field filter works on keys at any depth.
Shop make_shop() {
  return Shop{
      .name_ = "Corner",
      .location_ = Point{.lat_ = 49.5, .lon_ = 8.25, .name_ = "front"},
      .entrance_ = Point{.lat_ = 49.75, .lon_ = 8.5},
      .items_ = {Item{.x_ = StatusEnum::ON, .y_ = Pets{PetsEnum::A}, .z_ = 3},
                 Item{.x_ = StatusEnum::OFF, .y_ = Pets{}}}};
}

std::string write(Shop const& s,
                  std::string_view const with,
                  std::string_view const without) {
  auto const f = pet::make_field_filter(with, without);
  return to_json(s, &f);
}

// Without a filter (and with an empty one) the writer emits every member in
// declaration order, skips empty optionals (Point::name of the entrance,
// Item::z of the second item) and the output reads back to the same object.
TEST(openapi, field_filter_none) {
  auto const shop = make_shop();
  auto const plain = to_json(shop);
  EXPECT_EQ(
      R"({"name":"Corner","location":{"lat":49.5,"lon":8.25,"name":"front"},)"
      R"("entrance":{"lat":49.75,"lon":8.5},)"
      R"("items":[{"x":"ON","y":["A"],"z":3},{"x":"OFF","y":[]}]})",
      plain);

  auto back = Shop{};
  from_json(plain, back);
  EXPECT_EQ(shop, back);

  auto const empty = pet::make_field_filter("", "");
  EXPECT_EQ(plain, to_json(shop, &empty));
}

// withoutFields drops a key wherever it appears: "lat" in both Points, "y" in
// every Item. Everything else stays.
TEST(openapi, field_filter_without) {
  EXPECT_EQ(R"({"name":"Corner","location":{"lon":8.25,"name":"front"},)"
            R"("entrance":{"lon":8.5},"items":[{"x":"ON","z":3},{"x":"OFF"}]})",
            write(make_shop(), "", "lat,y"));
}

// withFields keeps a listed key wherever it appears and the objects and
// lists on the way to it: "lon" exists in both Points, so location and
// entrance stay with lon only; Item has no lon, so items and name are gone.
TEST(openapi, field_filter_with_leaf) {
  EXPECT_EQ(R"({"location":{"lon":8.25},"entrance":{"lon":8.5}})",
            write(make_shop(), "lon", ""));
}

// A listed key keeps its whole value: withFields=location writes the complete
// location Point (lat, lon, name) and nothing else.
TEST(openapi, field_filter_with_subtree) {
  EXPECT_EQ(R"({"location":{"lat":49.5,"lon":8.25,"name":"front"}})",
            write(make_shop(), "location", ""));
}

// withoutFields also applies inside a value kept by withFields: location
// without its name.
TEST(openapi, field_filter_with_and_without) {
  EXPECT_EQ(R"({"location":{"lat":49.5,"lon":8.25}})",
            write(make_shop(), "location", "name"));
}

// Keys inside list elements: withFields=x keeps the items list (Item has x)
// with x only in every element; empty entries in the list are ignored.
TEST(openapi, field_filter_with_list) {
  EXPECT_EQ(R"({"items":[{"x":"ON"},{"x":"OFF"}]})",
            write(make_shop(), ",x,", ""));
}

// Unknown key names are ignored, so removing a field from the API does not
// break clients that still list it: withoutFields=foo changes nothing,
// withFields=lon,foo is the same as withFields=lon, and withFields=foo keeps
// only what exists of the requested fields, i.e. nothing.
TEST(openapi, field_filter_unknown_key) {
  auto const shop = make_shop();
  EXPECT_EQ(to_json(shop), write(shop, "", "foo"));
  EXPECT_EQ(write(shop, "lon", ""), write(shop, "lon,foo", ""));
  EXPECT_EQ("{}", write(shop, "foo", ""));
}
