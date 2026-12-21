#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "openapi/gen_types.h"

int main(int argc, char** argv) {
  if (argc < 7) {
    std::cout << "usage: openapi-generator [OPENAPI.YML] [/PATH/TO/HEADER.h] "
                 "[/PATH/TO/SOURCE.cc] [NAMESPACE] [/PATH/TO/GLAZE_SOURCE.cc] "
                 "[/PATH/TO/GLAZE_READ_SOURCE.cc] [READ_TYPE...]\n";
    return 1;
  }

  auto const root = YAML::LoadFile(argv[1]);
  auto header = std::ofstream{argv[2]};
  auto source = std::ofstream{argv[3]};
  auto glaze = std::ofstream{argv[5]};
  auto glaze_read = std::ofstream{argv[6]};
  auto read_types = std::vector<std::string>{};
  for (auto i = 7; i < argc; ++i) {
    read_types.emplace_back(argv[i]);
  }
  openapi::write_types(root, argv[2], argv[4], header, source, glaze,
                       glaze_read, read_types);
}
