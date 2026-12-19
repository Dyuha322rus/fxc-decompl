#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <map>

enum class ShaderStage : uint8_t {
    Vertex = 0,
    Pixel = 1
};

struct ShaderRegisterBind {
    std::string name;
    uint16_t regSet;      // 2 = float4 (cN), 3 = sampler (sN)
    uint16_t regIndex;    // Номер регистра (например, 0 для s0, 51 для c51)
    uint16_t regCount;    // Количество занимаемых регистров (4 для матрицы 4x4)
};

struct XenosShaderUnit {
    ShaderStage stage;
    std::string name;
    std::string pdbPath;

    // Карты для быстрого поиска имени по индексу регистра при дизассемблировании
    std::map<uint16_t, std::string> floatConstants; // regIndex -> name
    std::map<uint16_t, std::string> samplers;       // regIndex -> name
    std::vector<ShaderRegisterBind> bindings;

    // Сырые 32-битные слова микрокода Xenos (уже переведённые в host-endian)
    std::vector<uint32_t> ucodeWords;

    std::vector<uint8_t> rawContainer; // Полный блок ShaderContainer (10 2A 11 xx) для XenosRecomp
};

struct FxcTechniquePass {
    uint8_t vsIndex;
    uint8_t psIndex;
};

struct FxcTechnique {
    std::string name;
    std::vector<FxcTechniquePass> passes;
};

struct FxcFile {
    uint8_t version = 0;
    std::vector<XenosShaderUnit> vertexShaders;
    std::vector<XenosShaderUnit> pixelShaders;
    std::vector<FxcTechnique> techniques;
};

class FxcParser {
public:
    static bool LoadFromFile(const std::string& filePath, FxcFile& outFxc, std::string& outError);
    static bool ParseBuffer(const std::vector<uint8_t>& data, FxcFile& outFxc, std::string& outError);
};
