#include "brain.hpp"
#include "recognition.hpp"
#include "voice.hpp"

#include <chrono>
#include <filesystem>
#include <iostream>
#include <thread>

using namespace vat;
using namespace vat::desktop;

int main(int argc, char** argv) {
    if (argc < 2 || normalizeSpeech(" 投餵！") != "投喂") return 1;
    Voice voice(argv[1]);
    if (!voice.ready()) return 1;
    Brain brain;
    const auto replay = brain.hear({"复述下雨了", 7, InputKind::requestedReplay});
    const auto ordinary = brain.hear({"你好"});
    if (replay.kind != ReplyKind::replay || replay.recording != 7 ||
        ordinary.kind != ReplyKind::murmur || voice.utterance(ordinary).empty()) return 1;
    if (argc < 4) return 0;

    Recognizer recognizer(argv[2], std::string(argv[1]) + "/kws");
    if (!recognizer.ready()) return 1;
    for (int i = 3; i < argc; ++i) {
        const std::string path = argv[i];
        auto input = loadRecording(path);
        if (input.empty()) return 1;
        const auto name = std::filesystem::path(path).stem().string();
        const auto began = std::chrono::steady_clock::now();
        recognizer.submit(std::move(input));
        auto result = recognizer.poll();
        while (!result && std::chrono::steady_clock::now() - began < std::chrono::seconds(15)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            result = recognizer.poll();
        }
        if (!result) return 1;
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - began).count();
        std::cout << path << '\t' << result->text << '\t' << elapsed << " ms\n";
        if (name == "wake" && result->text != "醒醒") return 1;
        if (name == "feed" && result->text != "投喂") return 1;
        if (name == "unknown" && result->text.empty()) return 1;
    }
}
