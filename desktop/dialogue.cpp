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

// The system prompt is the V3.4 chat persona supplied by the user: conversational,
// mood-aware, no imagery bookkeeping in the prompt. The model only sees the
// heard words, the recent session turns and an internal-state hint.
std::string buildPrompt(const DialogueInput& input) {
    std::string prompt =
        "<|im_start|>system\n"
        "你是住在玻璃缸里的一颗脑，正在用中文和眼前的人聊天。你有点好奇，有自己的心情，熟了以后偶尔会开个小玩笑。平时像聊天一样说话。\n"
        "先接住对方这次想说的事。如果对方接着上文讲，就顺着聊。对方问你，就先回答。对方分享感受，就回应那件具体的事。有必要问时再问，一次问一个。\n"
        "通常说一两句，长短随话题。用嘴里说得出来的词。像「嗯」「啊」「哦」这样的语气词，顺口时才用。\n"
        "成熟度低时，话可以少一点，想法直接一点。成熟后，更能接住玩笑和弦外之音。心情和活力只影响语气。只有和这句话有关时，才提起联想或记住的东西。聊到缸、玻璃或自己的感觉时，可以从你的视角说。\n"
        "如果一句话听起来有点怪，能从上下文猜到意思就接着聊。如果关键信息确实没听清，就问那一小段，例如「你刚才说要去哪儿？」\n"
        "只输出要说出口的话；说出口的话里不要带思考过程、舞台动作或内部状态。<|im_end|>\n"
        "<|im_start|>user\n";
    prompt += std::string("（内部状态，不要在回答里提及：成熟度") +
        std::to_string(input.stage > 3 ? 4 : input.stage) + "/4，心情" +
        std::to_string(input.memory.mood) + "/100，活力" +
        std::to_string(input.memory.vitality) + "/100）\n";
    if (!input.history.empty()) {
        prompt += "之前聊过的：\n";
        for (const auto& turn : input.history) {
            prompt += "我说：" + clipped(turn.heard) + "\n你说：" +
                (turn.said.empty() ? "（含混地咕哝）" : clipped(turn.said)) + "\n";
        }
    }
    prompt += "【对方刚才说】" + clipped(input.heard) + "<|im_end|>\n"
        // Qwen3 chat (non-thinking) mode: an empty think block precedes the
        // spoken answer, so the completion itself is the reply.
        "<|im_start|>assistant\n<think>\n\n</think>\n\n";
    return prompt;
}

// The answer is free bounded text: the model may speak any short Chinese
// sentence, which is then voiced through local speech synthesis. The grammar
// only bounds the length and keeps the completion away from template tokens.
std::string buildGrammar() {
    return "root ::= [^\\r\\n<]{1,64}\n";
}

std::string runCompletion(const std::string& runner, const std::string& model,
                          const std::string& grammar, const std::string& prompt,
                          const std::atomic<bool>& stopping, std::chrono::milliseconds timeout,
                          const std::function<void(const std::string&)>& streamed) {
    std::vector<std::string> arguments{
        runner, "-m", model, "-t", "4", "-c", "1536", "-n", "120",
        "--temp", "0.7", "--top-p", "0.95", "--top-k", "20",
        // Quantized Qwen3 models tend to re-emit their own earlier answers
        // from the session history; Qwen recommends a presence penalty, and
        // DRY specifically discourages repeating whole sentences.
        "--presence-penalty", "1.2", "--repeat-penalty", "1.1",
        "--dry-penalty-last-n", "1024", "--dry-multiplier", "1.0",
        "--dry-allowed-length", "4",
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

    // Chat (non-thinking) mode: the whole completion is the spoken answer.
    DialogueResult result;
    result.trace = trace;
    // Drop emoji: the speech synthesizer cannot voice them and the persona
    // keeps the spoken line textual.
    std::string answer;
    for (std::size_t i = 0; i < raw.size();) {
        const auto byte = static_cast<unsigned char>(raw[i]);
        std::size_t length = 1;
        std::uint32_t codepoint = byte;
        if (byte >= 0xF0) { length = 4; codepoint = byte & 0x07; }
        else if (byte >= 0xE0) { length = 3; codepoint = byte & 0x0F; }
        else if (byte >= 0xC0) { length = 2; codepoint = byte & 0x1F; }
        if (length > 1 && i + length <= raw.size()) {
            for (std::size_t c = 1; c < length; ++c) {
                codepoint = (codepoint << 6) | (static_cast<unsigned char>(raw[i + c]) & 0x3F);
            }
        }
        if (codepoint < 0x1F000) answer.append(raw, i, length);
        i += length;
    }
    answer = trim(answer);
    if (answer.empty()) {
        result.trace->outcome = "无有效回答，已回落";
        return result;
    }
    result.trace->output = answer;
    result.trace->outcome = "本地模型";
    result.answer = answer;
    return result;
}

} // namespace vat::desktop
