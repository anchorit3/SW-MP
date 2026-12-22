#pragma once

#include <string>

namespace swmp {

std::string Utf8ToCp1250(const std::string& utf8);
std::string Cp1250ToUtf8(const std::string& cp1250);

}
