#include "synth.hpp"

#include <chrono>
#include <iostream>
#include <thread>

using namespace vat::desktop;
using namespace std::chrono_literals;

namespace {

Recording await(Synth& synth) {
    const auto stop = std::chrono::steady_clock::now() + 15s;
    while (std::chrono::steady_clock::now() < stop) {
        if (!synth.busy()) return synth.poll();
        std::this_thread::sleep_for(10ms);
    }
    return {};
}

} // namespace

int main() {
    Synth synth;
    if (!synth.ready()) {
        // Graceful degradation: without /usr/bin/say or a Chinese voice the
        // caller falls back to the murmur clip; begin must refuse.
        if (synth.begin("你好")) {
            std::cerr << "begin accepted although the synthesizer is not ready\n";
            return 1;
        }
        std::cout << "synth unavailable; fallback verified\n";
        return 0;
    }

    if (!synth.begin("你好，我是缸中之脑")) {
        std::cerr << "begin rejected\n";
        return 1;
    }
    const auto clip = await(synth);
    if (clip.empty()) {
        std::cerr << "empty clip\n";
        return 1;
    }
    // 16 kHz mono: roughly half a second of speech at the very least.
    if (clip.size() < sampleRate / 2) {
        std::cerr << "clip too short: " << clip.size() << " samples\n";
        return 1;
    }
    std::cout << "clip: " << clip.size() << " samples ("
              << clip.size() / sampleRate << " s)\n";

    // Empty requests are rejected while busy text re-synthesizes fine.
    if (synth.begin("")) {
        std::cerr << "empty text accepted\n";
        return 1;
    }
    if (!synth.begin("窗外有雨，我听到了")) {
        std::cerr << "second begin rejected\n";
        return 1;
    }
    if (await(synth).empty()) {
        std::cerr << "second clip empty\n";
        return 1;
    }
    std::cout << "SYNTH-PASSED\n";
    return 0;
}
