#pragma once
#include "linux_options.hpp"
namespace sr::windows_host {
struct Options {linux_host::Options runtime;std::vector<std::string> legacy;};
Options parse_options(const std::vector<std::string>& args);
std::string usage();
}
