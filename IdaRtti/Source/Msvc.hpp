#pragma once

#include "Image.hpp"
#include "Model.hpp"

namespace rtti::msvc {

ScanOutcome Scan(const Image& image, ScanResult& result);

}
