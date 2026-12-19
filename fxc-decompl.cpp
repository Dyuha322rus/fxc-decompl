#include "pch.h"
#include "FxcParser.h"
#include "shader_recompiler.h"

#include <iostream>
#include <fstream>
#include <filesystem>

namespace fs = std::filesystem;

bool ProcessSingleFxc(const fs::path& inputPath) {
    std::ifstream file(inputPath, std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        std::cerr << "[FAIL] Cannot open file: " << inputPath.filename().string() << "\n";
        return false;
    }

    std::streamsize size = file.tellg();
    if (size <= 0) {
        std::cerr << "[FAIL] File is empty: " << inputPath.filename().string() << "\n";
        return false;
    }

    std::vector<uint8_t> buffer(static_cast<size_t>(size));
    file.seekg(0, std::ios::beg);
    if (!file.read(reinterpret_cast<char*>(buffer.data()), size)) {
        std::cerr << "[FAIL] Read error: " << inputPath.filename().string() << "\n";
        return false;
    }

    FxcFile fxc;
    std::string error;
    if (!FxcParser::ParseBuffer(buffer, fxc, error)) {
        std::cerr << "[FAIL] " << inputPath.filename().string() << " -> " << error << "\n";
        return false;
    }

    fs::path outDir = inputPath.parent_path() / (inputPath.stem().wstring() + L"_hlsl");
    fs::create_directories(outDir);

    auto decompileList = [&](const std::vector<XenosShaderUnit>& list, const char* prefix) {
        for (size_t i = 0; i < list.size(); ++i) {
            const auto& unit = list[i];
            if (unit.rawContainer.size() < sizeof(ShaderContainer)) {
                continue;
            }

            try {
                ShaderRecompiler recompiler;
                recompiler.recompile(unit.rawContainer.data(), "shader_common.h");

                std::string safeName = unit.name.empty() ? (std::string(prefix) + "_" + std::to_string(i)) : unit.name;
                fs::path hlslPath = outDir / (safeName + ".hlsl");
                std::ofstream out(hlslPath, std::ios::binary);
                out << "// Source: " << inputPath.filename().string() << " -> " << safeName << "\n";
                if (!unit.pdbPath.empty()) {
                    out << "// PDB: " << unit.pdbPath << "\n";
                }
                out << "\n" << recompiler.out;
            }
            catch (const std::exception& e) {
                std::cerr << "  [WARN] " << unit.name << ": " << e.what() << "\n";
            }
        }
        };

    decompileList(fxc.vertexShaders, "vs");
    decompileList(fxc.pixelShaders, "ps");

    std::cout << "[OK]   " << inputPath.filename().string()
        << " -> " << outDir.filename().string() << "\\\n";
    return true;
}

int wmain(int argc, wchar_t* argv[]) {
    if (argc < 2) {
        std::cout << "Drag and drop .fxc file or folder onto this .exe\n";
        system("pause");
        return 0;
    }

    try {
        fs::path target(argv[1]);
        if (!fs::exists(target)) {
            std::cerr << "Path does not exist!\n";
            system("pause");
            return 1;
        }

        if (fs::is_regular_file(target)) {
            ProcessSingleFxc(target);
        }
        else if (fs::is_directory(target)) {
            size_t count = 0;
            for (const auto& entry : fs::recursive_directory_iterator(target)) {
                if (entry.is_regular_file() && entry.path().extension() == L".fxc") {
                    ProcessSingleFxc(entry.path());
                    ++count;
                }
            }
            std::cout << "\nDone. Processed " << count << " .fxc files.\n";
        }
    }
    catch (const std::exception& ex) {
        std::cerr << "Exception: " << ex.what() << "\n";
    }

    system("pause");
    return 0;
}
