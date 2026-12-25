#include "dialogue.hpp"

#include "concepts.hpp"

#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <fcntl.h>
#include <functional>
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

constexpr unsigned maxHistoryTurns = 6;
constexpr std::size_t maxTurnChars = 240;
constexpr unsigned maxAnswerWords = 8;

// Trims overly long player or brain text without splitting a UTF-8 sequence.
std::string clipped(const std::string& text) {
    if (text.size() <= maxTurnChars) return text;
    std::size_t cut = maxTurnChars;
    while (cut < text.size() && (text[cut] & 0xC0) == 0x80) ++cut;
    return text.substr(0, cut) + "…";
}

std::string trim(std::string text) {
    constexpr std::string_view whitespace = " \t\r\n";
    const auto last = text.find_last_not_of(whitespace);
    if (last == std::string::npos) return {};
    text.resize(last + 1);
    const auto first = text.find_first_not_of(whitespace);
    return first == std::string::npos ? std::string{} : text.substr(first);
}

// The prompt carries the recognized words, the recent session turns and the
// nurture state, so the model can follow up on what was actually said.
std::string buildPrompt(const DialogueInput& input) {
    if (input.path) {
        const auto start = static_cast<unsigned>(input.path->start);
        const auto end = static_cast<unsigned>(input.path->end);
        if (start >= conceptCount || end >= conceptCount) return {};
    }
    std::string seen;
    for (unsigned i = 0; i < conceptCount; ++i) {
        if (input.memory.seenConcepts & (1u << i)) {
            if (!seen.empty()) seen += "、";
            seen += std::string(conceptName(i));
        }
    }
    std::string prompt =
        "<|im_start|>system\n"
        "你是玻璃缸里的一颗脑，只会用很短的中文回答。"
        "先在思考里琢磨这次听到的话、之前聊过的内容、熟悉的词和本轮联想，思考不超过三句。"
        "思考结束后只写答案本身，不写别的字。"
        "答案只能用这些词：水、冷、向下、安静、里面、光。一到三个词，词之间用中文逗号或句号，"
        "结尾可加一个句号。优先说本轮联想的两个词，也可以加一个听到或想到的词。<|im_end|>\n"
        "<|im_start|>user\n这次听到：" + clipped(input.heard) + "\n";
    if (!input.history.empty()) {
        prompt += "之前的对话：\n";
        for (const auto& turn : input.history) {
            prompt += "我说：" + clipped(turn.heard) + "\n你说：" +
                (turn.said.empty() ? "（含混地咕哝）" : clipped(turn.said)) + "\n";
        }
    }
    if (input.path) {
        const auto start = static_cast<unsigned>(input.path->start);
        const auto end = static_cast<unsigned>(input.path->end);
        prompt += std::string("本轮联想：") + std::string(conceptName(start)) + " → " +
            std::string(conceptName(end)) + "，熟悉度" + std::to_string(input.memory.weights[start][end]);
    } else {
        prompt += "本轮没有新的联想，接着刚才的话题聊";
    }
    prompt += std::string("，困惑") + std::to_string(input.memory.confusion) +
        "次，记住的意象：" + (seen.empty() ? "还没有" : seen) + "。<|im_end|>\n"
        "<|im_start|>assistant\n<think>\n";
    return prompt;
}

// The grammar keeps the whole completion inside the think block and the
// speakable word list, so any accepted output can be voiced. One to three
// words, separated by a Chinese comma or period, with an optional period.
std::string buildGrammar() {
    std::string grammar =
        "root ::= think \"</think>\" answer\n"
        "think ::= [^<]*\n"
        "answer ::= word (sep word)? (sep word)? tail?\n"
        "tail ::= \"。\"\n"
        "sep ::= \"，\" | \"。\"\n"
        "word ::= ";
    for (unsigned i = 0; i < conceptCount; ++i) {
        if (i) grammar += " | ";
        grammar += "\"" + std::string(conceptName(i)) + "\"";
    }
    grammar += '\n';
    return grammar;
}

std::string runCompletion(const std::string& runner, const std::string& model,
                          const std::string& grammar, const std::string& prompt,
                          const std::atomic<bool>& stopping, std::chrono::milliseconds timeout,
                          const std::function<void(const std::string&)>& streamed) {
    std::vector<std::string> arguments{
        runner, "-m", model, "-t", "4", "-c", "1536", "-n", "560",
        "--temp", "0.6", "--top-p", "0.95", "--top-k", "20",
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
            if (streamed) streamed(output);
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

bool Dialogue::begin(DialogueInput input) {
    if (result_.valid() || input.heard.empty() ||
        access(runner_.c_str(), X_OK) != 0 || access(model_.c_str(), R_OK) != 0) {
        return false;
    }
    if (input.history.size() > maxHistoryTurns) {
        input.history.erase(input.history.begin(), input.history.end() - maxHistoryTurns);
    }
    {
        const std::unique_lock lock(streamMutex_);
        stream_.clear();
    }
    result_ = std::async(std::launch::async, [this, input = std::move(input)] {
        return generate(input);
    });
    return true;
}

std::optional<DialogueResult> Dialogue::poll() {
    if (!result_.valid() || result_.wait_for(0s) != std::future_status::ready) return std::nullopt;
    {
        const std::unique_lock lock(streamMutex_);
        stream_.clear();
    }
    return result_.get();
}

std::string Dialogue::stream() const {
    const std::shared_lock lock(streamMutex_);
    return stream_;
}

DialogueResult Dialogue::generate(const DialogueInput& input) const {
    const auto startedAt = std::chrono::steady_clock::now();
    DialogueTrace trace;
    trace.heard = input.heard;
    trace.imagery = input.imagery;
    trace.prompt = buildPrompt(input);
    if (trace.prompt.empty()) {
        trace.outcome = "联想路径无效，已回落";
        return {std::nullopt, trace};
    }
    const auto raw = runCompletion(runner_, model_, buildGrammar(), trace.prompt,
        stopping_, timeout_, [this](const std::string& partial) {
            const std::unique_lock lock(streamMutex_);
            stream_ = partial;
        });
    trace.elapsedMs = static_cast<unsigned>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - startedAt).count());

    constexpr std::string_view boundary = "</think>";
    DialogueResult result;
    result.trace = trace;
    const auto split = raw.find(boundary);
    if (raw.empty() || split == std::string::npos) {
        result.trace->thinking = trim(raw);
        result.trace->outcome = "无有效回答，已回落";
        return result;
    }
    result.trace->thinking = trim(raw.substr(0, split));
    const auto answer = trim(raw.substr(split + boundary.size()));
    result.trace->output = answer;
    auto line = parseDialogueLine(answer);
    if (!line) {
        result.trace->outcome = "回答不在词表内，已回落";
        return result;
    }
    result.trace->outcome = "本地模型";
    result.line = std::move(line);
    return result;
}

std::optional<DialogueLine> parseDialogueLine(const std::string& answer) {
    constexpr std::array<std::string_view, 9> separators{
        "，", "。", "！", "？", "；", "、", "\n", " ", "\t",
    };
    DialogueLine line;
    unsigned pause = 220;
    std::string word;
    bool spoken = false;
    std::size_t offset = 0;
    const auto flush = [&](bool trailing) -> bool {
        if (word.empty()) return true;
        const auto index = conceptIndex(word);
        if (!index || line.concepts.size() >= maxAnswerWords) return false;
        line.concepts.push_back(*index);
        line.pausesMs.push_back(trailing ? 0u : pause);
        word.clear();
        spoken = true;
        return true;
    };
    while (offset < answer.size()) {
        bool matched = false;
        for (const auto separator : separators) {
            if (answer.compare(offset, separator.size(), separator) == 0) {
                pause = separator == "，" || separator == "、" ? 220u : 410u;
                if (!flush(false)) return std::nullopt;
                offset += separator.size();
                matched = true;
                break;
            }
        }
        if (!matched) {
            word.push_back(answer[offset]);
            ++offset;
        }
    }
    if (!flush(true) || !spoken || line.concepts.empty()) return std::nullopt;
    line.text = answer;
    return line;
}

} // namespace vat::desktop
