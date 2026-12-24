#include "dialogue.hpp"

#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <string_view>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

extern char** environ;

namespace vat::desktop {
namespace {

using namespace std::chrono_literals;

constexpr std::array<const char*, conceptCount> names{"水", "冷", "向下", "安静", "里面", "光"};

std::string runCompletion(const std::string& runner, const std::string& model,
                          const std::string& grammar, const std::string& prompt,
                          const std::atomic<bool>& stopping, std::chrono::milliseconds timeout) {
    std::vector<std::string> arguments{
        runner, "-m", model, "-t", "4", "-c", "384", "-n", "25", "--temp", "0",
        "-ngl", "0", "--no-conversation", "--no-display-prompt", "--simple-io",
        "--no-warmup", "--grammar", grammar, "-p", prompt,
    };
    std::vector<char*> argv;
    for (auto& argument : arguments) argv.push_back(argument.data());
    argv.push_back(nullptr);

    int descriptors[2];
    if (pipe(descriptors) != 0) return {};
    const auto readEnd = descriptors[0];
    const auto writeEnd = descriptors[1];
    posix_spawn_file_actions_t actions;
    const bool initialized = posix_spawn_file_actions_init(&actions) == 0;
    pid_t process = 0;
    const bool started = initialized && fcntl(readEnd, F_SETFL, O_NONBLOCK) == 0 &&
        posix_spawn_file_actions_adddup2(&actions, writeEnd, STDOUT_FILENO) == 0 &&
        posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0) == 0 &&
        posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0) == 0 &&
        posix_spawn_file_actions_addclose(&actions, readEnd) == 0 &&
        posix_spawn_file_actions_addclose(&actions, writeEnd) == 0 &&
        posix_spawn(&process, runner.c_str(), &actions, nullptr, argv.data(), environ) == 0;
    if (initialized) posix_spawn_file_actions_destroy(&actions);
    close(writeEnd);
    if (!started) {
        close(readEnd);
        return {};
    }

    std::string output;
    int status = 0;
    pid_t finished = 0;
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    const auto readOutput = [&] {
        std::array<char, 512> buffer{};
        while (output.size() < 4096) {
            const auto count = read(readEnd, buffer.data(), buffer.size());
            if (count <= 0) break;
            output.append(buffer.data(), static_cast<std::size_t>(count));
        }
    };

    while (!stopping.load() && std::chrono::steady_clock::now() < deadline) {
        readOutput();
        finished = waitpid(process, &status, WNOHANG);
        if (finished == process || (finished < 0 && errno != EINTR) || output.size() >= 4096) break;
        std::this_thread::sleep_for(10ms);
    }
    if (finished == 0 || (finished < 0 && errno == EINTR)) {
        kill(process, SIGKILL);
        while (waitpid(process, &status, 0) < 0 && errno == EINTR) {}
    } else {
        readOutput();
    }
    close(readEnd);
    if (finished != process || !WIFEXITED(status) || WEXITSTATUS(status) != 0 || output.size() >= 4096) {
        return {};
    }
    constexpr std::string_view whitespace = " \t\r\n";
    constexpr std::string_view completionMarker = "[end of text]";
    const auto last = output.find_last_not_of(whitespace);
    if (last == std::string::npos) return {};
    output.resize(last + 1);
    if (output.size() >= completionMarker.size() &&
        output.compare(output.size() - completionMarker.size(), completionMarker.size(), completionMarker) == 0) {
        output.resize(output.size() - completionMarker.size());
    }
    const auto first = output.find_first_not_of(whitespace);
    if (first == std::string::npos) return {};
    return output.substr(first, output.find_last_not_of(whitespace) - first + 1);
}

} // namespace

Dialogue::Dialogue(std::string runner, std::string model, std::chrono::milliseconds timeout)
    : runner_(std::move(runner)), model_(std::move(model)), timeout_(timeout) {}

Dialogue::~Dialogue() {
    stopping_.store(true);
    if (result_.valid()) result_.wait();
}

bool Dialogue::begin(Path path, const Snapshot& memory) {
    if (result_.valid() || access(runner_.c_str(), X_OK) != 0 || access(model_.c_str(), R_OK) != 0) {
        return false;
    }
    result_ = std::async(std::launch::async, [this, path, memory] { return generate(path, memory); });
    return true;
}

std::optional<DialogueResult> Dialogue::poll() {
    if (!result_.valid() || result_.wait_for(0s) != std::future_status::ready) return std::nullopt;
    return result_.get();
}

DialogueResult Dialogue::generate(Path path, const Snapshot& memory) const {
    const auto start = static_cast<unsigned>(path.start);
    const auto end = static_cast<unsigned>(path.end);
    if (start >= names.size() || end >= names.size()) return {};
    const std::string first = names[start];
    const std::string second = names[end];
    const Path reversed{path.end, path.start};
    const std::array<DialogueLine, 4> choices{{
        {path, 220, first + "，" + second + "。"},
        {path, 410, first + "。" + second + "。"},
        {reversed, 220, second + "，" + first + "。"},
        {reversed, 410, second + "。" + first + "。"},
    }};

    std::string grammar = "root ::= ";
    for (unsigned i = 0; i < choices.size(); ++i) {
        if (i != 0) grammar += " | ";
        grammar += "\"" + choices[i].text + "\"";
    }
    grammar += '\n';

    const auto weight = memory.weights[start][end];
    const auto prompt = "<|im_start|>system\n你是玻璃缸里会说很短中文的脑。"
        "只用这次联想里的两个词，各说一次。犹疑时先说终点并分成两句，"
        "熟悉时先说起点并连成一句。<|im_end|>\n<|im_start|>user\n起点：" +
        first + "，终点：" + second + "。熟悉度：" + std::to_string(weight) +
        "，困惑：" + std::to_string(memory.confusion) +
        "，已记住的意象位图：" + std::to_string(memory.seenConcepts) +
        "。<|im_end|>\n<|im_start|>assistant\n";

    const auto text = runCompletion(runner_, model_, grammar, prompt, stopping_, timeout_);
    for (const auto& choice : choices) {
        if (choice.text == text) return {choice};
    }
    return {};
}

} // namespace vat::desktop
