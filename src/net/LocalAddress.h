#pragma once

#include <string>
#include <vector>

namespace swmp {

bool IsVpnAddress(const std::string& address);
std::vector<std::string> PickShareableAddresses(const std::string& routed, const std::vector<std::string>& all);
std::vector<std::string> ShareableAddresses();

}
