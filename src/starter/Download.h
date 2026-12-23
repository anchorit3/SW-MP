#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace swmp::starter {

using Bytes = std::vector<uint8_t>;
using Progress = std::function<void(int percent)>;

bool Download(const std::string& url, Bytes& body, const Progress& progress = nullptr);

}
