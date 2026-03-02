#pragma once
#ifndef AURAMIX_AUDIO_ENGINE_H
#define AURAMIX_AUDIO_ENGINE_H

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>
#include <map>
#include <deque>
#include <set>

typedef struct TfLiteModel TfLiteModel;
typedef struct TfLiteInterpreter TfLiteInterpreter;
typedef struct TfLiteInterpreterOptions TfLiteInterpreterOptions;

namespace auramix {

static constexpr int   kFrameLen    = 512;
static constexpr int   kNumStems    = 4;
static constexpr int   kSampleRate  = 48000;   // Phone mic quality
static constexpr float kDefaultGain = 1.0f;
static constexpr float kMaxGain     = 4.0f;
static constexpr float kFloorDb     = -96.0f;

// Classification runs every N processBlock calls (~64ms at 128-frame callback)
static constexpr int    kClassifyEveryN     = 8;
// Voting window: N recent classification frames (~300ms)
static constexpr int    kVotingWindowSize   = 4;
// Consensus: label must appear in >50% of voting frames
static constexpr float  kConsensusThreshold = 0.50f;
// Minimum confidence for a single detection
static constexpr float  kConfidenceThreshold = 0.35f;
// Cooldown before removing a slider (ms)
static constexpr int64_t kCooldownMs        = 8000;
// Digital input pre-amp gain
static constexpr float  kInputPreAmp        = 5.0f;

// ── Discovery info ───────────────────────────────────────────
struct DiscoveryInfo {
    int         id;
    std::string label;          // Unique key
    std::string category;       // voice/music/urban/nature
    int         stemIndex;
    float       confidence;
    float       energyDb;
    float       gain;
    int64_t     firstSeenMs;
    int64_t     lastSeenMs;
    bool        active;         // Currently detected via consensus
};

enum StemIndex : int {
    STEM_VOICE = 0, STEM_KEYBOARD = 1, STEM_TRAFFIC = 2, STEM_BIRDS = 3,
};

class AudioEngine {
public:
    AudioEngine();
    ~AudioEngine();
    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    bool init(const std::string& modelPath);
    bool initFromBuffer(const void* data, size_t size);
    void shutdown();
    bool isReady() const noexcept { return ready_.load(std::memory_order_acquire); }

    void processBlock(const float* input, float* output, int numFrames) noexcept;

    // Discovery API (mutex-guarded)
    std::string getDiscoveriesJson();
    void setDiscoveryGain(int id, float gain);
    int  getDiscoveryCount();

    // Legacy stem gain
    void  setGain(int stem, float gain) noexcept;
    float getGain(int stem) const noexcept;

    float getLastInferenceTimeUs() const noexcept {
        return lastInferenceUs_.load(std::memory_order_relaxed);
    }
    float getInputLevelDb() const noexcept {
        return inputLevelDb_.load(std::memory_order_relaxed);
    }

private:
    TfLiteModel*              model_       = nullptr;
    TfLiteInterpreterOptions* options_     = nullptr;
    TfLiteInterpreter*        interpreter_ = nullptr;
    std::vector<uint8_t>      modelData_;

    alignas(16) float inputBuffer_[kFrameLen]            = {};
    alignas(16) float stemBuffers_[kNumStems][kFrameLen] = {};

    std::atomic<float> gains_[kNumStems];
    std::atomic<bool>  ready_{false};
    std::atomic<float> lastInferenceUs_{0.0f};
    std::atomic<float> inputLevelDb_{kFloorDb};

    // Discovery state
    std::mutex                           discoveryMutex_;
    std::map<std::string, DiscoveryInfo> discoveries_;
    int                                  nextDiscoveryId_{0};
    int                                  classifyCounter_{0};
    int                                  logCounter_{0};

    // Voting window: each entry is a set of labels detected in that frame
    std::deque<std::set<std::string>>    votingWindow_;

    // Spectral features
    float lastZcr_{0};
    float lastCentroid_{0};
    float lastHighFreqRatio_{0};
    float stemEnergyDb_[kNumStems] = {};

    bool createInterpreter();
    bool validateTensorShapes();
    void runInference() noexcept;
    void mixStems(float* output, int numFrames) noexcept;
    void computeStemEnergy(int numFrames) noexcept;
    void computeSpectralFeatures(int numFrames) noexcept;
    void runClassification(int numFrames) noexcept;
    void applyVotingConsensus() noexcept;
    void pruneExpiredDiscoveries() noexcept;
    int64_t nowMs() const noexcept;
    static int categoryToStem(const std::string& cat);
};

} // namespace auramix
#endif
