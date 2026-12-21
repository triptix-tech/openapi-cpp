#include "openapi/gen_types.h"

#include <algorithm>
#include <ranges>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "fmt/format.h"
#include "fmt/ranges.h"

#include "mustache.hpp"

#include "cista/hash.h"

#include "utl/erase_duplicates.h"
#include "utl/helpers/algorithm.h"
#include "utl/read_file.h"
#include "utl/to_vec.h"
#include "utl/verify.h"

namespace openapi {

namespace mu = kainjow::mustache;

enum class type {
  kBoolean,
  kInteger,
  kNumber,
  kString,
  kArray,
  kObject,
  kDate
};

type to_type(YAML::Node const& schema) {
  auto const s = schema["type"].as<std::string_view>();
  auto const format_node = schema["format"];
  auto const format =
      format_node.IsDefined() ? format_node.as<std::string_view>() : "";
  switch (cista::hash(s)) {
    case cista::hash("date-time"):;
    case cista::hash("integer"): return type::kInteger;
    case cista::hash("number"): return type::kNumber;
    case cista::hash("string"):
      if (format.empty()) {
        return type::kString;
      } else if (format == "date-time") {
        return type::kDate;
      } else {
        throw utl::fail("unknown format {}", format);
      }
    case cista::hash("array"): return type::kArray;
    case cista::hash("boolean"): return type::kBoolean;
    case cista::hash("object"): return type::kObject;
    default: throw utl::fail("invalid type {}", s);
  }
}

std::string_view to_cpp(type const t) {
  switch (t) {
    case type::kDate: return "openapi::date_time_t";
    case type::kInteger: return "std::int64_t";
    case type::kNumber: return "double";
    case type::kString: return "std::string";
    case type::kBoolean: return "bool";
    case type::kArray: return "std::vector";
    case type::kObject: return "std::map<std::string, std::uint64_t>";
    default: std::unreachable();
  }
}

std::string ref_name(YAML::Node const& ref) {
  return ref.as<std::string>().substr(
      std::string_view{"#/components/schemas/"}.size());
}

YAML::Node resolve_schema(YAML::Node const& root, YAML::Node const& schema) {
  auto const ref = schema["$ref"];
  return ref.IsDefined() ? root["components"]["schemas"][ref_name(ref)]
                         : schema;
}

std::string get_type(YAML::Node const& root,
                     std::string_view name,
                     YAML::Node const& schema,
                     bool const required = true) {
  auto const optional = [&](std::string const& t) {
    return required || schema["default"].IsDefined()
               ? t
               : fmt::format("std::optional<{}>", t);
  };
  if (auto const ref = schema["$ref"]; ref.IsDefined()) {
    return optional(ref_name(ref) +
                    (resolve_schema(root, schema)["enum"] ? "Enum" : ""));
  }
  auto const t = schema["enum"] ? std::string{name} + "Enum"
                                : std::string{to_cpp(to_type(schema))};
  auto const items = schema["items"];
  return optional(items.IsDefined()
                      ? fmt::format("{}<{}>", t, get_type(root, name, items))
                      : t);
}

std::string child_struct(YAML::Node const& root, YAML::Node const& schema) {
  auto const resolved = resolve_schema(root, schema);
  if (resolved["enum"].IsDefined() || !resolved["type"].IsDefined()) {
    return {};
  }
  switch (to_type(resolved)) {
    case type::kObject:
      return schema["$ref"].IsDefined() ? ref_name(schema["$ref"]) : "";
    case type::kArray: return child_struct(root, resolved["items"]);
    default: return {};
  }
}

bool is_required(YAML::Node const& n) {
  return n["required"].IsDefined() && n["required"].as<bool>();
}

std::string gen_value(YAML::Node const& root,
                      std::string_view name,
                      YAML::Node const& schema,
                      YAML::Node const& v) {
  if (auto const ref = schema["$ref"]; ref.IsDefined()) {
    return gen_value(root, ref_name(ref), resolve_schema(root, schema), v);
  }
  if (schema["enum"]) {
    return fmt::format("{}Enum::{}", name, v.as<std::string>());
  }
  switch (to_type(schema)) {
    case type::kArray:
      return fmt::format(
          "{}{{{}}}", get_type(root, name, schema),
          fmt::join(v | std::views::transform([&](YAML::Node const& x) {
                      return gen_value(root, name, schema["items"], x);
                    }),
                    ","));
    case type::kString: return fmt::format("\"{}\"", v.as<std::string>());
    default: return v.as<std::string>();
  }
}

std::string read_template(std::string_view name) {
  auto const path = fmt::format("{}/{}.mustache", OPENAPI_TEMPLATE_DIR, name);
  auto t = utl::read_file(path.c_str());
  utl::verify(t.has_value(), "template {} not found", path);
  return *t;
}

mu::list list_of(std::vector<mu::object> v) {
  for (auto i = 0U; i != v.size(); ++i) {
    v[i]["first"] = i == 0U;
    v[i]["last"] = i + 1U == v.size();
  }
  return {begin(v), end(v)};
}

struct generator {
  mu::object member(std::string const& key,
                    bool const required,
                    YAML::Node const& schema) const {
    auto const d = schema["default"];
    return {{"key", key},
            {"type", get_type(root_, key, schema, required)},
            {"value", d.IsDefined() ? gen_value(root_, key, schema, d) : ""}};
  }

  bool add_enum(std::string const& name, YAML::Node const& schema) {
    if (schema["$ref"].IsDefined() || !schema["enum"].IsDefined()) {
      return false;
    }
    auto const values = utl::to_vec(schema["enum"], [](YAML::Node const& e) {
      return e.as<std::string>();
    });
    entities_.push_back(
        {{"enum", true},
         {"name", name + "Enum"},
         {"values",
          list_of(utl::to_vec(
              values, [](auto const& v) { return mu::object{{"value", v}}; }))},
         {"values_str", fmt::format("{}", fmt::join(values, ", "))}});
    return true;
  }

  void add_type(std::string const& name, YAML::Node const& schema) {
    if (schema["$ref"].IsDefined() || add_enum(name, schema)) {
      return;
    }
    for (auto const& p : schema["properties"]) {
      add_enum(p.first.as<std::string>(),
               schema["items"].IsDefined() ? schema["items"] : p.second);
    }
    switch (to_type(schema)) {
      case type::kObject: {
        auto const required = utl::to_vec(
            schema["required"],
            [](YAML::Node const& r) { return r.as<std::string>(); });
        auto& s = structs_.emplace_back(name, member_children{});
        auto members = utl::to_vec(schema["properties"], [&](auto const& p) {
          auto const key = p.first.template as<std::string>();
          auto const is_req =
              std::ranges::contains(required, key) || is_required(p.second);
          s.second.emplace_back(key, child_struct(root_, p.second));
          auto m = member(key, is_req, p.second);
          m["required"] = is_req && !p.second["default"].IsDefined();
          return m;
        });
        entities_.push_back({{"struct", true},
                             {"name", name},
                             {"read", read_.contains(name)},
                             {"members", list_of(members)}});
        types_.push_back(name);
        break;
      }
      case type::kArray: {
        add_enum(name, schema["items"]);
        auto const t = get_type(root_, name, schema);
        auto const is_new = array_types_.insert(t).second;
        entities_.push_back({{"array", true},
                             {"name", name},
                             {"type", t},
                             {"first_alias", is_new},
                             {"read", read_.contains(name)}});
        if (is_new) {
          types_.push_back(name);
        }
        break;
      }
      default:
        entities_.push_back({{"alias", true},
                             {"name", name},
                             {"type", get_type(root_, name, schema)}});
    }
  }

  void add_params(YAML::Node const& op) {
    auto const members =
        utl::to_vec(op["parameters"], [&](YAML::Node const& p) {
          auto const key = p["name"].as<std::string>();
          auto const schema = p["schema"];
          add_enum(key, schema["items"].IsDefined() ? schema["items"] : schema);
          auto const optional =
              !is_required(p) && !schema["default"].IsDefined();
          auto const deref = optional ? "*" : "";
          auto const is_bool = schema["type"].IsDefined() &&
                               schema["type"].as<std::string>() == "boolean";
          auto m = member(key, is_required(p), schema);
          auto const& value = m["value"].string_value();
          m["init"] = value.empty() ? "{}" : value;
          m["optional"] = optional;
          m["arg"] = is_bool ? fmt::format("{}{}_", deref, key)
                             : fmt::format("fmt::streamed({}{}_)", deref, key);
          return m;
        });
    entities_.push_back(
        {{"params", true},
         {"name", op["operationId"].as<std::string>() + "_params"},
         {"has_members", !members.empty()},
         {"members", list_of(members)}});
  }

  using member_children = std::vector<std::pair<std::string, std::string>>;

  YAML::Node const& root_;
  std::set<std::string> read_{};
  std::vector<mu::object> entities_{};
  std::vector<std::string> types_{};
  std::set<std::string> array_types_{};
  std::vector<std::pair<std::string, member_children>> structs_{};
};

void write_types(YAML::Node const& root,
                 std::string_view path_to_header,
                 std::string_view ns,
                 std::ostream& header,
                 std::ostream& source,
                 std::ostream& write,
                 std::ostream& read,
                 std::vector<std::string> const& read_types) {
  auto g = generator{.root_ = root};
  for (auto const& path : root["paths"]) {
    for (auto const& method : path.second) {
      if (auto const body = method.second["requestBody"]; body.IsDefined()) {
        auto const ref = body["content"]["application/json"]["schema"]["$ref"];
        utl::verify(ref.IsDefined(), "requestBody schema has to be a $ref");
        g.read_.emplace(ref_name(ref));
      }
    }
  }
  g.read_.insert(begin(read_types), end(read_types));

  for (auto const& c : root["components"]["schemas"]) {
    g.add_type(c.first.as<std::string>(), c.second);
  }
  for (auto const& path : root["paths"]) {
    for (auto const& method : path.second) {
      g.add_params(method.second);
      for (auto const& r : method.second["responses"]) {
        g.add_type(method.second["operationId"].as<std::string>() + "_response",
                   r.second["content"]["application/json"]["schema"]);
      }
    }
  }
  for (auto const& t : g.read_) {
    utl::verify(std::ranges::contains(g.types_, t), "unknown read type {}", t);
  }

  auto keys = utl::to_vec(g.structs_ | std::views::values | std::views::join |
                          std::views::keys);
  utl::erase_duplicates(keys);
  auto const key_id = [&](std::string const& key) {
    return std::ranges::lower_bound(keys, key) - begin(keys);
  };
  auto const struct_id = [&](std::string const& name) -> long {
    auto const it = utl::find_if(
        g.structs_, [&](auto const& s) { return s.first == name; });
    return it == end(g.structs_) ? -1 : it - begin(g.structs_);
  };

  auto subtree_keys = std::vector<std::set<long>>(g.structs_.size());
  for (auto changed = true; changed;) {
    changed = false;
    for (auto i = 0U; i != g.structs_.size(); ++i) {
      for (auto const& [key, child] : g.structs_[i].second) {
        changed |= subtree_keys[i].insert(key_id(key)).second;
        if (auto const c = struct_id(child); c >= 0) {
          for (auto const k : subtree_keys[static_cast<std::size_t>(c)]) {
            changed |= subtree_keys[i].insert(k).second;
          }
        }
      }
    }
  }

  auto types = mu::list{};
  auto subtree = mu::list{};
  for (auto i = 0U; i != g.structs_.size(); ++i) {
    types.emplace_back(mu::object{{"name", g.structs_[i].first},
                                  {"index", std::to_string(i)}});
    if (!subtree_keys[i].empty()) {
      subtree.emplace_back(mu::object{
          {"index", std::to_string(i)},
          {"keys", fmt::format("{}", fmt::join(subtree_keys[i], ", "))}});
    }
  }

  auto const names = [](auto const& v) {
    return list_of(
        utl::to_vec(v, [](auto const& x) { return mu::object{{"name", x}}; }));
  };

  auto const data = mu::data{mu::object{
      {"ns", std::string{ns}},
      {"header", std::string{path_to_header}},
      {"n_keys", std::to_string(keys.size())},
      {"n_structs", std::to_string(g.structs_.size())},
      {"entities", mu::list{begin(g.entities_), end(g.entities_)}},
      {"types", types},
      {"field_names", names(keys)},
      {"subtree_keys", subtree},
      {"to_json", names(g.types_)},
      {"from_json", names(g.read_)},
      {"glaze", mu::partial{[] { return read_template("glaze"); }}}}};

  for (auto const& [name, out] :
       {std::pair{"header", &header}, std::pair{"source", &source},
        std::pair{"write", &write}, std::pair{"read", &read}}) {
    auto m = mu::mustache{read_template(name)};
    utl::verify(m.is_valid(), "invalid template: {}", m.error_message());
    m.set_custom_escape([](std::string const& s) { return s; });
    *out << m.render(data);
  }
}

}  // namespace openapi
