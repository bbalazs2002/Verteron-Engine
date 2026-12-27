#include "module/WasmBinary.h"

#include <cstring>

namespace vt {

namespace {

class Reader {
public:
    Reader(std::span<const u8> bytes, std::string& error) : m_bytes(bytes), m_error(error) {}

    bool Failed() const { return m_failed; }
    usize Position() const { return m_position; }
    bool AtEnd() const { return m_position >= m_bytes.size(); }

    bool Fail(const char* message) {
        if (!m_failed) {
            m_failed = true;
            m_error = message;
        }
        return false;
    }

    u8 Byte() {
        if (m_position >= m_bytes.size()) {
            Fail("unexpected end of the WebAssembly binary");
            return 0;
        }
        return m_bytes[m_position++];
    }

    u32 U32() {
        u32 result = 0;
        for (u32 shift = 0; shift < 35; shift += 7) {
            const u8 byte = Byte();
            if (m_failed) {
                return 0;
            }
            result |= static_cast<u32>(byte & 0x7F) << shift;
            if ((byte & 0x80) == 0) {
                return result;
            }
        }
        Fail("invalid LEB128 integer");
        return 0;
    }

    std::string Name() {
        const u32 length = U32();
        if (m_failed || length > m_bytes.size() - m_position) {
            Fail("invalid name length");
            return {};
        }
        std::string name(reinterpret_cast<const char*>(m_bytes.data() + m_position), length);
        m_position += length;
        return name;
    }

    void Skip(usize count) {
        if (count > m_bytes.size() - m_position) {
            Fail("section exceeds the binary");
            return;
        }
        m_position += count;
    }

    void Limits(bool& shared) {
        const u8 flags = Byte();
        U32();
        if ((flags & 0x01) != 0) {
            U32();
        }
        shared = (flags & 0x02) != 0;
    }

    void SkipReferenceTypeAndLimits() {
        Byte(); // reference type
        bool shared = false;
        Limits(shared);
    }

private:
    std::span<const u8> m_bytes;
    std::string& m_error;
    usize m_position = 0;
    bool m_failed = false;
};

bool ParseDylink(std::span<const u8> payload, DylinkInfo& info, std::string& error) {
    Reader reader(payload, error);
    while (!reader.AtEnd() && !reader.Failed()) {
        const u8 type = reader.Byte();
        const u32 size = reader.U32();
        const usize end = reader.Position() + size;
        if (reader.Failed() || end > payload.size()) {
            return reader.Fail("invalid dylink.0 subsection");
        }
        if (type == 1) { // WASM_DYLINK_MEM_INFO
            info.memorySize = reader.U32();
            info.memoryAlignment = reader.U32();
            info.tableSize = reader.U32();
            info.tableAlignment = reader.U32();
        } else if (type == 2) { // WASM_DYLINK_NEEDED
            const u32 count = reader.U32();
            for (u32 i = 0; i < count && !reader.Failed(); ++i) {
                info.neededLibraries.push_back(reader.Name());
            }
        }
        reader.Skip(end - reader.Position());
    }
    return !reader.Failed();
}

} // namespace

const WasmExport* WasmModuleInfo::FindExport(std::string_view name) const {
    for (const WasmExport& item : exports) {
        if (item.name == name) {
            return &item;
        }
    }
    return nullptr;
}

bool ParseWasmModuleInfo(std::span<const u8> bytes, WasmModuleInfo& info, std::string& error) {
    info = WasmModuleInfo{};
    static constexpr u8 kHeader[8] = {0x00, 0x61, 0x73, 0x6D, 0x01, 0x00, 0x00, 0x00};
    if (bytes.size() < sizeof(kHeader) || std::memcmp(bytes.data(), kHeader, sizeof(kHeader)) != 0) {
        error = "not a WebAssembly (version 1) binary";
        return false;
    }
    Reader reader(bytes, error);
    reader.Skip(sizeof(kHeader));
    while (!reader.AtEnd() && !reader.Failed()) {
        const u8 id = reader.Byte();
        const u32 size = reader.U32();
        const usize start = reader.Position();
        if (reader.Failed() || size > bytes.size() - start) {
            return reader.Fail("section exceeds the binary");
        }
        const usize end = start + size;
        if (id == 0) { // custom section
            const std::string name = reader.Name();
            if (name == "dylink.0" && !reader.Failed()) {
                if (!ParseDylink(bytes.subspan(reader.Position(), end - reader.Position()), info.dylink, error)) {
                    return false;
                }
                info.hasDylink = true;
            }
        } else if (id == 2) { // imports
            const u32 count = reader.U32();
            for (u32 i = 0; i < count && !reader.Failed(); ++i) {
                WasmImport item;
                item.module = reader.Name();
                item.name = reader.Name();
                const u8 kind = reader.Byte();
                switch (kind) {
                case 0:
                    reader.U32();
                    break;
                case 1:
                    reader.SkipReferenceTypeAndLimits();
                    break;
                case 2:
                    reader.Limits(item.sharedMemory);
                    break;
                case 3:
                    reader.Byte();
                    item.mutableGlobal = reader.Byte() != 0;
                    break;
                case 4:
                    reader.Byte();
                    reader.U32();
                    break;
                default:
                    return reader.Fail("unknown import kind");
                }
                item.kind = static_cast<WasmExternalKind>(kind);
                info.imports.push_back(std::move(item));
            }
        } else if (id == 7) { // exports
            const u32 count = reader.U32();
            for (u32 i = 0; i < count && !reader.Failed(); ++i) {
                WasmExport item;
                item.name = reader.Name();
                const u8 kind = reader.Byte();
                reader.U32();
                if (kind > 4) {
                    return reader.Fail("unknown export kind");
                }
                item.kind = static_cast<WasmExternalKind>(kind);
                info.exports.push_back(std::move(item));
            }
        }
        if (reader.Failed()) {
            return false;
        }
        if (reader.Position() > end) {
            return reader.Fail("section content exceeds its declared size");
        }
        reader.Skip(end - reader.Position());
    }
    return !reader.Failed();
}

} // namespace vt
