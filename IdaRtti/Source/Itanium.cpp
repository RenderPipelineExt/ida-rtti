#include "Itanium.hpp"

#include <algorithm>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

#include <kernwin.hpp>
#include <name.hpp>

#include "VTables.hpp"

namespace rtti::itanium {
namespace {

constexpr usize kCancelCheckInterval = 1 << 20;
constexpr u32 kMaxBases = 1024;
constexpr usize kTypeInfoHeaderSize = 2 * sizeof(u64);
constexpr usize kVmiHeaderSize = kTypeInfoHeaderSize + 2 * sizeof(u32);
constexpr usize kVmiBaseSize = 2 * sizeof(u64);

enum class GroupKind : u8 {
    Unknown,
    Class,
    Single,
    Multiple,
    Other,
};

struct Candidate {
    ea_t address;
    ea_t vptr;
    ea_t name;
    std::string_view mangled;
};

struct Group {
    GroupKind kind;
    std::vector<usize> members;
};

struct DirectBase {
    usize classIndex;
    i64 offset;
    bool isVirtual;
};

class Scanner {
public:
    Scanner(const Image& image, ScanResult& result);

    ScanOutcome Run();

private:
    ScanOutcome FindCandidates();
    void ClassifyGroups();
    void InferGroups();
    bool LooksLikeSingle(const Candidate& candidate) const;
    bool LooksLikeMultiple(const Candidate& candidate) const;
    void CollectBaseTargets(const Candidate& candidate,
                            GroupKind kind,
                            std::unordered_set<ea_t>& targets) const;
    void CreateTypeInfos();
    std::optional<usize> ClassForBase(ea_t address);
    void ResolveBases();
    void Flatten(usize classIndex,
                 i64 offset,
                 u32 depth,
                 bool inheritedVirtual,
                 std::vector<BaseClass>& out) const;
    ScanOutcome FindVTables();

    const Image& m_image;
    ScanResult& m_result;
    std::vector<Candidate> m_candidates;
    std::unordered_set<ea_t> m_candidateAddresses;
    std::unordered_map<ea_t, Group> m_groups;
    std::unordered_map<ea_t, usize> m_classes;
    std::vector<std::vector<DirectBase>> m_directBases;
};

bool LooksLikeClassName(std::string_view text) {
    if (text.starts_with('*')) {
        text.remove_prefix(1);
    }

    if (text.size() < 2) {
        return false;
    }

    const char first = text.front();

    if (!((first >= '0' && first <= '9') || first == 'N' || first == 'S' || first == 'Z')) {
        return false;
    }

    return std::ranges::all_of(text, [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
               c == '_';
    });
}

std::optional<std::string> Demangle(std::string_view mangled) {
    constexpr std::string_view kPrefix = "`typeinfo name for'";

    const std::string symbol = std::string("_ZTS").append(mangled);
    qstring demangled;

    if (demangle_name(&demangled, symbol.c_str(), 0) <= 0) {
        return std::nullopt;
    }

    std::string_view text(demangled.c_str(), demangled.length());

    if (!text.starts_with(kPrefix) || text.size() == kPrefix.size()) {
        return std::nullopt;
    }

    text.remove_prefix(kPrefix.size());
    return std::string(text);
}

GroupKind KindFromSymbol(ea_t vptr) {
    const qstring name = get_name(vptr - kTypeInfoHeaderSize);
    const std::string_view text(name.c_str(), name.length());

    if (text.contains("__si_class_type_info")) {
        return GroupKind::Single;
    }

    if (text.contains("__vmi_class_type_info")) {
        return GroupKind::Multiple;
    }

    if (text.contains("__class_type_info")) {
        return GroupKind::Class;
    }

    if (text.contains("__cxxabiv1")) {
        return GroupKind::Other;
    }

    return GroupKind::Unknown;
}

bool IsConstructionVTable(ea_t address) {
    constexpr u32 kLookBehind = 4;

    for (u32 slot = 0; slot < kLookBehind; ++slot) {
        const qstring name = get_name(address - slot * sizeof(u64));

        if (!name.empty()) {
            return name.starts_with("_ZTC");
        }
    }

    return false;
}

Scanner::Scanner(const Image& image, ScanResult& result)
    : m_image(image),
      m_result(result) {}

ScanOutcome Scanner::Run() {
    if (FindCandidates() == ScanOutcome::Cancelled) {
        return ScanOutcome::Cancelled;
    }

    ClassifyGroups();
    CreateTypeInfos();
    ResolveBases();
    return FindVTables();
}

ScanOutcome Scanner::FindCandidates() {
    constexpr u64 kNameMask = ~(u64{1} << 63);
    constexpr usize kMaxNameLength = 4096;

    for (const Segment& segment : m_image.Segments()) {
        if (segment.kind != SegmentKind::Data) {
            continue;
        }

        for (usize offset = 0; offset + kTypeInfoHeaderSize <= segment.bytes.size();
             offset += sizeof(u64)) {
            if (offset % kCancelCheckInterval == 0 && user_cancelled()) {
                return ScanOutcome::Cancelled;
            }

            const ea_t address = segment.start + offset;
            const u64 vptr = segment.Read<u64>(address).value_or(0);
            const Segment* vptrSegment = vptr != 0 ? m_image.Find(vptr) : nullptr;

            if (vptrSegment == nullptr || (vptrSegment->kind != SegmentKind::Data &&
                                           vptrSegment->kind != SegmentKind::Extern)) {
                continue;
            }

            const u64 name = segment.Read<u64>(address + sizeof(u64)).value_or(0) & kNameMask;
            const std::optional<std::string_view> text = m_image.ReadCString(name, kMaxNameLength);

            if (!text || !LooksLikeClassName(*text)) {
                continue;
            }

            std::string_view mangled = *text;

            if (mangled.starts_with('*')) {
                mangled.remove_prefix(1);
            }

            m_groups[vptr].members.push_back(m_candidates.size());
            m_candidateAddresses.insert(address);
            m_candidates.push_back(Candidate{
                .address = address,
                .vptr = vptr,
                .name = name,
                .mangled = mangled,
            });
        }
    }

    return ScanOutcome::Completed;
}

void Scanner::ClassifyGroups() {
    bool named = false;

    for (auto& [vptr, group] : m_groups) {
        group.kind = KindFromSymbol(vptr);
        named = named || (group.kind != GroupKind::Unknown && group.kind != GroupKind::Other);
    }

    if (!named) {
        InferGroups();
    }
}

void Scanner::InferGroups() {
    constexpr usize kMinimumMembers = 2;

    Group* single = nullptr;
    Group* multiple = nullptr;
    usize singleVotes = 0;
    usize multipleVotes = 0;

    for (auto& [vptr, group] : m_groups) {
        if (group.kind != GroupKind::Unknown || group.members.size() < kMinimumMembers) {
            continue;
        }

        const auto singles =
            static_cast<usize>(std::ranges::count_if(group.members, [&](usize index) {
                return LooksLikeSingle(m_candidates[index]);
            }));
        const auto multiples =
            static_cast<usize>(std::ranges::count_if(group.members, [&](usize index) {
                return LooksLikeMultiple(m_candidates[index]);
            }));

        if (singles * 2 > group.members.size() && singles > singleVotes) {
            single = &group;
            singleVotes = singles;
        }

        if (multiples * 2 > group.members.size() && multiples > multipleVotes) {
            multiple = &group;
            multipleVotes = multiples;
        }
    }

    if (single == multiple) {
        multiple = nullptr;
    }

    std::unordered_set<ea_t> targets;

    for (auto [group, kind] :
         {std::pair{single, GroupKind::Single}, std::pair{multiple, GroupKind::Multiple}}) {
        if (group == nullptr) {
            continue;
        }

        group->kind = kind;

        for (usize index : group->members) {
            CollectBaseTargets(m_candidates[index], kind, targets);
        }
    }

    Group* root = nullptr;
    usize rootVotes = 0;

    for (auto& [vptr, group] : m_groups) {
        if (group.kind != GroupKind::Unknown) {
            continue;
        }

        const auto votes =
            static_cast<usize>(std::ranges::count_if(group.members, [&](usize index) {
                return targets.contains(m_candidates[index].address);
            }));

        if (votes > rootVotes) {
            root = &group;
            rootVotes = votes;
        }
    }

    if (root != nullptr) {
        root->kind = GroupKind::Class;
    }
}

bool Scanner::LooksLikeSingle(const Candidate& candidate) const {
    const std::optional<u64> base = m_image.ReadU64(candidate.address + kTypeInfoHeaderSize);
    return base && m_candidateAddresses.contains(*base);
}

bool Scanner::LooksLikeMultiple(const Candidate& candidate) const {
    constexpr u32 kKnownFlags = 0x13;

    const std::optional<u32> flags = m_image.ReadU32(candidate.address + kTypeInfoHeaderSize);
    const std::optional<u32> count =
        m_image.ReadU32(candidate.address + kTypeInfoHeaderSize + sizeof(u32));

    if (!flags || !count || (*flags & ~kKnownFlags) != 0 || *count == 0 || *count > kMaxBases) {
        return false;
    }

    const std::optional<u64> base = m_image.ReadU64(candidate.address + kVmiHeaderSize);
    return base && m_candidateAddresses.contains(*base);
}

void Scanner::CollectBaseTargets(const Candidate& candidate,
                                 GroupKind kind,
                                 std::unordered_set<ea_t>& targets) const {
    if (kind == GroupKind::Single) {
        if (const std::optional<u64> base =
                m_image.ReadU64(candidate.address + kTypeInfoHeaderSize)) {
            targets.insert(*base);
        }

        return;
    }

    const u32 count =
        m_image.ReadU32(candidate.address + kTypeInfoHeaderSize + sizeof(u32)).value_or(0);

    for (u32 slot = 0; slot < std::min(count, kMaxBases); ++slot) {
        if (const std::optional<u64> base =
                m_image.ReadU64(candidate.address + kVmiHeaderSize + slot * kVmiBaseSize)) {
            targets.insert(*base);
        }
    }
}

void Scanner::CreateTypeInfos() {
    for (const auto& [vptr, group] : m_groups) {
        ItaniumKind kind = ItaniumKind::Class;

        switch (group.kind) {
        case GroupKind::Class:
            kind = ItaniumKind::Class;
            break;
        case GroupKind::Single:
            kind = ItaniumKind::Single;
            break;
        case GroupKind::Multiple:
            kind = ItaniumKind::Multiple;
            break;
        case GroupKind::Unknown:
        case GroupKind::Other:
            continue;
        }

        for (usize member : group.members) {
            const Candidate& candidate = m_candidates[member];
            u32 baseCount = 0;

            if (kind == ItaniumKind::Single) {
                const u64 base =
                    m_image.ReadU64(candidate.address + kTypeInfoHeaderSize).value_or(0);

                if (base == 0 || !m_image.IsMapped(base)) {
                    continue;
                }

                baseCount = 1;
            }

            if (kind == ItaniumKind::Multiple) {
                baseCount = m_image.ReadU32(candidate.address + kTypeInfoHeaderSize + sizeof(u32))
                                .value_or(0);
                const ea_t last = candidate.address + kVmiHeaderSize + baseCount * kVmiBaseSize;

                if (baseCount == 0 || baseCount > kMaxBases || !m_image.ReadU64(last - 8)) {
                    continue;
                }
            }

            std::optional<std::string> name = Demangle(candidate.mangled);

            if (!name) {
                continue;
            }

            const usize classIndex = m_result.classes.size();
            m_result.classes.push_back(ClassInfo{
                .abi = Abi::Itanium,
                .name = std::move(*name),
                .mangled = std::string(candidate.mangled),
                .typeInfo = candidate.address,
                .bases = {},
                .resolved = false,
                .isExternal = false,
                .multipleInheritance = false,
                .virtualInheritance = false,
            });
            m_result.itaniumTypeInfos.push_back(ItaniumTypeInfo{
                .address = candidate.address,
                .name = candidate.name,
                .classIndex = classIndex,
                .kind = kind,
                .baseCount = baseCount,
            });
            m_classes.emplace(candidate.address, classIndex);
        }
    }

    std::ranges::sort(m_result.itaniumTypeInfos, {}, &ItaniumTypeInfo::address);
}

std::optional<usize> Scanner::ClassForBase(ea_t address) {
    if (auto found = m_classes.find(address); found != m_classes.end()) {
        return found->second;
    }

    const qstring symbol = get_name(address);

    if (!symbol.starts_with("_ZTI")) {
        return std::nullopt;
    }

    const std::string_view mangled(symbol.c_str() + 4, symbol.length() - 4);
    const usize classIndex = m_result.classes.size();
    m_result.classes.push_back(ClassInfo{
        .abi = Abi::Itanium,
        .name = Demangle(mangled).value_or(std::string(mangled)),
        .mangled = std::string(mangled),
        .typeInfo = address,
        .bases = {},
        .resolved = true,
        .isExternal = true,
        .multipleInheritance = false,
        .virtualInheritance = false,
    });
    m_classes.emplace(address, classIndex);
    return classIndex;
}

void Scanner::ResolveBases() {
    constexpr i64 kVirtualMask = 0x1;
    constexpr i32 kOffsetShift = 8;

    std::vector<std::pair<usize, DirectBase>> found;

    for (const ItaniumTypeInfo& typeInfo : m_result.itaniumTypeInfos) {
        if (typeInfo.kind == ItaniumKind::Single) {
            const ea_t base = m_image.ReadU64(typeInfo.address + kTypeInfoHeaderSize).value_or(0);

            if (const std::optional<usize> baseIndex = ClassForBase(base)) {
                found.emplace_back(typeInfo.classIndex, DirectBase{*baseIndex, 0, false});
            }
        }

        if (typeInfo.kind != ItaniumKind::Multiple) {
            continue;
        }

        for (u32 slot = 0; slot < typeInfo.baseCount; ++slot) {
            const ea_t entry = typeInfo.address + kVmiHeaderSize + slot * kVmiBaseSize;
            const ea_t base = m_image.ReadU64(entry).value_or(0);
            const i64 offsetFlags = m_image.ReadI64(entry + sizeof(u64)).value_or(0);

            if (const std::optional<usize> baseIndex = ClassForBase(base)) {
                found.emplace_back(typeInfo.classIndex,
                                   DirectBase{
                                       .classIndex = *baseIndex,
                                       .offset = offsetFlags >> kOffsetShift,
                                       .isVirtual = (offsetFlags & kVirtualMask) != 0,
                                   });
            }
        }
    }

    m_directBases.resize(m_result.classes.size());

    for (const auto& [classIndex, base] : found) {
        m_directBases[classIndex].push_back(base);
    }

    for (const ItaniumTypeInfo& typeInfo : m_result.itaniumTypeInfos) {
        ClassInfo& info = m_result.classes[typeInfo.classIndex];
        std::vector<BaseClass> bases;
        Flatten(typeInfo.classIndex, 0, 1, false, bases);

        info.multipleInheritance = m_directBases[typeInfo.classIndex].size() > 1;
        info.virtualInheritance = std::ranges::any_of(bases, &BaseClass::isVirtual);
        info.bases = std::move(bases);
        info.resolved = true;
    }
}

void Scanner::Flatten(usize classIndex,
                      i64 offset,
                      u32 depth,
                      bool inheritedVirtual,
                      std::vector<BaseClass>& out) const {
    constexpr u32 kMaxDepth = 64;

    if (depth > kMaxDepth) {
        return;
    }

    for (const DirectBase& base : m_directBases[classIndex]) {
        const bool isVirtual = inheritedVirtual || base.isVirtual;
        const i64 baseOffset = isVirtual ? 0 : offset + base.offset;

        out.push_back(BaseClass{
            .classIndex = base.classIndex,
            .offset = baseOffset,
            .depth = depth,
            .isVirtual = isVirtual,
        });
        Flatten(base.classIndex, baseOffset, depth + 1, isVirtual, out);
    }
}

ScanOutcome Scanner::FindVTables() {
    constexpr i64 kMaxOffsetToTop = i64{1} << 28;

    if (m_result.itaniumTypeInfos.empty()) {
        return ScanOutcome::Completed;
    }

    std::unordered_set<ea_t> covered;

    for (const ItaniumTypeInfo& typeInfo : m_result.itaniumTypeInfos) {
        usize size = kTypeInfoHeaderSize;

        if (typeInfo.kind == ItaniumKind::Single) {
            size += sizeof(u64);
        }

        if (typeInfo.kind == ItaniumKind::Multiple) {
            size = kVmiHeaderSize + typeInfo.baseCount * kVmiBaseSize;
        }

        for (usize offset = 0; offset < size; offset += sizeof(u64)) {
            covered.insert(typeInfo.address + offset);
        }
    }

    const auto [lowest, highest] = std::ranges::minmax(m_classes | std::views::keys);
    std::unordered_map<usize, std::vector<usize>> claimedVirtualBases;

    for (const Segment& segment : m_image.Segments()) {
        if (segment.kind != SegmentKind::Data) {
            continue;
        }

        for (usize offset = sizeof(u64); offset + 2 * sizeof(u64) <= segment.bytes.size();
             offset += sizeof(u64)) {
            if (offset % kCancelCheckInterval == 0 && user_cancelled()) {
                return ScanOutcome::Cancelled;
            }

            const ea_t address = segment.start + offset;
            const u64 value = segment.Read<u64>(address).value_or(0);

            if (value < lowest || value > highest) {
                continue;
            }

            auto found = m_classes.find(value);

            if (found == m_classes.end() || covered.contains(address) ||
                covered.contains(address - sizeof(u64))) {
                continue;
            }

            const i64 offsetToTop = segment.Read<i64>(address - sizeof(u64)).value_or(1);

            if (offsetToTop > 0 || offsetToTop < -kMaxOffsetToTop ||
                IsConstructionVTable(address - sizeof(u64))) {
                continue;
            }

            const ea_t vtable = address + sizeof(u64);
            const u32 methods = CountMethods(m_image, vtable);

            if (methods == 0) {
                continue;
            }

            const usize classIndex = found->second;
            m_result.vtables.push_back(VTable{
                .classIndex = classIndex,
                .subobjectIndex = MatchSubobject(m_result.classes[classIndex],
                                                 -offsetToTop,
                                                 claimedVirtualBases[classIndex]),
                .address = vtable,
                .locator = address - sizeof(u64),
                .offset = -offsetToTop,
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
