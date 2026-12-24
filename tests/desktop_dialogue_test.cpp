#include "brain.hpp"
#include "concepts.hpp"
#include "dialogue.hpp"
#include "voice.hpp"

#include <chrono>
#include <iostream>
#include <string>
#include <thread>

using namespace vat;
using namespace vat::desktop;
using namespace std::chrono_literals;

namespace {

std::optional<DialogueResult> run(Dialogue& dialogue, const DialogueInput& input) {
    if (!dialogue.begin(input)) {
        std::cerr << "begin failed for heard: " << input.heard << "\n";
        return std::nullopt;
    }
    const auto stop = std::chrono::steady_clock::now() + 30s;
    while (std::chrono::steady_clock::now() < stop) {
        if (auto result = dialogue.poll()) return result;
        std::this_thread::sleep_for(10ms);
    }
    std::cerr << "dialogue timed out for heard: " << input.heard << "\n";
    return std::nullopt;
}

int expect(bool condition, const char* what) {
    if (!condition) std::cerr << "dialogue test failed at: " << what << "\n";
    return condition ? 0 : 1;
}

bool playable(const DialogueLine& line, const Voice& voice) {
    if (line.concepts.empty()) return false;
    for (const auto concept : line.concepts) {
        if (static_cast<unsigned>(concept) >= conceptCount) return false;
    }
    return !voice.utterance(line).empty();
}

int checkParse() {
    struct Case {
        const char* text;
        bool ok;
        std::size_t words;
    };
    const Case cases[] = {
        {"水，冷。", true, 2},
        {"水。冷。光。", true, 3},
        {"水", true, 1},
        {"安静，向下。", true, 2},
        {"里面，安静，光", true, 3},
        {"窗外有雨", false, 0},
        {"水，萝卜。", false, 0},
        {"水冷", false, 0},
        {"", false, 0},
    };
    for (const auto& item : cases) {
        const auto line = parseDialogueLine(item.text);
        if (expect(static_cast<bool>(line) == item.ok, item.text) != 0) return 1;
        if (line && expect(line->concepts.size() == item.words, item.text) != 0) return 1;
        if (line && expect(line->pausesMs.size() <= line->concepts.size(), item.text) != 0) return 1;
    }
    const auto joined = parseDialogueLine("水，冷。");
    if (expect(joined && joined->concepts[0] == static_cast<unsigned>(Concept::water) &&
        joined->concepts[1] == static_cast<unsigned>(Concept::cold), "水，冷。 mapping") != 0) return 1;
    return 0;
}

int checkTrace(const DialogueResult& result, const std::string& heard,
               const std::vector<DialogueTurn>& history, const Voice& voice) {
    if (expect(result.trace.has_value(), "trace present") != 0) return 1;
    const auto& trace = *result.trace;
    if (expect(trace.heard == heard, "trace heard") != 0) return 1;
    if (expect(trace.prompt.find("这次听到：" + heard) != std::string::npos,
               "prompt carries the heard text") != 0) return 1;
    for (const auto& turn : history) {
        if (expect(trace.prompt.find("我说：" + turn.heard) != std::string::npos,
                   "prompt carries history heard") != 0) return 1;
        if (!turn.said.empty() &&
            expect(trace.prompt.find("你说：" + turn.said) != std::string::npos,
                   "prompt carries history said") != 0) return 1;
    }
    if (expect(result.line.has_value(), "line present") != 0) return 1;
    if (expect(!trace.thinking.empty(), "thinking shown") != 0) return 1;
    if (expect(!trace.output.empty(), "output shown") != 0) return 1;
    if (expect(trace.output == result.line->text, "output matches the line") != 0) return 1;
    if (expect(trace.outcome == "本地模型", "local model outcome") != 0) return 1;
    if (expect(trace.elapsedMs > 0, "elapsed measured") != 0) return 1;
    if (expect(result.line->concepts.size() <= 3, "at most three words") != 0) return 1;
    const auto parsed = parseDialogueLine(result.line->text);
    if (expect(parsed && parsed->concepts == result.line->concepts, "line parses back") != 0) return 1;
    if (expect(playable(*result.line, voice), "line playable") != 0) return 1;
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 4) return 1;
    const std::string resourcePath = argv[1];
    Dialogue dialogue(argv[2], argv[3]);
    Voice voice(resourcePath);
    if (!voice.ready()) return 1;
    if (checkParse() != 0) return 1;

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
    std::string earlierPrompt;
    std::vector<DialogueTurn> history;
    for (const auto& snapshot : {first, second}) {
        Brain playing(7, {1, 20});
        if (!playing.restore(snapshot)) return 1;
        const auto reply = playing.hear({"窗外有雨", 5});
        if (!reply.path) return 1;
        DialogueInput input;
        input.path = *reply.path;
        input.memory = snapshot;
        input.heard = "窗外有雨";
        input.imagery = "水 → 冷";
        input.history = history;
        const auto start = std::chrono::steady_clock::now();
        const auto generated = run(dialogue, input);
        const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start).count();
        if (!generated) {
            std::cerr << "The local model declined or timed out after " << milliseconds << " ms\n";
            return 1;
        }
        if (checkTrace(*generated, "窗外有雨", history, voice) != 0) {
            if (generated->trace) {
                std::cerr << "outcome: " << generated->trace->outcome
                          << ", output: " << generated->trace->output
                          << ", thinking: " << generated->trace->thinking << "\n";
            }
            return 1;
        }
        if (expect(generated->trace->imagery == "水 → 冷", "trace imagery") != 0) return 1;
        // The nurture snapshots differ, so the model input must differ too.
        // Spoken answers usually differ as well (temp 0.6) but may coincide.
        if (expect(generated->trace->prompt != earlierPrompt,
                   "different nurture records shape the prompt differently") != 0) return 1;
        earlierPrompt = generated->trace->prompt;
        std::cout << generated->line->text << " (" << milliseconds << " ms, thinking "
                  << generated->trace->thinking.size() << " chars)\n";
        earlier = generated->line->text;
        if (history.empty()) history.push_back({"窗外有雨", earlier});
    }

    // A follow-up question without a new association still reaches the model
    // and carries the previous turn, and the answer stays inside the word list.
    Brain playing(7, {1, 20});
    if (!playing.restore(second)) return 1;
    const auto murmur = playing.hear({"刚才说到哪里", 6});
    if (expect(murmur.kind == ReplyKind::murmur, "follow-up stays a murmur reply") != 0) return 1;
    DialogueInput followUp;
    followUp.memory = second;
    followUp.heard = "刚才说到哪里";
    followUp.imagery = "（没有新联想）";
    followUp.history = history;
    const auto answer = run(dialogue, followUp);
    if (!answer || checkTrace(*answer, "刚才说到哪里", history, voice) != 0) {
        if (answer && answer->trace) {
            std::cerr << "follow-up outcome: " << answer->trace->outcome
                      << ", output: " << answer->trace->output << "\n";
        }
        return 1;
    }

    Dialogue missing(argv[2], resourcePath + "/missing.gguf");
    if (missing.begin(DialogueInput{Path{Concept::water, Concept::cold}, second,
                          "窗外有雨", {}, {}})) return 1;
    Dialogue silent("/usr/bin/true", argv[3]);
    const auto invalid = run(silent, DialogueInput{Path{Concept::water, Concept::cold}, second,
                              "窗外有雨", {}, {}});
    if (!invalid || invalid->line || !invalid->trace ||
        invalid->trace->outcome.find("回落") == std::string::npos) return 1;
    Dialogue timeout(argv[2], argv[3], 1ms);
    const auto slow = run(timeout, DialogueInput{Path{Concept::water, Concept::cold}, second,
                          "窗外有雨", {}, {}});
    if (!slow || slow->line || !slow->trace ||
        slow->trace->outcome.find("回落") == std::string::npos) return 1;
    return 0;
}
