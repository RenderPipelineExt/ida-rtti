#include "Model.hpp"

#include <format>

namespace rtti {

const char* AbiName(Abi abi) {
    switch (abi) {
    case Abi::Msvc:
        return "MSVC";
    case Abi::Itanium:
        return "Itanium";
    }

    return "?";
}

std::string InheritanceFlags(const ClassInfo& info) {
    std::string flags;

    if (info.multipleInheritance) {
        flags += 'M';
    }

    if (info.virtualInheritance) {
        flags += 'V';
    }

    return flags;
}

std::string DescribeHierarchy(const ScanResult& result, const ClassInfo& info) {
    std::string text = info.name;
    const char* separator = ": ";

    for (const BaseClass& base : info.bases) {
        if (base.depth != 1) {
            continue;
        }

        text += separator;
        text += base.isVirtual ? "virtual " : "";
        text += result.classes[base.classIndex].name;
        separator = ", ";
    }

    return text;
}

std::string DescribeSubobject(const ScanResult& result, const VTable& vtable) {
    if (vtable.subobjectIndex == kNoClass) {
        return vtable.offset == 0 ? std::string() : std::format("+{:#x}", vtable.offset);
    }

    return std::format("{} at +{:#x}", result.classes[vtable.subobjectIndex].name, vtable.offset);
}

std::string DescribeVTable(const ScanResult& result, const VTable& vtable) {
    const ClassInfo& info = result.classes[vtable.classIndex];
    std::string text = std::format("{} vtable for {}", AbiName(info.abi), info.name);
    const std::string subobject = DescribeSubobject(result, vtable);

    if (!subobject.empty()) {
        text += std::format(" ({})", subobject);
    }

    text += std::format("\n{}", DescribeHierarchy(result, info));
    const std::string flags = InheritanceFlags(info);

    if (!flags.empty()) {
        text += std::format(" [{}]", flags);
    }

    return text;
}

}
