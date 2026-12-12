#include "Image.hpp"

#include <algorithm>

#include <bytes.hpp>
#include <nalt.hpp>
#include <segment.hpp>

namespace rtti {
namespace {

SegmentKind Classify(const segment_info_t& segment) {
    if (segment.get_type() == SEG_XTRN) {
        return SegmentKind::Extern;
    }

    if (segment.get_type() == SEG_BSS) {
        return SegmentKind::Uninitialized;
    }

    if (segment.get_type() == SEG_CODE || (segment.get_perm() & SEGPERM_EXEC) != 0) {
        return SegmentKind::Code;
    }

    return SegmentKind::Data;
}

}

bool Segment::Contains(ea_t ea) const {
    return ea >= start && ea < end;
}

Image Image::Capture() {
    Image image;
    image.m_base = get_imagebase();

    const i32 count = get_segm_qty();
    image.m_segments.reserve(static_cast<usize>(std::max(count, 0)));

    for (i32 index = 0; index < count; ++index) {
        segment_info_t segment;

        if (!get_segment_info_by_num(&segment, index)) {
            continue;
        }

        Segment captured{segment.start_ea, segment.end_ea, Classify(segment), {}};

        if (captured.kind == SegmentKind::Data) {
            captured.bytes.resize(segment.size());
            const ssize_t read = get_bytes(captured.bytes.data(),
                                           static_cast<ssize_t>(captured.bytes.size()),
                                           captured.start,
                                           GMB_READALL);
            captured.bytes.resize(static_cast<usize>(std::max<ssize_t>(read, 0)));
        }

        image.m_segments.push_back(std::move(captured));
    }

    std::ranges::sort(image.m_segments, {}, &Segment::start);
    return image;
}

ea_t Image::Base() const {
    return m_base;
}

std::span<const Segment> Image::Segments() const {
    return m_segments;
}

const Segment* Image::Find(ea_t ea) const {
    auto after = std::ranges::upper_bound(m_segments, ea, {}, &Segment::start);

    if (after == m_segments.begin()) {
        return nullptr;
    }

    const Segment& candidate = *std::prev(after);
    return candidate.Contains(ea) ? &candidate : nullptr;
}

bool Image::IsMapped(ea_t ea) const {
    return Find(ea) != nullptr;
}

bool Image::IsData(ea_t ea) const {
    const Segment* segment = Find(ea);
    return segment != nullptr && segment->kind == SegmentKind::Data;
}

bool Image::IsCallable(ea_t ea) const {
    const Segment* segment = Find(ea);
    return segment != nullptr &&
           (segment->kind == SegmentKind::Code || segment->kind == SegmentKind::Extern);
}

std::optional<u32> Image::ReadU32(ea_t ea) const {
    const Segment* segment = Find(ea);
    return segment != nullptr ? segment->Read<u32>(ea) : std::nullopt;
}

std::optional<i32> Image::ReadI32(ea_t ea) const {
    const Segment* segment = Find(ea);
    return segment != nullptr ? segment->Read<i32>(ea) : std::nullopt;
}

std::optional<u64> Image::ReadU64(ea_t ea) const {
    const Segment* segment = Find(ea);
    return segment != nullptr ? segment->Read<u64>(ea) : std::nullopt;
}

std::optional<i64> Image::ReadI64(ea_t ea) const {
    const Segment* segment = Find(ea);
    return segment != nullptr ? segment->Read<i64>(ea) : std::nullopt;
}

std::optional<std::string_view> Image::ReadCString(ea_t ea, usize maxLength) const {
    const Segment* segment = Find(ea);

    if (segment == nullptr || ea - segment->start >= segment->bytes.size()) {
        return std::nullopt;
    }

    const usize offset = ea - segment->start;
    const usize available = std::min(segment->bytes.size() - offset, maxLength + 1);
    const char* text = reinterpret_cast<const char*>(segment->bytes.data() + offset);
    const void* terminator = std::memchr(text, 0, available);

    if (terminator == nullptr) {
        return std::nullopt;
    }

    return std::string_view(text, static_cast<const char*>(terminator));
}

}
