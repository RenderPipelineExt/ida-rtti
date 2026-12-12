#include "Cache.hpp"

#include <cstring>
#include <string_view>

#include <netnode.hpp>

namespace rtti::cache {
namespace {

constexpr const char* kNodeName = "$ ida-rtti";
constexpr u32 kVersion = 1;
constexpr uchar kTag = 'R';

class Writer {
public:
    template <typename T> void Put(T value);
    void PutString(std::string_view text);
    const std::vector<u8>& Bytes() const;

private:
    std::vector<u8> m_bytes;
};

class Reader {
public:
    explicit Reader(std::span<const u8> bytes);

    template <typename T> std::optional<T> Take();
    std::optional<std::string> TakeString();
    bool Finished() const;

private:
    std::span<const u8> m_bytes;
};

template <typename T> void Writer::Put(T value) {
    const usize offset = m_bytes.size();
    m_bytes.resize(offset + sizeof(T));
    std::memcpy(m_bytes.data() + offset, &value, sizeof(T));
}

void Writer::PutString(std::string_view text) {
    Put(static_cast<u32>(text.size()));
    m_bytes.insert(m_bytes.end(), text.begin(), text.end());
}

const std::vector<u8>& Writer::Bytes() const {
    return m_bytes;
}

Reader::Reader(std::span<const u8> bytes)
    : m_bytes(bytes) {}

template <typename T> std::optional<T> Reader::Take() {
    if (m_bytes.size() < sizeof(T)) {
        return std::nullopt;
    }

    T value;
    std::memcpy(&value, m_bytes.data(), sizeof(T));
    m_bytes = m_bytes.subspan(sizeof(T));
    return value;
}

std::optional<std::string> Reader::TakeString() {
    const std::optional<u32> length = Take<u32>();

    if (!length || m_bytes.size() < *length) {
        return std::nullopt;
    }

    std::string text(reinterpret_cast<const char*>(m_bytes.data()), *length);
    m_bytes = m_bytes.subspan(*length);
    return text;
}

bool Reader::Finished() const {
    return m_bytes.empty();
}

}

void Save(std::span<const ClassRow> rows) {
    Writer writer;
    writer.Put(kVersion);
    writer.Put(static_cast<u64>(rows.size()));

    for (const ClassRow& row : rows) {
        writer.Put(static_cast<u64>(row.address));

        for (const std::string& column : row.columns) {
            writer.PutString(column);
        }
    }

    netnode node(kNodeName, 0, true);
    node.delblob(0, kTag);
    node.setblob(writer.Bytes().data(), writer.Bytes().size(), 0, kTag);
}

std::optional<std::vector<ClassRow>> Load() {
    netnode node(kNodeName);
    bytevec_t blob;

    if (node == BADNODE || node.getblob(&blob, 0, kTag) < 0) {
        return std::nullopt;
    }

    Reader reader({blob.begin(), blob.size()});

    if (reader.Take<u32>() != kVersion) {
        return std::nullopt;
    }

    const std::optional<u64> count = reader.Take<u64>();

    if (!count) {
        return std::nullopt;
    }

    std::vector<ClassRow> rows;

    for (u64 index = 0; index < *count; ++index) {
        const std::optional<u64> address = reader.Take<u64>();

        if (!address) {
            return std::nullopt;
        }

        ClassRow row{.address = *address, .columns = {}};

        for (std::string& column : row.columns) {
            std::optional<std::string> text = reader.TakeString();

            if (!text) {
                return std::nullopt;
            }

            column = std::move(*text);
        }

        rows.push_back(std::move(row));
    }

    return reader.Finished() ? std::optional(std::move(rows)) : std::nullopt;
}

}
