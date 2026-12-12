#include "Msvc.hpp"

#include <optional>
#include <string>
#include <unordered_map>

#include <kernwin.hpp>
#include <name.hpp>

#include "VTables.hpp"

namespace rtti::msvc {
namespace {

constexpr usize kCancelCheckInterval = 1 << 20;

class Scanner {
public:
    Scanner(const Image& image, ScanResult& result);

    ScanOutcome Run();

private:
    ea_t Resolve(u32 rva) const;
    std::optional<usize> ClassForTypeDescriptor(ea_t address);
    std::optional<usize> ParseBaseDescriptor(ea_t address);
    std::optional<usize> ParseHierarchy(ea_t address, usize classIndex, u32 depth);
    void ResolveBases(usize classIndex, const MsvcHierarchy& hierarchy, u32 attributes);
    void ParseLocator(ea_t address);
    ScanOutcome FindLocators();
    ScanOutcome FindVTables();

    const Image& m_image;
    ScanResult& m_result;
    std::unordered_map<ea_t, usize> m_classes;
    std::unordered_map<ea_t, usize> m_hierarchies;
    std::unordered_map<ea_t, usize> m_descriptors;
    std::unordered_map<ea_t, usize> m_locators;
};

Scanner::Scanner(const Image& image, ScanResult& result)
    : m_image(image),
      m_result(result) {}

ScanOutcome Scanner::Run() {
    if (FindLocators() == ScanOutcome::Cancelled) {
        return ScanOutcome::Cancelled;
    }

    return FindVTables();
}

ea_t Scanner::Resolve(u32 rva) const {
    return m_image.Base() + rva;
}

std::optional<usize> Scanner::ClassForTypeDescriptor(ea_t address) {
    constexpr usize kMaxNameLength = 4096;

    if (auto found = m_classes.find(address); found != m_classes.end()) {
        return found->second;
    }

    if (!m_image.IsData(address)) {
        return std::nullopt;
    }

    const std::optional<std::string_view> name =
        m_image.ReadCString(address + 2 * sizeof(u64), kMaxNameLength);

    if (!name || !(name->starts_with(".?AV") || name->starts_with(".?AU"))) {
        return std::nullopt;
    }

    const std::string vftable = std::string("??_7").append(name->substr(4)).append("6B@");
    qstring demangled;
    std::string display(name->substr(4));

    if (demangle_name(&demangled, vftable.c_str(), 0) > 0) {
        std::string_view text(demangled.c_str(), demangled.length());

        if (text.starts_with("const ")) {
            text.remove_prefix(6);
        }

        if (text.ends_with("::`vftable'")) {
            text.remove_suffix(11);
        }

        display = text;
    }

    const usize index = m_result.classes.size();
    m_result.classes.push_back(ClassInfo{
        .abi = Abi::Msvc,
        .name = std::move(display),
        .mangled = std::string(*name),
        .typeInfo = address,
        .bases = {},
        .resolved = false,
        .isExternal = false,
        .multipleInheritance = false,
        .virtualInheritance = false,
    });
    m_classes.emplace(address, index);
    return index;
}

std::optional<usize> Scanner::ParseBaseDescriptor(ea_t address) {
    constexpr u32 kHasHierarchy = 0x40;

    if (auto found = m_descriptors.find(address); found != m_descriptors.end()) {
        return found->second;
    }

    const std::optional<u32> typeDescriptor = m_image.ReadU32(address);
    const std::optional<u32> containedBases = m_image.ReadU32(address + 4);
    const std::optional<i32> memberOffset = m_image.ReadI32(address + 8);
    const std::optional<i32> vbtableOffset = m_image.ReadI32(address + 12);
    const std::optional<i32> vbtableIndex = m_image.ReadI32(address + 16);
    const std::optional<u32> attributes = m_image.ReadU32(address + 20);

    if (!typeDescriptor || !containedBases || !memberOffset || !vbtableOffset || !vbtableIndex ||
        !attributes) {
        return std::nullopt;
    }

    const std::optional<usize> classIndex = ClassForTypeDescriptor(Resolve(*typeDescriptor));

    if (!classIndex) {
        return std::nullopt;
    }

    ea_t hierarchy = BADADDR;

    if ((*attributes & kHasHierarchy) != 0) {
        const std::optional<u32> rva = m_image.ReadU32(address + 24);
        hierarchy = rva ? Resolve(*rva) : BADADDR;
    }

    const usize index = m_result.msvcBaseDescriptors.size();
    m_result.msvcBaseDescriptors.push_back(MsvcBaseDescriptor{
        .address = address,
        .classIndex = *classIndex,
        .containedBases = *containedBases,
        .memberOffset = *memberOffset,
        .vbtableOffset = *vbtableOffset,
        .vbtableIndex = *vbtableIndex,
        .attributes = *attributes,
        .hierarchy = hierarchy,
    });
    m_descriptors.emplace(address, index);
    return index;
}

std::optional<usize> Scanner::ParseHierarchy(ea_t address, usize classIndex, u32 depth) {
    constexpr u32 kMaxBaseClasses = 4096;
    constexpr u32 kMaxDepth = 64;

    if (auto found = m_hierarchies.find(address); found != m_hierarchies.end()) {
        const usize index = found->second;
        return m_result.msvcHierarchies[index].classIndex == classIndex
                   ? std::optional<usize>(index)
                   : std::nullopt;
    }

    if (depth > kMaxDepth || !m_image.IsData(address)) {
        return std::nullopt;
    }

    const std::optional<u32> signature = m_image.ReadU32(address);
    const std::optional<u32> attributes = m_image.ReadU32(address + 4);
    const std::optional<u32> count = m_image.ReadU32(address + 8);
    const std::optional<u32> baseArrayRva = m_image.ReadU32(address + 12);

    if (signature != 0u || !attributes || !count || *count == 0 || *count > kMaxBaseClasses ||
        !baseArrayRva) {
        return std::nullopt;
    }

    MsvcHierarchy hierarchy{
        .address = address,
        .baseArray = Resolve(*baseArrayRva),
        .classIndex = classIndex,
        .descriptors = {},
    };

    for (u32 slot = 0; slot < *count; ++slot) {
        const std::optional<u32> rva = m_image.ReadU32(hierarchy.baseArray + slot * sizeof(u32));
        const std::optional<usize> descriptor =
            rva ? ParseBaseDescriptor(Resolve(*rva)) : std::nullopt;

        if (!descriptor) {
            return std::nullopt;
        }

        hierarchy.descriptors.push_back(*descriptor);
    }

    if (m_result.msvcBaseDescriptors[hierarchy.descriptors.front()].classIndex != classIndex) {
        return std::nullopt;
    }

    const usize index = m_result.msvcHierarchies.size();
    m_hierarchies.emplace(address, index);
    m_result.msvcHierarchies.push_back(hierarchy);

    if (!m_result.classes[classIndex].resolved) {
        ResolveBases(classIndex, hierarchy, *attributes);
    }

    for (usize descriptorIndex : hierarchy.descriptors) {
        const MsvcBaseDescriptor descriptor = m_result.msvcBaseDescriptors[descriptorIndex];

        if (descriptor.hierarchy != BADADDR && descriptor.classIndex != classIndex) {
            ParseHierarchy(descriptor.hierarchy, descriptor.classIndex, depth + 1);
        }
    }

    return index;
}

void Scanner::ResolveBases(usize classIndex, const MsvcHierarchy& hierarchy, u32 attributes) {
    constexpr u32 kMultipleInheritance = 0x1;
    constexpr u32 kVirtualInheritance = 0x2;

    ClassInfo& info = m_result.classes[classIndex];
    std::vector<u32> remaining{
        m_result.msvcBaseDescriptors[hierarchy.descriptors.front()].containedBases,
    };

    for (usize slot = 1; slot < hierarchy.descriptors.size(); ++slot) {
        const MsvcBaseDescriptor& descriptor =
            m_result.msvcBaseDescriptors[hierarchy.descriptors[slot]];

        while (!remaining.empty() && remaining.back() == 0) {
            remaining.pop_back();
        }

        const auto depth = static_cast<u32>(std::max<usize>(remaining.size(), 1));

        if (!remaining.empty()) {
            --remaining.back();
        }

        if (descriptor.containedBases > 0) {
            remaining.push_back(descriptor.containedBases);
        }

        info.bases.push_back(BaseClass{
            .classIndex = descriptor.classIndex,
            .offset = descriptor.memberOffset,
            .depth = depth,
            .isVirtual = descriptor.vbtableOffset >= 0,
        });
    }

    info.multipleInheritance = (attributes & kMultipleInheritance) != 0;
    info.virtualInheritance = (attributes & kVirtualInheritance) != 0;
    info.resolved = true;
}

void Scanner::ParseLocator(ea_t address) {
    const std::optional<u32> offset = m_image.ReadU32(address + 4);
    const std::optional<u32> constructorOffset = m_image.ReadU32(address + 8);
    const std::optional<u32> typeDescriptor = m_image.ReadU32(address + 12);
    const std::optional<u32> hierarchyRva = m_image.ReadU32(address + 16);

    if (!offset || !constructorOffset || !typeDescriptor || !hierarchyRva) {
        return;
    }

    const std::optional<usize> classIndex = ClassForTypeDescriptor(Resolve(*typeDescriptor));

    if (!classIndex) {
        return;
    }

    const ea_t hierarchy = Resolve(*hierarchyRva);

    if (!ParseHierarchy(hierarchy, *classIndex, 0)) {
        return;
    }

    m_locators.emplace(address, m_result.msvcLocators.size());
    m_result.msvcLocators.push_back(MsvcLocator{
        .address = address,
        .classIndex = *classIndex,
        .offset = *offset,
        .constructorOffset = *constructorOffset,
        .hierarchy = hierarchy,
    });
}

ScanOutcome Scanner::FindLocators() {
    constexpr u32 kSignature = 1;
    constexpr usize kLocatorSize = 24;

    for (const Segment& segment : m_image.Segments()) {
        if (segment.kind != SegmentKind::Data) {
            continue;
        }

        for (usize offset = 0; offset + kLocatorSize <= segment.bytes.size(); offset += 4) {
            if (offset % kCancelCheckInterval == 0 && user_cancelled()) {
                return ScanOutcome::Cancelled;
            }

            const ea_t address = segment.start + offset;

            if (segment.Read<u32>(address) != kSignature || address < m_image.Base()) {
                continue;
            }

            const std::optional<u32> self = segment.Read<u32>(address + 20);

            if (self && address - m_image.Base() == *self) {
                ParseLocator(address);
            }
        }
    }

    return ScanOutcome::Completed;
}

ScanOutcome Scanner::FindVTables() {
    if (m_locators.empty()) {
        return ScanOutcome::Completed;
    }

    std::unordered_map<usize, std::vector<usize>> claimedVirtualBases;

    for (const Segment& segment : m_image.Segments()) {
        if (segment.kind != SegmentKind::Data) {
            continue;
        }

        for (usize offset = 0; offset + 2 * sizeof(u64) <= segment.bytes.size();
             offset += sizeof(u64)) {
            if (offset % kCancelCheckInterval == 0 && user_cancelled()) {
                return ScanOutcome::Cancelled;
            }

            const ea_t address = segment.start + offset;
            const std::optional<u64> value = segment.Read<u64>(address);
            auto found = value ? m_locators.find(*value) : m_locators.end();

            if (found == m_locators.end()) {
                continue;
            }

            const ea_t vftable = address + sizeof(u64);
            const u32 methods = CountMethods(m_image, vftable);

            if (methods == 0) {
                continue;
            }

            const MsvcLocator& locator = m_result.msvcLocators[found->second];
            const i64 subobjectOffset = locator.offset;
            m_result.vtables.push_back(VTable{
                .classIndex = locator.classIndex,
                .subobjectIndex = MatchSubobject(m_result.classes[locator.classIndex],
                                                 subobjectOffset,
                                                 claimedVirtualBases[locator.classIndex]),
                .address = vftable,
                .locator = locator.address,
                .offset = subobjectOffset,
                .methodCount = methods,
            });
        }
    }

    return ScanOutcome::Completed;
}

}

ScanOutcome Scan(const Image& image, ScanResult& result) {
    return Scanner(image, result).Run();
}

}
