#include "diagnostics.hpp"

#include <array>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <utility>

namespace vat::desktop {

std::string diagnosticsTimestamp() {
    const auto now = std::chrono::system_clock::now();
    const auto time = std::chrono::system_clock::to_time_t(now);
    std::tm local{};
    localtime_r(&time, &local);
    std::array<char, 20> buffer{};
    const auto written = std::strftime(buffer.data(), buffer.size(), "%Y-%m-%d %H:%M:%S", &local);
    return written == 0 ? std::string{} : std::string(buffer.data(), written);
}

std::string formatDiagnostics(const DiagnosticsRecord& record) {
    std::string block = "[" + record.when + "] 听到「" + record.heard + "」";
    if (!record.imagery.empty()) block += " · 联想 " + record.imagery;
    block += " · " + record.outcome;
    if (!record.elapsedMs.empty()) block += " " + record.elapsedMs + " ms";
    block += "\n思考：" + record.thinking + "\n输出：" + record.output +
        "\n输入：" + record.prompt + "\n";
    return block;
}

bool appendDiagnostics(const std::string& path, const std::string& block, std::size_t maxBytes) {
    if (path.empty() || block.empty()) return false;
    std::error_code error;
    const auto parent = std::filesystem::path(path).parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, error);
        if (error) return false;
    }
    if (std::filesystem::exists(path, error) && !error) {
        if (const auto size = std::filesystem::file_size(path, error); !error && size > maxBytes) {
            std::filesystem::rename(path, path + ".1", error);
        }
    }
    std::ofstream log(path, std::ios::app);
    if (!log) return false;
    log << block;
    return static_cast<bool>(log);
}

} // namespace vat::desktop
