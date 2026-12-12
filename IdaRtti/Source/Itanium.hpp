#pragma once

#include "Image.hpp"
#include "Model.hpp"

namespace rtti::itanium {

ScanOutcome Scan(const Image& image, ScanResult& result);

}
