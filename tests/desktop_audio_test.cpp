#include "audio.hpp"
#include "response.hpp"

#include <algorithm>
#include <iostream>

using namespace vat::desktop;

bool checkResponse() {
    const Recording input(5000, 12000);
    const auto processed = mechanical(input);
    if (processed.size() != 5560 || processed.front() != 0 || processed.back() != 0 ||
        !std::all_of(processed.begin() + 3840, processed.begin() + 4400,
                     [](auto sample) { return sample == 0; }) || processed[100] == input[100]) {
        return false;
    }

    Response response;
    if (!response.begin(processed, 1000) || response.begin(processed, 1010) ||
        response.phase(1239) != ResponsePhase::noticed ||
        response.phase(1240) != ResponsePhase::hesitating ||
        !response.takePlayback(1459).empty() || response.takePlayback(1460) != processed ||
        response.phase(1500) != ResponsePhase::speaking || !response.takePlayback(1600).empty()) {
        return false;
    }
    response.finishPlayback(1800);
    return response.phase(2239) == ResponsePhase::settling &&
           response.phase(2240) == ResponsePhase::idle;
}

int main() {
    if (!checkResponse()) {
        std::cerr << "Mechanical replay or response timing failed\n";
        return 1;
    }
    SpeechBuffer input;
    AudioFrame silence{};
    AudioFrame voiced{};
    voiced.fill(2000);

    if (!input.push(silence).empty() || input.recording()) {
        std::cerr << "Silence began a recording\n";
        return 1;
    }
    input.push(voiced);
    for (unsigned frame = 0; frame < 24; ++frame) {
        if (!input.push(silence).empty()) {
            std::cerr << "Noise was reported as speech\n";
            return 1;
        }
    }
    if (input.recording()) return 1;

    for (unsigned frame = 0; frame < 6; ++frame) input.push(voiced);
    if (!input.recording()) return 1;
    for (unsigned frame = 0; frame < 23; ++frame) {
        if (!input.push(silence).empty()) return 1;
    }
    const auto clip = input.push(silence);
    if (input.recording() || clip.size() != 11 * voiced.size() ||
        clip.front() != voiced.front() || clip.back() != 0) {
        std::cerr << "Speech segment contains the wrong frames\n";
        return 1;
    }

    if (SDL_setenv("SDL_AUDIODRIVER", "dummy", 1) != 0 || SDL_Init(SDL_INIT_AUDIO) != 0) {
        std::cerr << SDL_GetError() << '\n';
        return 1;
    }
    int result = 0;
    {
        Audio audio;
        Audio probe;
        const Recording quiet(sampleRate, 0);
        if (!audio.open() || !audio.play(quiet) || !audio.playing()) {
            std::cerr << "SDL test-device playback failed: " << SDL_GetError() << '\n';
            result = 1;
        }
        audio.close();
        if (!probe.open()) {
            std::cerr << "SDL test-device reopen failed: " << SDL_GetError() << '\n';
            result = 1;
        }
    }
    SDL_Quit();
    return result;
}
