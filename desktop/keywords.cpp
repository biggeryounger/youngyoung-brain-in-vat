#include "keywords.hpp"

#include <c-api.h>

#include <algorithm>
#include <memory>

namespace vat::desktop {
namespace {

constexpr char correctionKeywords[] =
    "b ú d uì @不对/b ù d uì @不对/m éi c uò @没错/c uò l e @错了/b ú sh ì @不是";

constexpr char keywords[] =
    "t óu w èi @投喂\n"
    "x ǐng x ǐng @醒醒\n"
    "x íng x ǐng @醒醒\n"
    "x íng x íng @醒醒\n";

} // namespace

KeywordSpotter::KeywordSpotter(const std::string& modelPath) {
    const auto encoder = modelPath + "/encoder-epoch-12-avg-2-chunk-16-left-64.int8.onnx";
    const auto decoder = modelPath + "/decoder-epoch-12-avg-2-chunk-16-left-64.onnx";
    const auto joiner = modelPath + "/joiner-epoch-12-avg-2-chunk-16-left-64.int8.onnx";
    const auto tokens = modelPath + "/tokens.txt";

    SherpaOnnxKeywordSpotterConfig config{};
    config.feat_config.sample_rate = sampleRate;
    config.feat_config.feature_dim = 80;
    config.model_config.transducer.encoder = encoder.c_str();
    config.model_config.transducer.decoder = decoder.c_str();
    config.model_config.transducer.joiner = joiner.c_str();
    config.model_config.tokens = tokens.c_str();
    config.model_config.num_threads = 1;
    config.model_config.provider = "cpu";
    config.max_active_paths = 4;
    config.num_trailing_blanks = 2;
    config.keywords_score = 2;
    config.keywords_threshold = 0.18f;
    config.keywords_buf = keywords;
    config.keywords_buf_size = sizeof(keywords) - 1;
    spotter_ = SherpaOnnxCreateKeywordSpotter(&config);
}

KeywordSpotter::~KeywordSpotter() {
    if (spotter_) SherpaOnnxDestroyKeywordSpotter(spotter_);
}

std::string KeywordSpotter::recognize(const Recording& recording, bool allowCorrection) const {
    if (!spotter_ || recording.empty() || recording.size() > sampleRate * 5 / 4) return {};
    const std::unique_ptr<const SherpaOnnxOnlineStream, decltype(&SherpaOnnxDestroyOnlineStream)>
        stream(allowCorrection ? SherpaOnnxCreateKeywordStreamWithKeywords(spotter_, correctionKeywords)
                               : SherpaOnnxCreateKeywordStream(spotter_),
               SherpaOnnxDestroyOnlineStream);
    if (!stream) return {};

    // Add quiet frames after the recording for the streaming model to flush the final token.
    std::vector<float> samples(recording.size() + sampleRate / 2, 0);
    std::transform(recording.begin(), recording.end(), samples.begin(),
                   [](auto sample) { return static_cast<float>(sample) / 32768; });
    SherpaOnnxOnlineStreamAcceptWaveform(stream.get(), sampleRate, samples.data(),
                                        static_cast<int>(samples.size()));
    SherpaOnnxOnlineStreamInputFinished(stream.get());
    while (SherpaOnnxIsKeywordStreamReady(spotter_, stream.get())) {
        SherpaOnnxDecodeKeywordStream(spotter_, stream.get());
        const std::unique_ptr<const SherpaOnnxKeywordResult, decltype(&SherpaOnnxDestroyKeywordResult)>
            result(SherpaOnnxGetKeywordResult(spotter_, stream.get()), SherpaOnnxDestroyKeywordResult);
        if (!result || !result->keyword || !result->keyword[0] || result->count < 2) continue;

        const auto begin = result->start_time + result->timestamps[0];
        const auto end = result->start_time + result->timestamps[result->count - 1];
        const auto duration = static_cast<float>(recording.size()) / sampleRate;
        const bool wholePhrase = begin <= 0.25f && duration - end <= 0.40f;
        if (wholePhrase || (!allowCorrection && begin <= 0.30f)) return result->keyword;
    }
    return {};
}

} // namespace vat::desktop
