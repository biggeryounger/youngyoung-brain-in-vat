#include "brain.hpp"
#include "dialogue.hpp"
#include "synth.hpp"

#include <chrono>
#include <iostream>
#include <thread>

using namespace vat;
using namespace vat::desktop;
using namespace std::chrono_literals;

namespace {

std::optional<DialogueResult> run(Dialogue& dialogue, const DialogueInput& input) {
    if (!dialogue.begin(input)) return std::nullopt;
    const auto stop = std::chrono::steady_clock::now() + 30s;
    while (std::chrono::steady_clock::now() < stop) {
        if (auto result = dialogue.poll()) return result;
        std::this_thread::sleep_for(10ms);
    }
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

bool valid(const DialogueResult& result, const std::string& heard) {
    return result.trace && result.answer && result.trace->heard == heard &&
        result.trace->prompt.find("【对方刚才说】" + heard) != std::string::npos &&
        result.trace->output == *result.answer && result.trace->outcome == "本地模型" &&
        result.trace->elapsedMs > 0 && result.answer->size() <= 192 &&
        result.answer->find('<') == std::string::npos;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 4) return 1;
    const std::string resourcePath = argv[1];
    Dialogue dialogue(argv[2], argv[3]);
    Synth synth;

    Brain firstBrain;
    firstBrain.quotaSnapshot(90, 80, 1);
    DialogueInput firstInput{firstBrain.save(), "窗外有雨", {}};
    const auto first = run(dialogue, firstInput);
    if (!first || !valid(*first, firstInput.heard)) return 1;
    std::cout << *first->answer << " (" << first->trace->elapsedMs << " ms)\n";

    Brain secondBrain;
    secondBrain.quotaSnapshot(15, 20, 2);
    DialogueInput secondInput{secondBrain.save(), "刚才说到哪里", {{"窗外有雨", *first->answer}}};
    const auto second = run(dialogue, secondInput);
    if (!second || !valid(*second, secondInput.heard) ||
        second->trace->prompt.find("我说：窗外有雨") == std::string::npos ||
        second->trace->prompt == first->trace->prompt) return 1;
    std::cout << *second->answer << " (follow-up)\n";

    DialogueInput hello{firstBrain.save(), "你好", {}};
    const auto greeting = run(dialogue, hello);
    if (!greeting || !valid(*greeting, "你好")) return 1;
    bool greeted = false;
    for (const auto* marker : {"你好", "哈喽", "嗨", "醒", "早上好", "好呀"}) {
        if (greeting->answer->find(marker) != std::string::npos) greeted = true;
    }
    if (!greeted) return 1;
    std::cout << *greeting->answer << " (greeting)\n";

    if (synth.ready()) {
        if (!synth.begin(*second->answer) || await(synth).empty()) return 1;
    } else if (synth.begin("你好")) {
        return 1;
    }

    Dialogue missing(argv[2], resourcePath + "/missing.gguf");
    if (missing.begin(firstInput)) return 1;
    Dialogue silent("/usr/bin/true", argv[3]);
    const auto invalid = run(silent, firstInput);
    if (!invalid || invalid->answer || !invalid->trace ||
        invalid->trace->outcome.find("回落") == std::string::npos) return 1;
    Dialogue timeout(argv[2], argv[3], 1ms);
    const auto slow = run(timeout, firstInput);
    if (!slow || slow->answer || !slow->trace ||
        slow->trace->outcome.find("回落") == std::string::npos) return 1;
    return 0;
}
