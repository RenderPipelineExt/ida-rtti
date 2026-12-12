#include "ClassList.hpp"

#include <array>
#include <format>
#include <string>
#include <vector>

#include <kernwin.hpp>

namespace rtti {
namespace {

constexpr const char* kTitle = "RTTI classes";
constexpr std::array<i32, kClassColumnCount> kWidths = {
    CHCOL_EA | 16,
    CHCOL_DEC | 7,
    4,
    7,
    40,
    30,
    80,
};
constexpr std::array<const char*, kClassColumnCount> kHeaders = {
    "Address",
    "Methods",
    "Flags",
    "ABI",
    "Class",
    "Subobject",
    "Hierarchy",
};

class ClassList final : public chooser_t {
public:
    explicit ClassList(std::vector<ClassRow> rows);

    size_t idaapi get_count() const override;
    void idaapi get_row(qstrvec_t* out,
                        i32* outIcon,
                        chooser_item_attrs_t* outAttributes,
                        size_t index) const override;
    ea_t idaapi get_ea(size_t index) const override;

private:
    std::vector<ClassRow> m_rows;
};

ClassList::ClassList(std::vector<ClassRow> rows)
    : chooser_t(CH_RESTORE | CH_QFLT,
                static_cast<i32>(kClassColumnCount),
                kWidths.data(),
                kHeaders.data(),
                kTitle),
      m_rows(std::move(rows)) {}

size_t idaapi ClassList::get_count() const {
    return m_rows.size();
}

void idaapi ClassList::get_row(qstrvec_t* out,
                               i32* outIcon,
                               chooser_item_attrs_t* outAttributes,
                               size_t index) const {
    const ClassRow& row = m_rows[index];

    for (usize column = 0; column < kClassColumnCount; ++column) {
        (*out)[column] = row.columns[column].c_str();
    }

    *outIcon = -1;
    outAttributes->flags = 0;
}

ea_t idaapi ClassList::get_ea(size_t index) const {
    return m_rows[index].address;
}

}

std::vector<ClassRow> BuildClassRows(const ScanResult& result) {
    std::vector<ClassRow> rows;
    std::vector<bool> hasVTable(result.classes.size(), false);

    for (const VTable& vtable : result.vtables) {
        const ClassInfo& info = result.classes[vtable.classIndex];
        hasVTable[vtable.classIndex] = true;

        rows.push_back(ClassRow{
            .address = vtable.address,
            .columns = {std::format("{:X}", vtable.address),
                        std::to_string(vtable.methodCount),
                        InheritanceFlags(info),
                        AbiName(info.abi),
                        info.name,
                        DescribeSubobject(result, vtable),
                        DescribeHierarchy(result, info)},
        });
    }

    for (usize index = 0; index < result.classes.size(); ++index) {
        const ClassInfo& info = result.classes[index];

        if (hasVTable[index] || info.isExternal) {
            continue;
        }

        rows.push_back(ClassRow{
            .address = info.typeInfo,
            .columns = {std::format("{:X}", info.typeInfo),
                        "",
                        InheritanceFlags(info),
                        AbiName(info.abi),
                        info.name,
                        "",
                        DescribeHierarchy(result, info)},
        });
    }

    return rows;
}

void ShowClassList(std::vector<ClassRow> rows) {
    if (TWidget* existing = find_widget(kTitle); existing != nullptr) {
        close_widget(existing, 0);
    }

    auto* list = new ClassList(std::move(rows));
    list->choose(0);
}

}
