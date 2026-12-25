#include "diagnostics.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

using namespace vat::desktop;

namespace {

std::string readFile(const std::string& path) {
    std::ifstream file(path);
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

int expect(bool condition, const char* stage) {
    if (!condition) {
        std::cerr << "failed at: " << stage << "\n";
        return 1;
    }
    return 0;
}

} // namespace

int main() {
    const auto stamp = diagnosticsTimestamp();
    if (expect(stamp.size() == 19 && stamp[4] == '-' && stamp[7] == '-' && stamp[10] == ' ' &&
        stamp[13] == ':' && stamp[16] == ':', "timestamp format")) return 1;

    DiagnosticsRecord record;
    record.when = stamp;
    record.heard = "窗外有雨";
    record.imagery = "水 → 冷";
    record.outcome = "本地模型";
    record.elapsedMs = "1234";
    record.prompt = "<|im_start|>system\n测试输入";
    record.thinking = "雨是水。";
    record.output = "水，冷。";
    const auto block = formatDiagnostics(record);
    if (expect(block.find("[") == 0 && block.find("]") != std::string::npos &&
        block.find("窗外有雨") != std::string::npos &&
        block.find("水 → 冷") != std::string::npos &&
        block.find("本地模型") != std::string::npos &&
        block.find("1234 ms") != std::string::npos &&
        block.find("雨是水。") != std::string::npos &&
        block.find("水，冷。") != std::string::npos &&
        block.find("测试输入") != std::string::npos, "record formatting")) return 1;

    const auto directory = std::filesystem::temp_directory_path() / "vat-diagnostics-test";
    std::error_code error;
    std::filesystem::remove_all(directory, error);
    // appendDiagnostics must create missing parent directories itself.
    const auto path = (directory / "nested" / "diagnostics.log").string();
    const auto rotated = path + ".1";

    if (expect(appendDiagnostics(path, "第一轮\n"), "first append")) return 1;
    if (expect(appendDiagnostics(path, "第二轮\n"), "second append")) return 1;
    if (expect(readFile(path) == "第一轮\n第二轮\n", "appended content")) return 1;

    const auto big = std::string(2048, 'x') + "\n";
    if (expect(appendDiagnostics(path, big, 1024), "oversized append")) return 1;
    if (expect(readFile(path) == "第一轮\n第二轮\n" + big, "oversized content")) return 1;
    if (expect(appendDiagnostics(path, "第三轮\n", 1024), "append that rotates")) return 1;
    if (expect(std::filesystem::exists(rotated), "rotation created")) return 1;
    if (expect(readFile(rotated) == "第一轮\n第二轮\n" + big, "rotated content")) return 1;
    if (expect(readFile(path) == "第三轮\n", "fresh content after rotation")) return 1;

    if (expect(!appendDiagnostics("", "内容"), "empty path rejected")) return 1;
    if (expect(!appendDiagnostics(path, ""), "empty block rejected")) return 1;

    std::filesystem::remove_all(directory, error);
    return 0;
}
