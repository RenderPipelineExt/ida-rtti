#pragma once

#include <string>
#include <vector>

#include <ida.hpp>

#include "Types.hpp"

namespace rtti {

constexpr usize kNoClass = static_cast<usize>(-1);

enum class Abi : u8 {
    Msvc,
    Itanium,
};

enum class ItaniumKind : u8 {
    Class,
    Single,
    Multiple,
};

enum class ScanOutcome : u8 {
    Completed,
    Cancelled,
};

struct BaseClass {
    usize classIndex;
    i64 offset;
    u32 depth;
    bool isVirtual;
};

struct ClassInfo {
    Abi abi;
    std::string name;
    std::string mangled;
    ea_t typeInfo;
    std::vector<BaseClass> bases;
    bool resolved;
    bool isExternal;
    bool multipleInheritance;
    bool virtualInheritance;
};

struct VTable {
    usize classIndex;
    usize subobjectIndex;
    ea_t address;
    ea_t locator;
    i64 offset;
    u32 methodCount;
};

struct MsvcLocator {
    ea_t address;
    usize classIndex;
    u32 offset;
    u32 constructorOffset;
    ea_t hierarchy;
};

struct MsvcHierarchy {
    ea_t address;
    ea_t baseArray;
    usize classIndex;
    std::vector<usize> descriptors;
};

struct MsvcBaseDescriptor {
    ea_t address;
    usize classIndex;
    u32 containedBases;
    i32 memberOffset;
    i32 vbtableOffset;
    i32 vbtableIndex;
    u32 attributes;
    ea_t hierarchy;
};

struct ItaniumTypeInfo {
    ea_t address;
    ea_t name;
    usize classIndex;
    ItaniumKind kind;
    u32 baseCount;
};

struct ScanResult {
    std::vector<ClassInfo> classes;
    std::vector<VTable> vtables;
    std::vector<MsvcLocator> msvcLocators;
    std::vector<MsvcHierarchy> msvcHierarchies;
    std::vector<MsvcBaseDescriptor> msvcBaseDescriptors;
    std::vector<ItaniumTypeInfo> itaniumTypeInfos;
};

const char* AbiName(Abi abi);
std::string InheritanceFlags(const ClassInfo& info);
std::string DescribeHierarchy(const ScanResult& result, const ClassInfo& info);
std::string DescribeSubobject(const ScanResult& result, const VTable& vtable);
std::string DescribeVTable(const ScanResult& result, const VTable& vtable);

}
