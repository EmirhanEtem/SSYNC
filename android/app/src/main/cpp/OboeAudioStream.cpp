#include "OboeAudioStream.h"
#include "AudioEngine.h"
#include <oboe/Oboe.h>
#include <android/log.h>
#include <unistd.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>

#define LOG_TAG "AuraMix-Oboe"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO,  LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace auramix {

static constexpr int kMinBuf = 128;

class OboeAudioStream : public oboe::AudioStreamDataCallback,
                        public oboe::AudioStreamErrorCallback {
public:
    explicit OboeAudioStream(AudioEngine& engine) : engine_(engine) {}
    ~OboeAudioStream() override { stop(); }

    bool start();
    void stop();

    oboe::DataCallbackResult onAudioReady(
        oboe::AudioStream* stream, void* audioData, int32_t numFrames) override;

    void onErrorBeforeClose(oboe::AudioStream*, oboe::Result err) override {
        LOGE("Stream error: %s", oboe::convertToText(err));
    }
    void onErrorAfterClose(oboe::AudioStream*, oboe::Result err) override {
        LOGE("Stream closed: %s — restarting", oboe::convertToText(err));
        std::thread([this]() { stop(); usleep(200000); start(); }).detach();
    }

private:
    AudioEngine& engine_;
    std::atomic<bool> running_{false};
    std::shared_ptr<oboe::AudioStream> inputStream_;
    std::shared_ptr<oboe::AudioStream> outputStream_;
    alignas(16) float processBuffer_[kFrameLen] = {};
    std::mutex streamMutex_;
};

bool OboeAudioStream::start() {
    std::lock_guard<std::mutex> lock(streamMutex_);

    // ── Input: PHONE MIC at 48kHz for max AI quality ──────────
    // VoiceRecognition preset forces the built-in phone mic
    // (bypasses BT SCO which degrades quality)
    for (int attempt = 0; attempt < 2; ++attempt) {
        oboe::AudioStreamBuilder b;
        b.setDirection(oboe::Direction::Input)
         ->setPerformanceMode(oboe::PerformanceMode::LowLatency)
         ->setSharingMode(attempt == 0 ? oboe::SharingMode::Exclusive
                                       : oboe::SharingMode::Shared)
         ->setFormat(oboe::AudioFormat::Float)
         ->setChannelCount(oboe::ChannelCount::Mono)
         ->setSampleRate(kSampleRate)   // 48kHz for quality
         ->setInputPreset(oboe::InputPreset::VoiceRecognition)  // Forces phone mic
         ->setFramesPerDataCallback(kMinBuf)
         ->setDataCallback(this)
         ->setErrorCallback(this)
         ->setBufferCapacityInFrames(kMinBuf * 4);

        oboe::Result r = b.openStream(inputStream_);
        if (r == oboe::Result::OK) {
            inputStream_->setBufferSizeInFrames(
                std::max(inputStream_->getFramesPerBurst(), kMinBuf));
            LOGI("Input: rate=%d burst=%d sharing=%s preset=VoiceRecognition",
                 inputStream_->getSampleRate(),
                 inputStream_->getFramesPerBurst(),
                 attempt == 0 ? "Exclusive" : "Shared");
            break;
        }
        LOGE("Input attempt %d failed: %s", attempt, oboe::convertToText(r));
        if (attempt == 1) return false;
    }

    // ── Output: standard media output ─────────────────────────
    for (int attempt = 0; attempt < 2; ++attempt) {
        oboe::AudioStreamBuilder b;
        b.setDirection(oboe::Direction::Output)
         ->setPerformanceMode(oboe::PerformanceMode::LowLatency)
         ->setSharingMode(attempt == 0 ? oboe::SharingMode::Exclusive
                                       : oboe::SharingMode::Shared)
         ->setFormat(oboe::AudioFormat::Float)
         ->setChannelCount(oboe::ChannelCount::Mono)
         ->setSampleRate(kSampleRate)
         ->setUsage(oboe::Usage::Media)
         ->setErrorCallback(this)
         ->setBufferCapacityInFrames(kMinBuf * 4);

        oboe::Result r = b.openStream(outputStream_);
        if (r == oboe::Result::OK) {
            outputStream_->setBufferSizeInFrames(
                std::max(outputStream_->getFramesPerBurst(), kMinBuf));
            LOGI("Output: rate=%d burst=%d sharing=%s",
                 outputStream_->getSampleRate(),
                 outputStream_->getFramesPerBurst(),
                 attempt == 0 ? "Exclusive" : "Shared");
            break;
        }
        LOGE("Output attempt %d failed: %s", attempt, oboe::convertToText(r));
        if (attempt == 1) {
            inputStream_->close(); inputStream_.reset();
            return false;
        }
    }

    outputStream_->requestStart();
    inputStream_->requestStart();
    running_.store(true, std::memory_order_release);
    LOGI("Full-duplex started at %dHz", kSampleRate);
    return true;
}

void OboeAudioStream::stop() {
    std::lock_guard<std::mutex> lock(streamMutex_);
    running_.store(false, std::memory_order_release);
    if (inputStream_)  { inputStream_->requestStop();  inputStream_->close();  inputStream_.reset(); }
    if (outputStream_) { outputStream_->requestStop(); outputStream_->close(); outputStream_.reset(); }
    LOGI("Streams stopped");
}

oboe::DataCallbackResult OboeAudioStream::onAudioReady(
        oboe::AudioStream*, void* audioData, int32_t numFrames) {
    if (!running_.load(std::memory_order_relaxed))
        return oboe::DataCallbackResult::Stop;
    const float* in = static_cast<const float*>(audioData);
    int n = std::min(static_cast<int>(numFrames), kFrameLen);
    engine_.processBlock(in, processBuffer_, n);
    if (outputStream_) {
        auto st = outputStream_->getState();
        if (st == oboe::StreamState::Started || st == oboe::StreamState::Starting)
            outputStream_->write(processBuffer_, n, 0);
    }
    return oboe::DataCallbackResult::Continue;
}

static std::unique_ptr<OboeAudioStream> g_oboe;

void createOboeStream(AudioEngine& engine) {
    if (g_oboe) { g_oboe->stop(); g_oboe.reset(); }
    g_oboe = std::make_unique<OboeAudioStream>(engine);
}
bool startOboeStream() { return g_oboe ? g_oboe->start() : false; }
void stopOboeStream()  { if (g_oboe) g_oboe->stop(); }
void destroyOboeStream() { if (g_oboe) { g_oboe->stop(); g_oboe.reset(); } }

} // namespace auramix
