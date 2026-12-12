#include "VTables.hpp"

#include <algorithm>

#include <bytes.hpp>

namespace rtti {

u32 CountMethods(const Image& image, ea_t address) {
    constexpr u32 kMaxMethods = 4096;

    u32 count = 0;

    while (count < kMaxMethods) {
        const ea_t slot = address + count * sizeof(u64);

        if (count > 0 && has_xref(get_flags(slot))) {
            break;
        }

        const std::optional<u64> target = image.ReadU64(slot);

        if (!target || !image.IsCallable(*target)) {
            break;
        }

        ++count;
    }

    return count;
}

usize MatchSubobject(const ClassInfo& info, i64 offset, std::vector<usize>& claimedVirtualBases) {
    if (offset == 0) {
        return kNoClass;
    }

    for (const BaseClass& base : info.bases) {
        if (!base.isVirtual && base.offset == offset) {
            return base.classIndex;
        }
    }

    for (const BaseClass& base : info.bases) {
        if (base.isVirtual && !std::ranges::contains(claimedVirtualBases, base.classIndex)) {
            claimedVirtualBases.push_back(base.classIndex);
            return base.classIndex;
        }
    }

    return kNoClass;
}

}
