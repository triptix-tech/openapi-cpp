#pragma once

#include <ostream>
#include <string>
#include <string_view>
#include <vector>

#include "yaml-cpp/yaml.h"

namespace openapi {

void write_types(YAML::Node const&,
                 std::string_view path_to_header,
                 std::string_view ns,
                 std::ostream& header,
                 std::ostream& source,
                 std::ostream& write,
                 std::ostream& read,
                 std::vector<std::string> const& read_types);

}  // namespace openapi
