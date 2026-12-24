#include "brain.hpp"
#include "dialogue.hpp"
#include "voice.hpp"

#include <chrono>
#include <iostream>
#include <thread>

using namespace vat;
using namespace vat::desktop;
using namespace std::chrono_literals;

std::optional<DialogueResult> run(Dialogue& dialogue, Path path, const Snapshot& snapshot) {
    if (!dialogue.begin(path, snapshot)) return std::nullopt;
    const auto stop = std::chrono::steady_clock::now() + 10s;
    while (std::chrono::steady_clock::now() < stop) {
        if (auto result = dialogue.poll()) return result;
        std::this_thread::sleep_for(10ms);
    }
    return std::nullopt;
}

int main(int argc, char** argv) {
    if (argc != 4) return 1;
    const std::string resourcePath = argv[1];
    Dialogue dialogue(argv[2], argv[3]);
    Voice voice(resourcePath);
    if (!voice.ready()) return 1;

    Brain original(7, {1, 20});
    original.advance(100, 14);
    original.hear({"下雨了", 1});
    original.hear({"好冷", 2});
    original.hear({"好累", 3});
    if (original.cognitiveStage() < 3) return 1;
    const auto first = original.save();

    Brain coached(7, {1, 20});
    if (!coached.restore(first)) return 1;
    coached.advance(100, 14);
    const auto challenged = coached.hear({"窗外有雨", 4});
    coached.playbackFinished(challenged.id);
    const auto alternative = coached.hear({"不对"});
    if (!challenged.path || !alternative.path || alternative.path->end == challenged.path->end) return 1;
    coached.playbackFinished(alternative.id);
    if (coached.hear({"没错"}).kind != ReplyKind::accepted) return 1;
    const auto second = coached.save();

    std::string earlier;
    for (const auto& snapshot : {first, second}) {
        Brain playing(7, {1, 20});
        if (!playing.restore(snapshot)) return 1;
        const auto reply = playing.hear({"窗外有雨", 5});
        if (!reply.path) return 1;
        const auto start = std::chrono::steady_clock::now();
        const auto generated = run(dialogue, *reply.path, snapshot);
        const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start).count();
        if (!generated || !generated->line) {
            std::cerr << "The local model declined or timed out after " << milliseconds << " ms\n";
            return 1;
        }
        const auto& line = *generated->line;
        const bool inPath = (line.path.start == reply.path->start && line.path.end == reply.path->end) ||
                            (line.path.start == reply.path->end && line.path.end == reply.path->start);
        if (!inPath || line.text == earlier || voice.utterance(line.path, line.pauseMs).empty()) return 1;
        std::cout << line.text << " (" << milliseconds << " ms)\n";
        earlier = line.text;
    }

    Dialogue missing(argv[2], resourcePath + "/missing.gguf");
    if (missing.begin(*alternative.path, second)) return 1;
    Dialogue silent("/usr/bin/true", argv[3]);
    const auto invalid = run(silent, *alternative.path, second);
    if (!invalid || invalid->line) return 1;
    Dialogue timeout(argv[2], argv[3], 1ms);
    const auto slow = run(timeout, *alternative.path, second);
    return slow && !slow->line ? 0 : 1;
}
