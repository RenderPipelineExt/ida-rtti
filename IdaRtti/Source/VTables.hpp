#pragma once

#include <vector>

#include "Image.hpp"
#include "Model.hpp"

namespace rtti {

u32 CountMethods(const Image& image, ea_t address);
usize MatchSubobject(const ClassInfo& info, i64 offset, std::vector<usize>& claimedVirtualBases);

}
