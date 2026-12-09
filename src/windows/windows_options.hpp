#pragma once
#include "linux_options.hpp"
namespace sr::windows_host {
struct Options {linux_host::Options runtime;bool presentation_check=false;};
Options parse_options(const std::vector<std::string>& args);
std::string usage();
}
