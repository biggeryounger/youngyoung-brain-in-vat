#include "brain.hpp"
#include "concepts.hpp"
#include "dialogue.hpp"
#include "synth.hpp"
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

Recording await(Synth& synth) {
    const auto stop = std::chrono::steady_clock::now() + 15s;
    while (std::chrono::steady_clock::now() < stop) {
        if (!synth.busy()) return synth.poll();
        std::this_thread::sleep_for(10ms);
    }
    return {};
}

int expect(bool condition, const char* what) {
    if (!condition) std::cerr << "dialogue test failed at: " << what << "\n";
    return condition ? 0 : 1;
}

int checkTrace(const DialogueResult& result, const std::string& heard,
               const std::vector<DialogueTurn>& history, const std::string& earlierPrompt) {
    if (expect(result.trace.has_value(), "trace present") != 0) return 1;
    const auto& trace = *result.trace;
    if (expect(trace.heard == heard, "trace heard") != 0) return 1;
    if (expect(trace.prompt.find("【对方刚才说】" + heard) != std::string::npos,
               "prompt carries the heard text") != 0) return 1;
    // The imagery bookkeeping must stay out of the prompt (D11 revision).
    if (expect(trace.prompt.find("记住的意象") == std::string::npos &&
               (trace.imagery.empty() || trace.prompt.find(trace.imagery) == std::string::npos),
               "prompt stays free of imagery bookkeeping") != 0) return 1;
    for (const auto& turn : history) {
        if (expect(trace.prompt.find("我说：" + turn.heard) != std::string::npos,
                   "prompt carries history heard") != 0) return 1;
        if (!turn.said.empty() &&
            expect(trace.prompt.find("你说：" + turn.said) != std::string::npos,
                   "prompt carries history said") != 0) return 1;
    }
    if (expect(result.answer.has_value(), "answer present") != 0) return 1;
    // Chat (non-thinking) mode: no separate thinking phase is generated.
    if (expect(trace.thinking.empty(), "chat mode skips thinking") != 0) return 1;
    if (expect(!trace.output.empty(), "output shown") != 0) return 1;
    if (expect(trace.output == *result.answer, "output matches the answer") != 0) return 1;
    if (expect(trace.outcome == "本地模型", "local model outcome") != 0) return 1;
    if (expect(trace.elapsedMs > 0, "elapsed measured") != 0) return 1;
    // Spoken answers are bounded by the grammar (64 codepoints); allow the
    // corresponding UTF-8 byte length.
    if (expect(result.answer->size() <= 192, "answer stays short") != 0) return 1;
    if (expect(result.answer->find('<') == std::string::npos, "no template tokens") != 0) return 1;
    // The nurture snapshots differ, so the model input must differ too.
    // Spoken answers usually differ as well (temp 0.6) but may coincide.
    if (expect(trace.prompt != earlierPrompt,
               "different nurture records shape the prompt differently") != 0) return 1;
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 4) return 1;
    const std::string resourcePath = argv[1];
    Dialogue dialogue(argv[2], argv[3]);
    Voice voice(resourcePath);
    Synth synth;
    if (!voice.ready()) return 1;

    Brain original(7, {1, 20});
    original.advance(100, 14);
    original.hear({"下雨了", 1});
    original.hear({"好冷", 2});
    original.hear({"好累", 3});
    const auto first = original.save();

    Brain coached(7, {1, 20});
    if (!coached.restore(first)) return 1;
    coached.advance(100, 14);
    coached.hear({"窗外有雨", 4});
    coached.hear({"不对", 5});
    coached.hear({"没错", 6});
    const auto second = coached.save();

    std::string earlierPrompt;
    std::string earlierAnswer;
    std::vector<DialogueTurn> history;
    for (const auto& snapshot : {first, second}) {
        Brain playing(7, {1, 20});
        if (!playing.restore(snapshot)) return 1;
        const auto reply = playing.hear({"窗外有雨", 5});
        if (reply.kind != ReplyKind::association && reply.kind != ReplyKind::murmur) return 1;
        DialogueInput input;
        input.memory = snapshot;
        input.stage = playing.cognitiveStage();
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
        if (checkTrace(*generated, "窗外有雨", history, earlierPrompt) != 0) {
            if (generated->trace) {
                std::cerr << "outcome: " << generated->trace->outcome
                          << ", output: " << generated->trace->output
                          << ", thinking: " << generated->trace->thinking << "\n";
            }
            return 1;
        }
        if (expect(generated->trace->imagery == "水 → 冷", "trace imagery") != 0) return 1;
        // With the presence penalty the brain must not re-emit its own
        // previous answer verbatim.
        if (expect(earlierAnswer.empty() || earlierAnswer != *generated->answer,
                   "the brain does not repeat itself verbatim") != 0) {
            std::cerr << "repeated answer: " << earlierAnswer << "\n";
            return 1;
        }
        earlierPrompt = generated->trace->prompt;
        earlierAnswer = *generated->answer;
        std::cout << *generated->answer << " (" << milliseconds << " ms, thinking "
                  << generated->trace->thinking.size() << " chars)\n";
        if (history.empty()) history.push_back({"窗外有雨", *generated->answer});
    }

    // Free conversation from the very first turn: a brand-new tank with no
    // accumulated concepts still gets a spoken answer. The desktop suppresses
    // the core's stage-1 auto replay (D11) and lets the model answer instead.
    Brain newborn(7, {1, 20});
    if (newborn.cognitiveStage() > 1) return 1;
    const auto early = newborn.hear({"你好呀", 7});
    if (early.kind != ReplyKind::replay) return 1;
    DialogueInput earlyInput;
    earlyInput.memory = newborn.save();
    earlyInput.stage = newborn.cognitiveStage();
    earlyInput.heard = "你好呀";
    earlyInput.imagery = "（没有新联想）";
    const auto earlyAnswer = run(dialogue, earlyInput);
    if (!earlyAnswer || checkTrace(*earlyAnswer, "你好呀", {}, earlierPrompt) != 0) {
        if (earlyAnswer && earlyAnswer->trace) {
            std::cerr << "early outcome: " << earlyAnswer->trace->outcome
                      << ", output: " << earlyAnswer->trace->output << "\n";
        }
        return 1;
    }
    std::cout << *earlyAnswer->answer << " (newborn)\n";

    DialogueInput followUp;
    followUp.memory = second;
    followUp.stage = 3;
    followUp.heard = "刚才说到哪里";
    followUp.imagery = "（没有新联想）";
    followUp.history = history;
    const auto answer = run(dialogue, followUp);
    if (!answer || checkTrace(*answer, "刚才说到哪里", history, earlierPrompt) != 0) {
        if (answer && answer->trace) {
            std::cerr << "follow-up outcome: " << answer->trace->outcome
                      << ", output: " << answer->trace->output << "\n";
        }
        return 1;
    }

    // Acceptance (D11): any word must get a semantically relevant free
    // answer — saying 你好 brings back a greeting, not an echo or word-list
    // strings.
    DialogueInput hello;
    hello.memory = second;
    hello.stage = 3;
    hello.heard = "你好";
    hello.imagery = "（没有新联想）";
    const auto greeting = run(dialogue, hello);
    if (!greeting || checkTrace(*greeting, "你好", {}, earlierPrompt) != 0) {
        if (greeting && greeting->trace) {
            std::cerr << "greeting outcome: " << greeting->trace->outcome
                      << ", output: " << greeting->trace->output << "\n";
        }
        return 1;
    }
    bool greeted = false;
    for (const auto* marker : {"你好", "哈喽", "嗨", "醒", "早上好", "好呀"}) {
        if (greeting->answer->find(marker) != std::string::npos) greeted = true;
    }
    if (expect(greeted, "greeting brings a greeting reply") != 0) {
        std::cerr << "greeting answer: " << *greeting->answer << "\n";
        return 1;
    }
    std::cout << *greeting->answer << " (greeting)\n";

    // The spoken answer is voiced through the local synthesizer, with a
    // graceful fallback when no Chinese voice is installed.
    if (synth.ready()) {
        if (!synth.begin(*answer->answer)) return 1;
        const auto clip = await(synth);
        if (clip.empty()) {
            std::cerr << "synth produced an empty clip\n";
            return 1;
        }
        std::cout << "synth clip: " << clip.size() << " samples\n";
        if (!synth.begin(*answer->answer)) return 1;
        if (await(synth).empty()) return 1;
    } else {
        if (synth.begin("你好")) return 1;
        std::cout << "no Chinese voice installed; fallback path verified\n";
    }

    Dialogue missing(argv[2], resourcePath + "/missing.gguf");
    if (missing.begin(DialogueInput{second, 3, "窗外有雨", {}, {}})) return 1;
    Dialogue silent("/usr/bin/true", argv[3]);
    const auto invalid = run(silent, DialogueInput{second, 3, "窗外有雨", {}, {}});
    if (!invalid || invalid->answer || !invalid->trace ||
        invalid->trace->outcome.find("回落") == std::string::npos) return 1;
    Dialogue timeout(argv[2], argv[3], 1ms);
    const auto slow = run(timeout, DialogueInput{second, 3, "窗外有雨", {}, {}});
    if (!slow || slow->answer || !slow->trace ||
        slow->trace->outcome.find("回落") == std::string::npos) return 1;
    return 0;
}
