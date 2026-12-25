#include "synth.hpp"

#include <SDL.h>

#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <utility>

extern char** environ;

namespace vat::desktop {
namespace {

using namespace std::chrono_literals;

constexpr std::chrono::milliseconds synthTimeout{6000};
constexpr const char* sayBinary = "/usr/bin/say";
constexpr int synthRate = 16000;

// Voice preference: the classic Mandarin voice first, then any zh_CN voice
// listed by `say -v '?'`. The language column is the first token that looks
// like a BCP-47 code, which keeps multi-word voice names intact.
std::string pickVoice() {
    const std::string binary = sayBinary;
    std::vector<std::string> arguments{"-v", "?"};
    std::vector<char*> argv;
    argv.push_back(const_cast<char*>(binary.c_str()));
    for (auto& argument : arguments) argv.push_back(argument.data());
    argv.push_back(nullptr);

    int descriptors[2];
    if (pipe(descriptors) != 0) {
        std::fprintf(stderr, "synth: pipe failed: %s\n", std::strerror(errno));
        return {};
    }
    posix_spawn_file_actions_t actions;
    const bool initialized = posix_spawn_file_actions_init(&actions) == 0;
    pid_t process = 0;
    const bool started = initialized && fcntl(descriptors[1], F_SETFL, O_NONBLOCK) == 0 &&
        posix_spawn_file_actions_adddup2(&actions, descriptors[1], STDOUT_FILENO) == 0 &&
        posix_spawn_file_actions_addclose(&actions, descriptors[0]) == 0 &&
        posix_spawn(&process, binary.c_str(), &actions, nullptr, argv.data(), environ) == 0;
    if (initialized) posix_spawn_file_actions_destroy(&actions);
    close(descriptors[1]);
    if (!started) {
        std::fprintf(stderr, "synth: could not spawn the voice listing: %s\n", std::strerror(errno));
        close(descriptors[0]);
        return {};
    }

    std::string listing;
    std::array<char, 512> buffer{};
    for (;;) {
        const auto count = read(descriptors[0], buffer.data(), buffer.size());
        if (count <= 0) break;
        listing.append(buffer.data(), static_cast<std::size_t>(count));
        if (listing.size() > 65536) break;
    }
    close(descriptors[0]);
    int status = 0;
    while (waitpid(process, &status, 0) < 0 && errno == EINTR) {}
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        std::fprintf(stderr, "synth: the voice listing exited abnormally (%d)\n", status);
    }

    std::string fallback;
    std::size_t position = 0;
    while (position < listing.size()) {
        const auto end = listing.find('\n', position);
        const auto line = listing.substr(position,
            end == std::string::npos ? std::string::npos : end - position);
        position = end == std::string::npos ? listing.size() : end + 1;

        std::size_t tokenStart = 0;
        std::string name;
        bool zhChina = false;
        while (tokenStart < line.size()) {
            while (tokenStart < line.size() && line[tokenStart] == ' ') ++tokenStart;
            if (tokenStart >= line.size()) break;
            auto tokenEnd = tokenStart;
            while (tokenEnd < line.size() && line[tokenEnd] != ' ') ++tokenEnd;
            const auto token = line.substr(tokenStart, tokenEnd - tokenStart);
            const bool chineseCode = (token.compare(0, 3, "zh_") == 0 && token.size() >= 5) ||
                (token.compare(0, 3, "cmn") == 0 && token.size() >= 4);
            if (chineseCode) {
                zhChina = true;
                break;
            }
            if (name.empty()) name = token;
            else name += " " + token;
            tokenStart = tokenEnd;
        }
        if (!zhChina || name.empty()) continue;
        if (name == "Tingting" || name == "婷婷" || name.find("Tingting") != std::string::npos) {
            return name;
        }
        if (fallback.empty()) fallback = name;
    }
    if (fallback.empty()) {
        std::fprintf(stderr, "synth: no zh_CN voice found in the listing (%zu bytes)\n", listing.size());
    }
    return fallback;
}

// Resamples to the project sample rate when the synthesized clip deviates.
Recording resampleToProjectRate(const Recording& input, int channels, int rate) {
    Recording mono;
    if (input.empty() || channels <= 0) return mono;
    if (channels > 1) {
        mono.reserve(input.size() / channels);
        for (std::size_t i = 0; i + channels <= input.size(); i += channels) {
            std::int32_t mix = 0;
            for (int c = 0; c < channels; ++c) mix += input[i + static_cast<std::size_t>(c)];
            mono.push_back(static_cast<std::int16_t>(mix / channels));
        }
    } else {
        mono = input;
    }
    if (mono.empty()) return mono;
    if (rate == synthRate) return mono;
    const auto frames = mono.size();
    Recording output;
    output.reserve(frames * synthRate / rate + 1);
    for (std::size_t i = 0; i * synthRate < frames * rate; ++i) {
        const auto position = i * rate / synthRate;
        output.push_back(mono[position < frames ? position : frames - 1]);
    }
    return output;
}

} // namespace

Synth::Synth() {
    if (access(sayBinary, X_OK) != 0) {
        std::fprintf(stderr, "synth: %s is unavailable\n", sayBinary);
        return;
    }
    voice_ = pickVoice();
    if (voice_.empty()) {
        // Defensive fallback: the classic Mandarin voice exists on most
        // macOS installs even when the listing parse comes up empty.
        voice_ = "Tingting";
        std::fprintf(stderr, "synth: the voice listing yielded nothing, falling back to Tingting\n");
    }
    ready_ = !voice_.empty();
    std::fprintf(stderr, "synth: ready with voice \"%s\"\n", voice_.c_str());
}

Synth::~Synth() {
    stopping_.store(true);
    if (result_.valid()) result_.wait();
}

bool Synth::begin(const std::string& text) {
    if (!ready_ || result_.valid() || text.empty()) return false;
    result_ = std::async(std::launch::async, [this, text] { return synthesize(text); });
    return true;
}

Recording Synth::poll() {
    if (!result_.valid() || result_.wait_for(0s) != std::future_status::ready) return {};
    return result_.get();
}

void Synth::cancel() {
    stopping_.store(true);
    if (result_.valid()) {
        result_.wait();
        result_ = std::future<Recording>();
    }
    stopping_.store(false);
}

Recording Synth::synthesize(const std::string& text) {
    char templateName[] = "/tmp/vat-say-XXXXXX";
    const int descriptor = mkstemp(templateName);
    if (descriptor < 0) {
        std::fprintf(stderr, "synth: mkstemp failed: %s\n", std::strerror(errno));
        return {};
    }
    close(descriptor);
    const std::string output = std::string(templateName) + ".wav";

    const std::string binary = sayBinary;
    std::vector<std::string> arguments{
        "-v", voice_, "--file-format=WAVE", "--data-format=LEI16@16000",
        "-o", output, text,
    };
    std::vector<char*> argv;
    argv.push_back(const_cast<char*>(binary.c_str()));
    for (auto& argument : arguments) argv.push_back(argument.data());
    argv.push_back(nullptr);

    posix_spawn_file_actions_t actions;
    const bool initialized = posix_spawn_file_actions_init(&actions) == 0;
    pid_t process = 0;
    const bool started = initialized &&
        posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0) == 0 &&
        posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0) == 0 &&
        posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0) == 0 &&
        posix_spawn(&process, binary.c_str(), &actions, nullptr, argv.data(), environ) == 0;
    if (initialized) posix_spawn_file_actions_destroy(&actions);
    if (!started) {
        std::fprintf(stderr, "synth: could not spawn say: %s\n", std::strerror(errno));
        return {};
    }

    int status = 0;
    pid_t finished = 0;
    const auto deadline = std::chrono::steady_clock::now() + synthTimeout;
    while (std::chrono::steady_clock::now() < deadline) {
        finished = waitpid(process, &status, WNOHANG);
        if (finished == process || (finished < 0 && errno != EINTR)) break;
        if (stopping_.load()) break;
        std::this_thread::sleep_for(10ms);
    }
    if (finished == 0 || (finished < 0 && errno == EINTR)) {
        kill(process, SIGKILL);
        while (waitpid(process, &status, 0) < 0 && errno == EINTR) {}
        std::fprintf(stderr, "synth: say timed out or was stopped\n");
    }
    if (finished != process || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        std::fprintf(stderr, "synth: say exited abnormally (finished=%d, status=%d)\n", finished, status);
        unlink(output.c_str());
        unlink(templateName);
        return {};
    }

    SDL_AudioSpec spec{};
    Uint8* data = nullptr;
    Uint32 bytes = 0;
    if (!SDL_LoadWAV(output.c_str(), &spec, &data, &bytes)) {
        std::fprintf(stderr, "synth: SDL_LoadWAV failed: %s\n", SDL_GetError());
        unlink(output.c_str());
        unlink(templateName);
        return {};
    }
    Recording samples;
    if (spec.format == AUDIO_S16SYS && bytes % sizeof(std::int16_t) == 0 && spec.channels > 0) {
        const auto count = bytes / sizeof(std::int16_t);
        Recording raw(count);
        if (count != 0) std::memcpy(raw.data(), data, bytes);
        samples = resampleToProjectRate(raw, spec.channels, spec.freq);
    }
    SDL_FreeWAV(data);
    unlink(output.c_str());
    unlink(templateName);
    return samples;
}

} // namespace vat::desktop
