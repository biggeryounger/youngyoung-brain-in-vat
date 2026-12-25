#import <AVFoundation/AVFoundation.h>

#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <lvgl.h>

#include "audio.hpp"
#include "brain.hpp"
#include "concepts.hpp"
#include "tank.hpp"
#include "response.hpp"
#include "recognition.hpp"
#include "voice.hpp"
#include "save.hpp"
#include "dialogue.hpp"
#include "synth.hpp"
#include "panel.hpp"
#include "diagnostics.hpp"
#include "tank_button.hpp"

#include <array>
#include <cstdio>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr int width = 320;
constexpr int height = 400;  // tank canvas (top 240) plus the diagnostics panel
constexpr unsigned demoSpeed = 4;
constexpr unsigned demoDaySeconds = 384;

unsigned demoHour(std::uint64_t initialAge, std::uint64_t elapsedSeconds) {
    const auto position = (initialAge % demoDaySeconds + elapsedSeconds % demoDaySeconds * demoSpeed)
        % demoDaySeconds;
    if (position < 40) return 7;
    if (position < 232) return 14;
    return 23;
}

struct Display {
    SDL_Renderer* renderer;
    SDL_Texture* texture;
};

uint32_t ticks() { return SDL_GetTicks(); }

// LVGL pointer state fed from SDL events, so the diagnostics panel scrollbar
// and drag-to-scroll work alongside the raw button hit-test below.
struct LvglPointer {
    int x = 0;
    int y = 0;
    bool pressed = false;
} lvglPointer;

void readPointer(lv_indev_t*, lv_indev_data_t* data) {
    data->point.x = lvglPointer.x;
    data->point.y = lvglPointer.y;
    data->state = lvglPointer.pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

void present(const Display& output) {
    SDL_RenderClear(output.renderer);
    SDL_RenderCopy(output.renderer, output.texture, nullptr, nullptr);
    SDL_RenderPresent(output.renderer);
}

void flush(lv_display_t* display, const lv_area_t*, uint8_t* pixels) {
    const auto* output = static_cast<Display*>(lv_display_get_user_data(display));
    SDL_UpdateTexture(output->texture, nullptr, pixels, width * sizeof(uint32_t));
    present(*output);
    lv_display_flush_ready(display);
}

AVAuthorizationStatus microphonePermission() {
    return [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio];
}

int run() {
    using namespace vat::desktop;

    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) {
        std::fprintf(stderr, "%s\n", SDL_GetError());
        return 1;
    }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
    auto* window = SDL_CreateWindow("缸中之脑", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                    width * 2, height * 2, SDL_WINDOW_RESIZABLE);
    auto* renderer = window ? SDL_CreateRenderer(window, -1, 0) : nullptr;
    auto* texture = renderer ? SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888,
                      SDL_TEXTUREACCESS_STREAMING, width, height) : nullptr;
    if (!texture) {
        std::fprintf(stderr, "%s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_SetWindowMinimumSize(window, width, height);
    SDL_RenderSetLogicalSize(renderer, width, height);
    SDL_RenderSetIntegerScale(renderer, SDL_TRUE);
    Display output{renderer, texture};

    lv_init();
    lv_tick_set_cb(ticks);
    auto* display = lv_display_create(width, height);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_XRGB8888);
    lv_display_set_user_data(display, &output);
    lv_display_set_flush_cb(display, flush);
    static std::array<uint32_t, width * height> pixels{};
    lv_display_set_buffers(display, pixels.data(), nullptr, sizeof(pixels), LV_DISPLAY_RENDER_MODE_FULL);
    auto* pointer = lv_indev_create();
    lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(pointer, readPointer);
    lv_indev_set_display(pointer, display);
    Tank tank(lv_screen_active());

    {
        const auto* resourcePath = [[[NSBundle mainBundle] resourcePath] fileSystemRepresentation];
        const std::string resources = resourcePath ? resourcePath : "";
        Recognizer recognizer(resources + "/ggml-base-q5_1.bin", resources + "/kws");
        Voice voice(resources);
        Dialogue dialogue(resources + "/dialogue/llama-completion",
                          resources + "/Qwen3-0.6B-Q4_K_M.gguf");
        Synth synth;
        Panel panel(lv_screen_active(), resources + "/NotoSansSC.ttf");
        const auto diagnosticsPath = defaultDiagnosticsLogPath();
        const auto logTurn = [&](const std::string& heard, const std::string& imagery,
                                 const std::string& outcome, const DialogueTrace* trace) {
            DiagnosticsRecord record;
            record.when = diagnosticsTimestamp();
            record.heard = heard;
            record.imagery = imagery;
            if (trace) {
                record.outcome = trace->outcome;
                record.elapsedMs = std::to_string(trace->elapsedMs);
                record.prompt = trace->prompt;
                record.thinking = trace->thinking;
                record.output = trace->output;
            } else {
                record.outcome = outcome;
            }
            appendDiagnostics(diagnosticsPath, formatDiagnostics(record));
        };
        std::optional<vat::Reply> pendingDialogue;
        std::string pendingHeard;
        std::string pendingSpeech;
        std::vector<DialogueTurn> history;
        std::uint64_t streamedAt = 0;
        const bool assetsReady = recognizer.ready() && voice.ready();
        Audio audio;
        Response response;
        vat::Brain brain(7, {2, 20, demoSpeed});
        const auto savePath = defaultSavePath();
        const SaveLock saveLock(savePath);
        vat::Snapshot saved;
        const auto status = loadSnapshot(savePath, saved);
        const bool canSave = saveLock.acquired() && status != SaveLoad::invalid;
        if (status == SaveLoad::ready) brain.restore(saved);
        const auto sessionStart = SDL_GetTicks64() / 1000;
        const auto sessionAge = brain.save().ageSeconds;
        brain.advance(sessionStart, demoHour(sessionAge, 0));
        std::string saveNotice;
        if (status == SaveLoad::invalid) saveNotice = " · 存档无法读取，已保留原文件";
        else if (!saveLock.acquired()) saveNotice = " · 存档不可写";
        bool titleNeedsUpdate = true;
        const auto saveGame = [&] {
            if (!canSave) return;
            const std::string notice = writeSnapshot(savePath, brain.save()) ? "" : " · 保存失败";
            if (notice != saveNotice) titleNeedsUpdate = true;
            saveNotice = notice;
        };
        std::uint64_t savedAt = 0;
        std::optional<Activity> shown;
        std::uint64_t playbackReply = 0;
        std::string audioError;
        std::uint64_t retryAudioAt = 0;
        bool ready = false;
        bool running = true;
        vat::TankButton button;
        bool pointerDown = false;
        bool permissionRequested = false;
        bool manualCapture = false;
        bool discardRecognition = false;
        std::uint64_t careFeedbackUntil = 0;
        const char* careFeedback = "";
        unsigned shownStage = 99;
        while (running) {
            @autoreleasepool {
                SDL_Event event;
                while (SDL_PollEvent(&event)) {
                    if (event.type == SDL_QUIT) running = false;
                    if (event.type == SDL_MOUSEMOTION) {
                        lvglPointer.x = event.motion.x;
                        lvglPointer.y = event.motion.y;
                        lvglPointer.pressed = (event.motion.state & SDL_BUTTON_LMASK) != 0;
                    }
                    if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT) {
                        // SDL_RenderSetLogicalSize already scales incoming mouse events.
                        const auto x = event.button.x;
                        const auto y = event.button.y;
                        lvglPointer.x = x;
                        lvglPointer.y = y;
                        lvglPointer.pressed = true;
                        pointerDown = x >= 140 && x < 180 && y >= 195 && y < 220;
                        if (pointerDown && recognizer.busy()) discardRecognition = true;
                    }
                    if ((event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT) ||
                        (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_FOCUS_LOST)) {
                        lvglPointer.pressed = false;
                        pointerDown = false;
                    }
                    if (event.type == SDL_AUDIODEVICEADDED) retryAudioAt = 0;
                    if (event.type == SDL_AUDIODEVICEREMOVED &&
                        audio.usesDevice(event.adevice.which)) {
                        audio.close();
                        response.cancel();
                        manualCapture = false;
                        ready = false;
                        retryAudioAt = 0;
                    }
                    if (event.type == SDL_WINDOWEVENT &&
                        (event.window.event == SDL_WINDOWEVENT_EXPOSED ||
                         event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED)) {
                        present(output);
                    }
                }
                if (!running) break;
                const auto permission = microphonePermission();
                const auto now = SDL_GetTicks64();
                const auto seconds = now / 1000;
                brain.advance(seconds, demoHour(sessionAge, seconds - sessionStart));
                if (permission != AVAuthorizationStatusAuthorized && ready) {
                    audio.close();
                    response.cancel();
                    ready = false;
                    retryAudioAt = 0;
                }
                if (assetsReady && permission == AVAuthorizationStatusAuthorized &&
                    !ready && now >= retryAudioAt) {
                    ready = audio.open();
                    retryAudioAt = now + 2000;
                    if (!ready && audioError != SDL_GetError()) {
                        audioError = SDL_GetError();
                        std::fprintf(stderr, "Could not open audio: %s\n", audioError.c_str());
                    }
                }

                tank.pressButton(pointerDown);
                const auto gesture = button.update(pointerDown, now);
                if (gesture == vat::ButtonEvent::feed || gesture == vat::ButtonEvent::wake) {
                    const bool feed = gesture == vat::ButtonEvent::feed;
                    brain.care(feed ? vat::Care::feed : vat::Care::wake);
                    careFeedback = feed ? " · 已投喂" : " · 已唤醒";
                    panel.note(feed ? "已投喂" : "已唤醒");
                    careFeedbackUntil = now + 2400;
                    titleNeedsUpdate = true;
                    saveGame();
                }
                if (gesture == vat::ButtonEvent::holdStart &&
                    permission == AVAuthorizationStatusNotDetermined && !permissionRequested) {
                    permissionRequested = true;
                    [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio completionHandler:^(BOOL) {}];
                }
                if (gesture == vat::ButtonEvent::holdStart && ready) {
                    response.cancel();
                    playbackReply = 0;
                    pendingDialogue.reset();
                    pendingHeard.clear();
                    pendingSpeech.clear();
                    synth.cancel();
                    audio.interrupt();
                    audio.beginHold();
                    manualCapture = true;
                }
                if (careFeedbackUntil && now >= careFeedbackUntil) {
                    careFeedbackUntil = 0;
                    titleNeedsUpdate = true;
                }
                auto activity = permission == AVAuthorizationStatusNotDetermined
                    ? (permissionRequested ? Activity::requestPermission : Activity::waiting)
                    : Activity::permission;
                if (ready) {
                    if (response.phase(now) == ResponsePhase::speaking && !audio.playing()) {
                        response.finishPlayback(now);
                        playbackReply = 0;
                    }
                    if (auto generated = dialogue.poll()) {
                        if (pendingDialogue) {
                            if (generated->trace) {
                                panel.turn(*generated->trace);
                                logTurn(pendingHeard, generated->trace->imagery, "", &*generated->trace);
                            }
                            if (generated->answer && synth.begin(*generated->answer)) {
                                pendingSpeech = *generated->answer;
                            } else {
                                if (generated->answer) {
                                    panel.note("无法合成语音，含混回应");
                                }
                                auto clip = voice.utterance(*pendingDialogue);
                                if (response.begin(std::move(clip), now)) playbackReply = pendingDialogue->id;
                                pendingDialogue.reset();
                            }
                        }
                    } else if (pendingDialogue && now - streamedAt >= 100) {
                        panel.streaming(dialogue.stream());
                        streamedAt = now;
                    }
                    if (pendingDialogue && !pendingSpeech.empty() && !synth.busy()) {
                        auto clip = synth.poll();
                        if (clip.empty()) {
                            panel.note("无法合成语音，含混回应");
                            clip = voice.utterance(*pendingDialogue);
                        } else {
                            clip = mechanical(clip);
                        }
                        if (response.begin(std::move(clip), now)) playbackReply = pendingDialogue->id;
                        if (history.size() >= 6) history.erase(history.begin());
                        history.push_back({pendingHeard, pendingSpeech});
                        pendingSpeech.clear();
                        pendingDialogue.reset();
                    }
                    auto spoken = recognizer.poll();
                    if (spoken && std::exchange(discardRecognition, false)) {
                        panel.note("收音已打断");
                        spoken.reset();
                    }
                    if (spoken) {
                        audio.discardInput();
                        const auto& text = spoken->text;
                        panel.heard(text.empty() ? "（没有听清）" : text);
                        const bool asksReplay = text.rfind("复述", 0) == 0 || text.rfind("请复述", 0) == 0;
                        bool care = false;
                        vat::Reply reply{vat::ReplyKind::murmur};
                        if (text == "投喂" || text == "醒醒") {
                            care = true;
                            brain.care(text == "投喂" ? vat::Care::feed : vat::Care::wake);
                        } else if (!text.empty()) {
                            const auto kind = asksReplay ? vat::InputKind::requestedReplay
                                                         : vat::InputKind::speech;
                            reply = brain.hear({text, 1, kind, spoken->capturedAt});
                        }
                        const auto imagery = reply.path
                            ? std::string(conceptName(static_cast<unsigned>(reply.path->start))) + " → " +
                              std::string(conceptName(static_cast<unsigned>(reply.path->end)))
                            : std::string("（没有新联想）");
                        if (reply.path) panel.imagery(imagery);
                        saveGame();
                        savedAt = seconds;
                        if (care) {
                            panel.note("语音照料：" + text);
                            logTurn(text, imagery, "语音照料", nullptr);
                        } else if (reply.kind == vat::ReplyKind::replay) {
                            // Only the explicit "复述…" command replays the raw voice.
                            panel.note("复述原声");
                            logTurn(text, imagery, "复述原声", nullptr);
                            auto samples = std::move(spoken->recording);
                            const auto voiced = mechanical(samples);
                            if (response.begin(std::move(voiced), now)) playbackReply = reply.id;
                        } else if (!text.empty()) {
                            // Every other utterance goes straight to the model.
                            DialogueInput input;
                            input.memory = brain.save();
                            input.stage = brain.cognitiveStage();
                            input.heard = text;
                            input.imagery = imagery;
                            input.history = history;
                            if (dialogue.begin(std::move(input))) {
                                pendingDialogue = reply;
                                pendingHeard = text;
                                streamedAt = 0;
                            } else {
                                panel.note("本地模型无法启动，含混回应");
                                logTurn(text, imagery, "模型无法启动，已回落", nullptr);
                                const auto clip = voice.utterance(reply);
                                if (response.begin(std::move(clip), now)) playbackReply = reply.id;
                            }
                        } else {
                            panel.note("没有听清，含混回应");
                            logTurn(text, imagery, "没有听清，含混回应", nullptr);
                            const auto clip = voice.utterance(reply);
                            if (response.begin(std::move(clip), now)) playbackReply = reply.id;
                        }
                    }
                    if (manualCapture) {
                        const bool released = gesture == vat::ButtonEvent::holdEnd;
                        auto recording = audio.hold(released);
                        if (released || !recording.empty()) manualCapture = false;
                        if (!recording.empty() && !recognizer.busy()) {
                            recognizer.submit(std::move(recording));
                        }
                    } else {
                        audio.discardInput();
                    }
                    auto playback = response.takePlayback(now);
                    if (!playback.empty() && !audio.play(playback)) {
                        std::fprintf(stderr, "Playback failed: %s\n", SDL_GetError());
                        audio.close();
                        response.cancel();
                        manualCapture = false;
                        ready = false;
                    }
                    switch (response.phase(now)) {
                        case ResponsePhase::noticed: activity = Activity::noticed; break;
                        case ResponsePhase::hesitating: activity = Activity::hesitating; break;
                        case ResponsePhase::speaking: activity = Activity::responding; break;
                        case ResponsePhase::settling: activity = Activity::settling; break;
                        case ResponsePhase::idle:
                            activity = recognizer.busy() || pendingDialogue || !pendingSpeech.empty()
                                ? Activity::understanding :
                                       manualCapture || audio.recording() ? Activity::listening :
                                       Activity::waiting;
                            break;
                    }
                    if (!ready) activity = Activity::unavailable;
                } else if (!assetsReady) {
                    activity = Activity::missingResources;
                } else if (permission == AVAuthorizationStatusAuthorized) {
                    activity = Activity::unavailable;
                }
                if (seconds - savedAt >= 10) {
                    saveGame();
                    savedAt = seconds;
                }
                if (activity != shown) tank.show(activity);
                const auto stage = brain.cognitiveStage();
                if (stage != shownStage) titleNeedsUpdate = true;
                if (activity != shown || titleNeedsUpdate) {
                    shownStage = stage;
                    shown = activity;
                    titleNeedsUpdate = false;
                    const auto stageName = stage < 2 ? " · 学习复述" : stage < 3 ? " · 形成联想" : " · 简短回答";
                    const auto title = std::string(windowTitle(activity)) + stageName +
                        (careFeedbackUntil ? careFeedback : "") + saveNotice;
                    SDL_SetWindowTitle(window, title.c_str());
                }
                const auto state = brain.save();
                tank.vitals(state.mood, state.vitality, state.growth);
                tank.daylight(brain.phase(), brain.physicalStage());
                tank.animate(now);
                lv_timer_handler();
                SDL_Delay(10);
            }
        }
        saveGame();
    }
    lv_deinit();
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}

} // namespace

int main() {
    @autoreleasepool {
        return run();
    }
}
