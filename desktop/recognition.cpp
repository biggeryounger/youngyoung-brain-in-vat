#include "recognition.hpp"

#include <whisper.h>

#include <algorithm>
#include <chrono>
#include <string_view>
#include <thread>
#include <utility>

namespace vat::desktop {

std::string normalizeSpeech(std::string_view speech) {
    struct Replacement {
        std::string_view from;
        std::string_view to;
    };
    constexpr Replacement replacements[] = {
        {" ", ""}, {"\n", ""}, {"\t", ""}, {"\r", ""},
        {"。", ""}, {"，", ""}, {"！", ""}, {"？", ""}, {"、", ""},
        {".", ""}, {",", ""}, {"!", ""}, {"?", ""},
        {"餵", "喂"}, {"靜", "静"}, {"裏", "里"}, {"裡", "里"},
        {"對", "对"}, {"錯", "错"}, {"謊", "谎"}, {"說", "说"},
        {"喂食", "投喂"}, {"投餵", "投喂"}, {"複述", "复述"}, {"復述", "复述"},
    };

    std::string normalized;
    while (!speech.empty()) {
        const auto replacement = std::find_if(std::begin(replacements), std::end(replacements),
            [speech](const auto& item) { return speech.substr(0, item.from.size()) == item.from; });
        if (replacement != std::end(replacements)) {
            normalized.append(replacement->to);
            speech.remove_prefix(replacement->from.size());
        } else {
            normalized.push_back(speech.front());
            speech.remove_prefix(1);
        }
    }
    return normalized;
}

Recognizer::Recognizer(const std::string& modelPath, const std::string& keywordModelPath)
    : keywords_(keywordModelPath) {
    auto parameters = whisper_context_default_params();
    parameters.use_gpu = false;
    context_ = whisper_init_from_file_with_params(modelPath.c_str(), parameters);
}

Recognizer::~Recognizer() {
    abort_.store(true);
    if (result_.valid()) result_.wait();
    if (context_) whisper_free(context_);
}

void Recognizer::submit(Recording recording, std::optional<std::uint64_t> capturedAt,
                        bool allowCorrection) {
    if (busy() || recording.empty()) return;
    Recognition input{std::move(recording), {}, capturedAt, allowCorrection};
    result_ = std::async(std::launch::async, [this, input = std::move(input)]() mutable {
        return transcribe(std::move(input));
    });
}

std::optional<Recognition> Recognizer::poll() {
    if (!busy() || result_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        return std::nullopt;
    }
    return result_.get();
}

Recognition Recognizer::transcribe(Recognition result) {
    result.text = keywords_.recognize(result.recording, result.allowCorrection);
    if (!result.text.empty() || !context_) return result;

    // Pad short utterances so the encoder also sees context after the final syllable.
    std::vector<float> samples(std::max<std::size_t>(result.recording.size(), 2 * sampleRate), 0);
    std::transform(result.recording.begin(), result.recording.end(), samples.begin(),
                   [](auto sample) { return static_cast<float>(sample) / 32768; });

    auto parameters = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
    parameters.language = "zh";
    parameters.n_threads = static_cast<int>(std::clamp(std::thread::hardware_concurrency(), 1u, 4u));
    parameters.no_context = true;
    parameters.no_timestamps = true;
    parameters.print_progress = false;
    parameters.print_realtime = false;
    parameters.print_timestamps = false;
    parameters.suppress_nst = true;
    parameters.temperature_inc = 0;
    parameters.abort_callback = [](void* value) { return static_cast<std::atomic<bool>*>(value)->load(); };
    parameters.abort_callback_user_data = &abort_;
    if (whisper_full(context_, parameters, samples.data(), static_cast<int>(samples.size())) != 0) {
        return result;
    }

    std::string text;
    for (int segment = 0; segment < whisper_full_n_segments(context_); ++segment) {
        if (whisper_full_get_segment_no_speech_prob(context_, segment) >= 0.6f) continue;
        text += whisper_full_get_segment_text(context_, segment);
    }
    result.text = normalizeSpeech(text);
    return result;
}

} // namespace vat::desktop
