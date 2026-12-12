#pragma once

#include <optional>
#include <span>
#include <vector>

#include "ClassList.hpp"

namespace rtti::cache {

void Save(std::span<const ClassRow> rows);
std::optional<std::vector<ClassRow>> Load();

}
