#include "FxcParser.h"
#include <fstream>
#include <cstring>
#include <iostream>

namespace {

    class BigEndianReader {
    public:
        BigEndianReader(const uint8_t* ptr, size_t size)
            : m_data(ptr), m_size(size), m_pos(0) {
        }

        size_t Pos() const { return m_pos; }
        size_t Size() const { return m_size; }
        bool CanRead(size_t bytes) const { return m_pos + bytes <= m_size; }

        bool Seek(size_t pos) {
            if (pos > m_size) return false;
            m_pos = pos;
            return true;
        }

        bool Skip(size_t bytes) {
            return Seek(m_pos + bytes);
        }

        uint8_t ReadU8() {
            if (!CanRead(1)) return 0;
            return m_data[m_pos++];
        }

        uint16_t ReadU16() {
            if (!CanRead(2)) return 0;
            uint16_t v = (uint16_t(m_data[m_pos]) << 8) | uint16_t(m_data[m_pos + 1]);
            m_pos += 2;
            return v;
        }

        uint32_t ReadU32() {
            if (!CanRead(4)) return 0;
            uint32_t v = (uint32_t(m_data[m_pos]) << 24) |
                (uint32_t(m_data[m_pos + 1]) << 16) |
                (uint32_t(m_data[m_pos + 2]) << 8) |
                uint32_t(m_data[m_pos + 3]);
            m_pos += 4;
            return v;
        }

        uint32_t ReadU32LE() {
            if (!CanRead(4)) return 0;
            uint32_t v = uint32_t(m_data[m_pos]) |
                (uint32_t(m_data[m_pos + 1]) << 8) |
                (uint32_t(m_data[m_pos + 2]) << 16) |
                (uint32_t(m_data[m_pos + 3]) << 24);
            m_pos += 4;
            return v;
        }


        std::string ReadLenString() {
            uint8_t len = ReadU8();
            if (len == 0 || !CanRead(len)) return {};
            std::string s(reinterpret_cast<const char*>(m_data + m_pos), len);
            m_pos += len;
            if (!s.empty() && s.back() == '\0') s.pop_back();
            return s;
        }

        std::string ReadNullTermStringAt(size_t offset) const {
            if (offset >= m_size) return {};
            size_t end = offset;
            while (end < m_size && m_data[end] != 0) {
                ++end;
            }
            return std::string(reinterpret_cast<const char*>(m_data + offset), end - offset);
        }

        const uint8_t* RawPtr(size_t offset) const {
            return (offset < m_size) ? (m_data + offset) : nullptr;
        }

    private:
        const uint8_t* m_data;
        size_t m_size;
        size_t m_pos;
    };

    bool ParseD3D9XenosBlock(const uint8_t* blockPtr, size_t blockSize, XenosShaderUnit& unit) {
        BigEndianReader r(blockPtr, blockSize);
        uint32_t magic = r.ReadU32();
        if (magic != 0x102A1101 && magic != 0x102A1100) {
            return false;
        }

        uint32_t interpEndOffset = r.ReadU32(); // +0x04: 0x0350
        uint32_t ucodeAndConstsSize = r.ReadU32(); // +0x08: 0x02C0
        r.Skip(4);                              // +0x0C: 0x0024
        uint32_t ctabRelOffset = r.ReadU32();   // +0x10: 0x0098
        r.Skip(4);                              // +0x14: 0x02F0
        uint32_t d3dHeaderOffset = r.ReadU32(); // +0x18: 0x0318

        (void)ucodeAndConstsSize;

        if (0x2C < blockSize) {
            r.Seek(0x28);
            uint32_t pdbLen = r.ReadU32();
            if (pdbLen > 0 && 0x2C + pdbLen <= blockSize) {
                unit.pdbPath = r.ReadNullTermStringAt(0x2C);
            }
        }

        // 1. Разбор CTAB (начинается на ctabRelOffset + 8, где +0x00=Creator, +0x04=Version, +0x08=Count, +0x0C=InfoOffset)
        if (ctabRelOffset > 0 && ctabRelOffset + 0x24 <= blockSize) {
            size_t ctabBase = ctabRelOffset + 8;
            BigEndianReader cr(blockPtr + ctabBase, blockSize - ctabBase);
            cr.Seek(0x00);
            uint32_t version = cr.ReadU32();
            if (version == 0xFFFF0300 || version == 0xFFFE0300) {
                uint32_t numConstants = cr.ReadU32();
                uint32_t infoOffset = cr.ReadU32();

                if (numConstants > 0 && numConstants < 256 && (infoOffset + numConstants * 20) <= (blockSize - ctabBase)) {
                    for (uint32_t i = 0; i < numConstants; ++i) {
                        cr.Seek(infoOffset + i * 20);
                        uint32_t nameOffset = cr.ReadU32();
                        uint16_t regSet = cr.ReadU16();
                        uint16_t regIndex = cr.ReadU16();
                        uint16_t regCount = cr.ReadU16();

                        std::string varName = cr.ReadNullTermStringAt(nameOffset);
                        if (!varName.empty()) {
                            unit.bindings.push_back({ varName, regSet, regIndex, regCount });
                            if (regSet == 2) {
                                for (uint16_t k = 0; k < regCount; ++k) {
                                    unit.floatConstants[regIndex + k] = (regCount > 1)
                                        ? (varName + "[" + std::to_string(k) + "]")
                                        : varName;
                                }
                            }
                            else if (regSet == 3) {
                                unit.samplers[regIndex] = varName;
                            }
                        }
                    }
                }
            }
        }

        // 2. Точный старт микрокода Xenos: interpEndOffset + constsSize (из d3dHeaderOffset + 4)
        uint32_t constsSize = 0;
        if (d3dHeaderOffset > 0 && d3dHeaderOffset + 8 <= blockSize) {
            r.Seek(d3dHeaderOffset + 4);
            constsSize = r.ReadU32(); // 0x0080 в PS_DeferredTextured
        }

        size_t ucodeStart = interpEndOffset + constsSize;
        if (ucodeStart + 1 < blockSize && blockPtr[ucodeStart] == 0x00 && blockPtr[ucodeStart + 1] != 0x00) {
            ucodeStart += 1;
        }
        if (ucodeStart < blockSize) {
            size_t actualBytes = blockSize - ucodeStart;
            BigEndianReader codeReader(blockPtr + ucodeStart, actualBytes);
            size_t wordCount = actualBytes / 4;
            unit.ucodeWords.reserve(wordCount);
            for (size_t w = 0; w < wordCount; ++w) {
                unit.ucodeWords.push_back(codeReader.ReadU32());
            }
        }


        return true;
    }

    bool ParseShaderStageList(BigEndianReader& r, ShaderStage stage, std::vector<XenosShaderUnit>& outList, std::string& outError) {
        uint8_t count = r.ReadU8();
        outList.reserve(count);

        for (uint8_t i = 0; i < count; ++i) {
            XenosShaderUnit unit;
            unit.stage = stage;
            unit.name = r.ReadLenString();

            // Количество локальных параметров/сэмплеров, привязанных к этому шейдеру
            uint8_t localParamCount = r.ReadU8();
            for (uint8_t p = 0; p < localParamCount; ++p) {
                std::string paramName = r.ReadLenString();
                (void)paramName;
            }

            uint32_t blockSize = r.ReadU32LE();
            if (!r.CanRead(blockSize)) {
                outError = "Unexpected EOF while reading shader block: " + unit.name;
                return false;
            }

            const uint8_t* blockPtr = r.RawPtr(r.Pos());
            if (blockSize >= 0x24) {
                unit.rawContainer.assign(blockPtr, blockPtr + blockSize);
            }
            r.Skip(blockSize);
            outList.push_back(std::move(unit));
        }
        return true;
    }

} // namespace

bool FxcParser::LoadFromFile(const std::string& filePath, FxcFile& outFxc, std::string& outError) {
    std::ifstream file(filePath, std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        outError = "Cannot open file: " + filePath;
        return false;
    }

    std::streamsize size = file.tellg();
    if (size <= 0) {
        outError = "File is empty: " + filePath;
        return false;
    }

    std::vector<uint8_t> buffer(static_cast<size_t>(size));
    file.seekg(0, std::ios::beg);
    if (!file.read(reinterpret_cast<char*>(buffer.data()), size)) {
        outError = "Failed to read file: " + filePath;
        return false;
    }

    return ParseBuffer(buffer, outFxc, outError);
}

bool FxcParser::ParseBuffer(const std::vector<uint8_t>& data, FxcFile& outFxc, std::string& outError) {
    outFxc = FxcFile{};
    BigEndianReader r(data.data(), data.size());

    uint32_t magic = r.ReadU32();
    if (magic != 0x72677865) { // "rgxe"
        outError = "Invalid magic (expected 'rgxe')";
        return false;
    }

    outFxc.version = r.ReadU8();
    uint8_t flags = r.ReadU8();
    // В rgxe версии 0x59 при flags == 0x40 идут 3 байта (например, 00 00 00 перед count),
    // а при flags == 0x00 — 3 байта (00 00 00). То есть после flags всегда пропускаем 3 байта!
    (void)flags;
    r.Skip(3);

    // 1. Секция Vertex Shaders
    if (!ParseShaderStageList(r, ShaderStage::Vertex, outFxc.vertexShaders, outError)) {
        return false;
    }

    // 2. Секция Pixel Shaders
    if (!ParseShaderStageList(r, ShaderStage::Pixel, outFxc.pixelShaders, outError)) {
        return false;
    }

    // 3. Поиск таблицы техник в хвосте файла
    for (size_t pos = r.Pos(); pos + 12 < data.size(); ++pos) {
        if (data[pos] == 0x04 && std::memcmp(&data[pos + 1], "draw", 4) == 0 && data[pos + 5] == 0x00) {
            size_t techStart = pos - 1;
            BigEndianReader tr(data.data() + techStart, data.size() - techStart);
            uint8_t techCount = tr.ReadU8();
            if (techCount > 0 && techCount < 128) {
                for (uint8_t t = 0; t < techCount; ++t) {
                    FxcTechnique tech;
                    tech.name = tr.ReadLenString();
                    if (tech.name.empty()) break;

                    uint8_t passCount = tr.ReadU8();
                    for (uint8_t p = 0; p < passCount; ++p) {
                        uint8_t vsIdx = tr.ReadU8();
                        uint8_t psIdx = tr.ReadU8();
                        tr.Skip(4);
                        tech.passes.push_back({ vsIdx, psIdx });
                    }
                    uint8_t stateCount = tr.ReadU8();
                    if (stateCount > 0 && stateCount < 64) {
                        tr.Skip(stateCount * 8);
                    }
                    else {
                        tr.Seek(tr.Pos() - 1);
                    }
                    outFxc.techniques.push_back(std::move(tech));
                }
                break;
            }
        }
    }

    return true;
}
