#pragma once

#include <cstring>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include <ida.hpp>

#include "Types.hpp"

namespace rtti {

enum class SegmentKind : u8 {
    Data,
    Code,
    Extern,
    Uninitialized,
};

struct Segment {
    ea_t start;
    ea_t end;
    SegmentKind kind;
    std::vector<u8> bytes;

    bool Contains(ea_t ea) const;

    template <typename T> std::optional<T> Read(ea_t ea) const;
};

class Image {
public:
    static Image Capture();

    ea_t Base() const;
    std::span<const Segment> Segments() const;
    const Segment* Find(ea_t ea) const;
    bool IsMapped(ea_t ea) const;
    bool IsData(ea_t ea) const;
    bool IsCallable(ea_t ea) const;
    std::optional<u32> ReadU32(ea_t ea) const;
    std::optional<i32> ReadI32(ea_t ea) const;
    std::optional<u64> ReadU64(ea_t ea) const;
    std::optional<i64> ReadI64(ea_t ea) const;
    std::optional<std::string_view> ReadCString(ea_t ea, usize maxLength) const;

private:
    ea_t m_base = 0;
    std::vector<Segment> m_segments;
};

template <typename T> std::optional<T> Segment::Read(ea_t ea) const {
    if (ea < start || ea - start + sizeof(T) > bytes.size()) {
        return std::nullopt;
    }

    T value;
    std::memcpy(&value, bytes.data() + (ea - start), sizeof(T));
    return value;
}

}
