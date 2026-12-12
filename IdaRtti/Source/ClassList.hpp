#pragma once

#include <array>
#include <string>
#include <vector>

#include "Model.hpp"

namespace rtti {

constexpr usize kClassColumnCount = 7;

struct ClassRow {
    ea_t address;
    std::array<std::string, kClassColumnCount> columns;
};

std::vector<ClassRow> BuildClassRows(const ScanResult& result);
void ShowClassList(std::vector<ClassRow> rows);

}
