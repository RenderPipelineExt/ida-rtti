#include "Annotate.hpp"

#include <algorithm>
#include <format>
#include <ranges>
#include <string>
#include <string_view>
#include <unordered_map>

#include <xref.hpp>

#include <bytes.hpp>
#include <funcs.hpp>
#include <kernwin.hpp>
#include <lines.hpp>
#include <name.hpp>
#include <offset.hpp>
#include <typeinf.hpp>

namespace rtti {
namespace {

class Annotator {
public:
    Annotator(const Image& image, const ScanResult& result, const AnnotateOptions& options);

    ScanOutcome Run();

private:
    void DeclareTypes() const;
    void ApplyStruct(ea_t address, const char* type) const;
    void MakePointer(ea_t address) const;
    void MakeRva(ea_t address) const;
    void MakeString(ea_t address) const;
    void Name(ea_t address, const std::string& name) const;
    std::string Body(usize classIndex) const;
    std::string Scope(const VTable* vtable) const;
    ScanOutcome AnnotateMsvc();
    ScanOutcome AnnotateItanium();
    ScanOutcome AnnotateVTables();
    void AnnotateVTable(const VTable& vtable);
    void DescribeAbove(const VTable& vtable) const;
    void CommentSlot(ea_t entry, u32 slot) const;

    const Image& m_image;
    const ScanResult& m_result;
    const AnnotateOptions& m_options;
    std::unordered_map<ea_t, const VTable*> m_vtableByLocator;
};

std::string Encode(i64 value) {
    std::string out = value < 0 ? "?" : "";
    u64 magnitude = value < 0 ? u64{0} - static_cast<u64>(value) : static_cast<u64>(value);

    if (magnitude == 0) {
        return out + "A@";
    }

    if (magnitude <= 10) {
        return out + static_cast<char>('0' + magnitude - 1);
    }

    std::string digits;

    while (magnitude != 0) {
        digits.insert(digits.begin(), static_cast<char>('A' + (magnitude & 0xF)));
        magnitude >>= 4;
    }

    return out + digits + '@';
}

bool IsDeduplicatedRttiName(std::string_view name) {
    const usize suffix = name.find_last_of('_');

    if (!name.starts_with("??_") || suffix == std::string_view::npos || suffix + 1 == name.size()) {
        return false;
    }

    return std::ranges::all_of(name.substr(suffix + 1),
                               [](char c) { return c >= '0' && c <= '9'; });
}

std::string_view StripSlotLabel(std::string_view comment) {
    if (comment.starts_with("MSVC vtable for ") || comment.starts_with("Itanium vtable for ")) {
        return {};
    }

    std::string_view rest = comment;

    if (!rest.starts_with('[')) {
        return comment;
    }

    rest.remove_prefix(1);
    const usize digits = rest.find_first_not_of("0123456789");

    if (digits == 0 || digits == std::string_view::npos ||
        !rest.substr(digits).starts_with("] +0x")) {
        return comment;
    }

    rest.remove_prefix(digits + 5);
    const usize hex = std::min(rest.find_first_not_of("0123456789abcdefABCDEF"), rest.size());

    if (hex == 0) {
        return comment;
    }

    rest.remove_prefix(hex);
    return rest.starts_with(' ') ? rest.substr(1) : rest;
}

bool Cancelled(usize index) {
    constexpr usize kCancelCheckInterval = 256;

    return index % kCancelCheckInterval == 0 && user_cancelled();
}

Annotator::Annotator(const Image& image, const ScanResult& result, const AnnotateOptions& options)
    : m_image(image),
      m_result(result),
      m_options(options) {
    for (const VTable& vtable : m_result.vtables) {
        m_vtableByLocator.emplace(vtable.locator, &vtable);
    }
}

ScanOutcome Annotator::Run() {
    if (m_options.applyTypes) {
        DeclareTypes();
    }

    if (AnnotateMsvc() == ScanOutcome::Cancelled || AnnotateItanium() == ScanOutcome::Cancelled) {
        return ScanOutcome::Cancelled;
    }

    return AnnotateVTables();
}

void Annotator::DeclareTypes() const {
    constexpr const char* kDeclarations = R"(
struct RttiTypeDescriptor { void *pVFTable; void *spare; };
struct RttiPmd { int mdisp; int pdisp; int vdisp; };
struct RttiCompleteObjectLocator {
  unsigned int signature;
  unsigned int offset;
  unsigned int cdOffset;
  int __offset(OFF32|RVAOFF) pTypeDescriptor;
  int __offset(OFF32|RVAOFF) pClassDescriptor;
  int __offset(OFF32|RVAOFF) pSelf;
};
struct RttiClassHierarchyDescriptor {
  unsigned int signature;
  unsigned int attributes;
  unsigned int numBaseClasses;
  int __offset(OFF32|RVAOFF) pBaseClassArray;
};
struct RttiBaseClassDescriptor {
  int __offset(OFF32|RVAOFF) pTypeDescriptor;
  unsigned int numContainedBases;
  RttiPmd where;
  unsigned int attributes;
};
struct RttiBaseClassDescriptorEx {
  int __offset(OFF32|RVAOFF) pTypeDescriptor;
  unsigned int numContainedBases;
  RttiPmd where;
  unsigned int attributes;
  int __offset(OFF32|RVAOFF) pClassDescriptor;
};
struct RttiClassTypeInfo { void *vtable; const char *name; };
struct RttiSiClassTypeInfo { void *vtable; const char *name; const RttiClassTypeInfo *baseType; };
struct RttiVmiClassTypeInfo {
  void *vtable;
  const char *name;
  unsigned int flags;
  unsigned int baseCount;
};
struct RttiBaseClassTypeInfo { const RttiClassTypeInfo *baseType; long long offsetFlags; };
)";

    if (parse_decls(nullptr, kDeclarations, msg, HTI_DCL) != 0) {
        msg("IDA RTTI: failed to declare the RTTI structure types\n");
    }
}

void Annotator::ApplyStruct(ea_t address, const char* type) const {
    if (!m_options.applyTypes) {
        return;
    }

    tinfo_t info;

    if (!info.get_named_type(nullptr, type)) {
        return;
    }

    const usize size = info.get_size();
    del_items(address, DELIT_SIMPLE, size);
    create_struct(address, size, info.get_tid(), true);
    apply_tinfo(address, info, TINFO_DEFINITE);
}

void Annotator::MakePointer(ea_t address) const {
    if (!m_options.applyTypes) {
        return;
    }

    create_qword(address, sizeof(u64), true);
    op_plain_offset(address, 0, 0);
}

void Annotator::MakeRva(ea_t address) const {
    if (!m_options.applyTypes) {
        return;
    }

    create_dword(address, sizeof(u32), true);
    op_offset(address, 0, REF_OFF32 | REFINFO_RVAOFF, BADADDR, m_image.Base());
}

void Annotator::MakeString(ea_t address) const {
    if (m_options.applyTypes) {
        create_strlit(address, 0, STRTYPE_C);
    }
}

void Annotator::Name(ea_t address, const std::string& name) const {
    if (!m_options.applyNames) {
        return;
    }

    if (has_user_name(get_flags(address))) {
        const qstring existing = get_name(address);
        const std::string_view text(existing.c_str(), existing.length());

        if (text == name || !IsDeduplicatedRttiName(text)) {
            return;
        }
    }

    if (!set_name(address, name.c_str(), SN_NOWARN | SN_NOCHECK)) {
        set_name(address, name.c_str(), SN_NOWARN | SN_NOCHECK | SN_FORCE);
    }
}

std::string Annotator::Body(usize classIndex) const {
    return m_result.classes[classIndex].mangled.substr(4);
}

std::string Annotator::Scope(const VTable* vtable) const {
    if (vtable == nullptr || vtable->subobjectIndex == kNoClass) {
        return "6B@";
    }

    return "6B" + Body(vtable->subobjectIndex) + "@";
}

ScanOutcome Annotator::AnnotateMsvc() {
    constexpr usize kNameOffset = 2 * sizeof(u64);

    for (usize index = 0; index < m_result.classes.size(); ++index) {
        const ClassInfo& info = m_result.classes[index];

        if (Cancelled(index)) {
            return ScanOutcome::Cancelled;
        }

        if (info.abi != Abi::Msvc) {
            continue;
        }

        ApplyStruct(info.typeInfo, "RttiTypeDescriptor");
        MakeString(info.typeInfo + kNameOffset);
        Name(info.typeInfo, "??_R0" + info.mangled.substr(1) + "@8");
    }

    for (usize index = 0; index < m_result.msvcLocators.size(); ++index) {
        const MsvcLocator& locator = m_result.msvcLocators[index];

        if (Cancelled(index)) {
            return ScanOutcome::Cancelled;
        }

        auto vtable = m_vtableByLocator.find(locator.address);
        ApplyStruct(locator.address, "RttiCompleteObjectLocator");
        Name(locator.address,
             "??_R4" + Body(locator.classIndex) +
                 Scope(vtable != m_vtableByLocator.end() ? vtable->second : nullptr));
    }

    for (usize index = 0; index < m_result.msvcHierarchies.size(); ++index) {
        const MsvcHierarchy& hierarchy = m_result.msvcHierarchies[index];

        if (Cancelled(index)) {
            return ScanOutcome::Cancelled;
        }

        ApplyStruct(hierarchy.address, "RttiClassHierarchyDescriptor");
        Name(hierarchy.address, "??_R3" + Body(hierarchy.classIndex) + "8");

        for (usize slot = 0; slot < hierarchy.descriptors.size(); ++slot) {
            MakeRva(hierarchy.baseArray + slot * sizeof(u32));
        }

        Name(hierarchy.baseArray, "??_R2" + Body(hierarchy.classIndex) + "8");
    }

    for (usize index = 0; index < m_result.msvcBaseDescriptors.size(); ++index) {
        const MsvcBaseDescriptor& descriptor = m_result.msvcBaseDescriptors[index];

        if (Cancelled(index)) {
            return ScanOutcome::Cancelled;
        }

        ApplyStruct(descriptor.address,
                    descriptor.hierarchy != BADADDR ? "RttiBaseClassDescriptorEx"
                                                    : "RttiBaseClassDescriptor");
        Name(descriptor.address,
             "??_R1" + Encode(descriptor.memberOffset) + Encode(descriptor.vbtableOffset) +
                 Encode(descriptor.vbtableIndex) + Encode(descriptor.attributes) +
                 Body(descriptor.classIndex) + "8");
    }

    return ScanOutcome::Completed;
}

ScanOutcome Annotator::AnnotateItanium() {
    constexpr usize kVmiHeaderSize = 24;
    constexpr usize kVmiBaseSize = 16;

    for (usize index = 0; index < m_result.itaniumTypeInfos.size(); ++index) {
        const ItaniumTypeInfo& typeInfo = m_result.itaniumTypeInfos[index];
        const ClassInfo& info = m_result.classes[typeInfo.classIndex];

        if (Cancelled(index)) {
            return ScanOutcome::Cancelled;
        }

        switch (typeInfo.kind) {
        case ItaniumKind::Class:
            ApplyStruct(typeInfo.address, "RttiClassTypeInfo");
            break;
        case ItaniumKind::Single:
            ApplyStruct(typeInfo.address, "RttiSiClassTypeInfo");
            break;
        case ItaniumKind::Multiple:
            ApplyStruct(typeInfo.address, "RttiVmiClassTypeInfo");

            for (u32 slot = 0; slot < typeInfo.baseCount; ++slot) {
                ApplyStruct(typeInfo.address + kVmiHeaderSize + slot * kVmiBaseSize,
                            "RttiBaseClassTypeInfo");
            }

            break;
        }

        MakeString(typeInfo.name);
        Name(typeInfo.address, "_ZTI" + info.mangled);
        Name(typeInfo.name, "_ZTS" + info.mangled);
    }

    return ScanOutcome::Completed;
}

ScanOutcome Annotator::AnnotateVTables() {
    for (usize index = 0; index < m_result.vtables.size(); ++index) {
        if (Cancelled(index)) {
            return ScanOutcome::Cancelled;
        }

        AnnotateVTable(m_result.vtables[index]);
    }

    return ScanOutcome::Completed;
}

void Annotator::AnnotateVTable(const VTable& vtable) {
    const ClassInfo& info = m_result.classes[vtable.classIndex];

    if (info.abi == Abi::Msvc) {
        MakePointer(vtable.address - sizeof(u64));
        Name(vtable.address, "??_7" + Body(vtable.classIndex) + Scope(&vtable));
    } else {
        if (m_options.applyTypes) {
            create_qword(vtable.locator, sizeof(u64), true);
        }

        MakePointer(vtable.locator + sizeof(u64));

        if (vtable.offset == 0 && !info.virtualInheritance) {
            Name(vtable.locator, "_ZTV" + info.mangled);
        }
    }

    if (m_options.addComments) {
        DescribeAbove(vtable);
    }

    for (u32 slot = 0; slot < vtable.methodCount; ++slot) {
        const ea_t entry = vtable.address + slot * sizeof(u64);
        MakePointer(entry);
        CommentSlot(entry, slot);

        const ea_t target = m_image.ReadU64(entry).value_or(BADADDR);
        const Segment* segment = m_image.Find(target);

        if (m_options.createFunctions && segment != nullptr && segment->kind == SegmentKind::Code &&
            get_func_start(target) == BADADDR) {
            add_func(target);
        }
    }
}

void Annotator::DescribeAbove(const VTable& vtable) const {
    const std::string description = DescribeVTable(m_result, vtable);
    i32 line = E_PREV;

    for (auto part : std::views::split(description, '\n')) {
        const std::string text(part.begin(), part.end());
        update_extra_cmt(vtable.address, line++, text.c_str());
    }
}

void Annotator::CommentSlot(ea_t entry, u32 slot) const {
    qstring existing;
    get_cmt(&existing, entry, false);

    const std::string_view kept = StripSlotLabel({existing.c_str(), existing.length()});
    std::string comment;

    if (m_options.numberSlots) {
        comment = std::format("[{}] +{:#x}", slot, slot * sizeof(u64));
    }

    if (!kept.empty()) {
        comment += comment.empty() ? "" : " ";
        comment += kept;
    }

    if (comment != std::string_view(existing.c_str(), existing.length())) {
        set_cmt(entry, comment.c_str(), false);
    }
}

}

ScanOutcome Annotate(const Image& image, const ScanResult& result, const AnnotateOptions& options) {
    return Annotator(image, result, options).Run();
}

}
