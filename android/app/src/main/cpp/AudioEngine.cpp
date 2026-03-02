#include "AudioEngine.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <sstream>
#include <android/log.h>

#define LOG_TAG  "AuraMix-Engine"
#define LOG_AI   "AuraMixAI"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO,  LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN,  LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)
#define LOG_DBG(...) __android_log_print(ANDROID_LOG_INFO, LOG_AI, __VA_ARGS__)

#ifdef AURAMIX_TFLITE
#include "tensorflow/lite/c/c_api.h"
#include "tensorflow/lite/c/common.h"
#endif

namespace auramix {

// ═══════════════════════════════════════════════════════════════════
//  Lifecycle
// ═══════════════════════════════════════════════════════════════════

AudioEngine::AudioEngine() {
    for (int i = 0; i < kNumStems; ++i)
        gains_[i].store(kDefaultGain, std::memory_order_relaxed);
}

AudioEngine::~AudioEngine() { shutdown(); }

bool AudioEngine::init(const std::string& modelPath) {
#ifdef AURAMIX_TFLITE
    LOGI("Loading model: %s", modelPath.c_str());
    model_ = TfLiteModelCreateFromFile(modelPath.c_str());
    if (!model_) { LOGE("TfLiteModelCreateFromFile failed"); return false; }
    if (!createInterpreter()) return false;
    if (!validateTensorShapes()) return false;
    ready_.store(true, std::memory_order_release);
    LOGI("Engine ready (TFLite)");
    return true;
#else
    LOGW("No TFLite — spectral heuristic mode (preamp=%.1fx)", kInputPreAmp);
    ready_.store(true, std::memory_order_release);
    return true;
#endif
}

bool AudioEngine::initFromBuffer(const void* data, size_t size) {
#ifdef AURAMIX_TFLITE
    modelData_.assign(static_cast<const uint8_t*>(data),
                      static_cast<const uint8_t*>(data) + size);
    model_ = TfLiteModelCreate(modelData_.data(), modelData_.size());
    if (!model_) { LOGE("Buffer model failed"); modelData_.clear(); return false; }
    if (!createInterpreter()) return false;
    if (!validateTensorShapes()) return false;
    ready_.store(true, std::memory_order_release);
    return true;
#else
    ready_.store(true, std::memory_order_release);
    return true;
#endif
}

bool AudioEngine::createInterpreter() {
#ifdef AURAMIX_TFLITE
    options_ = TfLiteInterpreterOptionsCreate();
    TfLiteInterpreterOptionsSetNumThreads(options_, 1);
    interpreter_ = TfLiteInterpreterCreate(model_, options_);
    if (!interpreter_) { LOGE("InterpreterCreate failed"); shutdown(); return false; }
    if (TfLiteInterpreterAllocateTensors(interpreter_) != kTfLiteOk) {
        LOGE("AllocateTensors failed"); shutdown(); return false;
    }
    return true;
#else
    return true;
#endif
}

bool AudioEngine::validateTensorShapes() {
#ifdef AURAMIX_TFLITE
    const TfLiteTensor* in = TfLiteInterpreterGetInputTensor(interpreter_, 0);
    if (TfLiteTensorNumDims(in) != 2 || TfLiteTensorDim(in, 1) != kFrameLen) {
        LOGE("Input shape bad"); shutdown(); return false;
    }
    const TfLiteTensor* out = TfLiteInterpreterGetOutputTensor(interpreter_, 0);
    if (TfLiteTensorNumDims(out) != 3 || TfLiteTensorDim(out, 1) != kNumStems
        || TfLiteTensorDim(out, 2) != kFrameLen) {
        LOGE("Output shape bad"); shutdown(); return false;
    }
    return true;
#else
    return true;
#endif
}

void AudioEngine::shutdown() {
    ready_.store(false, std::memory_order_release);
#ifdef AURAMIX_TFLITE
    if (interpreter_) { TfLiteInterpreterDelete(interpreter_); interpreter_ = nullptr; }
    if (options_)     { TfLiteInterpreterOptionsDelete(options_); options_ = nullptr; }
    if (model_)       { TfLiteModelDelete(model_); model_ = nullptr; }
    modelData_.clear();
#endif
    {
        std::lock_guard<std::mutex> lock(discoveryMutex_);
        discoveries_.clear();
        votingWindow_.clear();
        nextDiscoveryId_ = 0;
    }
    LOGI("Engine shut down");
}

// ═══════════════════════════════════════════════════════════════════
//  Gain
// ═══════════════════════════════════════════════════════════════════

void AudioEngine::setGain(int stem, float gain) noexcept {
    if (stem >= 0 && stem < kNumStems)
        gains_[stem].store(std::fmax(0.0f, std::fmin(gain, kMaxGain)), std::memory_order_relaxed);
}

float AudioEngine::getGain(int stem) const noexcept {
    return (stem >= 0 && stem < kNumStems)
        ? gains_[stem].load(std::memory_order_relaxed) : 0.0f;
}

// ═══════════════════════════════════════════════════════════════════
//  Discovery API (mutex-guarded)
// ═══════════════════════════════════════════════════════════════════

std::string AudioEngine::getDiscoveriesJson() {
    std::lock_guard<std::mutex> lock(discoveryMutex_);
    std::ostringstream ss;
    ss << "[";
    bool first = true;
    for (auto& [key, d] : discoveries_) {
        if (!first) ss << ",";
        first = false;
        ss << "{\"id\":" << d.id
           << ",\"label\":\"" << d.label << "\""
           << ",\"category\":\"" << d.category << "\""
           << ",\"stemIndex\":" << d.stemIndex
           << ",\"confidence\":" << d.confidence
           << ",\"energyDb\":" << d.energyDb
           << ",\"gain\":" << d.gain
           << ",\"active\":" << (d.active ? "true" : "false")
           << ",\"ageSec\":" << static_cast<float>(nowMs() - d.firstSeenMs) / 1000.0f
           << "}";
    }
    ss << "]";
    return ss.str();
}

void AudioEngine::setDiscoveryGain(int id, float gain) {
    std::lock_guard<std::mutex> lock(discoveryMutex_);
    gain = std::fmax(0.0f, std::fmin(gain, kMaxGain));
    for (auto& [key, d] : discoveries_) {
        if (d.id == id) {
            d.gain = gain;
            if (d.stemIndex >= 0 && d.stemIndex < kNumStems)
                gains_[d.stemIndex].store(gain, std::memory_order_relaxed);
            break;
        }
    }
}

int AudioEngine::getDiscoveryCount() {
    std::lock_guard<std::mutex> lock(discoveryMutex_);
    return static_cast<int>(discoveries_.size());
}

// ═══════════════════════════════════════════════════════════════════
//  Spectral Features (audio thread, zero-alloc)
// ═══════════════════════════════════════════════════════════════════

void AudioEngine::computeSpectralFeatures(int numFrames) noexcept {
    if (numFrames < 2) return;
    const float* buf = inputBuffer_;  // Already pre-amped!

    // ZCR
    int crossings = 0;
    for (int i = 1; i < numFrames; ++i)
        if ((buf[i] >= 0.0f) != (buf[i-1] >= 0.0f)) ++crossings;
    lastZcr_ = static_cast<float>(crossings) / static_cast<float>(numFrames - 1);

    // Spectral centroid proxy
    float sumW = 0.0f, sumE = 0.0f;
    for (int i = 0; i < numFrames; ++i) {
        float a = std::fabs(buf[i]);
        sumW += static_cast<float>(i) * a;
        sumE += a;
    }
    lastCentroid_ = (sumE > 1e-8f) ? sumW / (sumE * static_cast<float>(numFrames)) : 0.5f;

    // High-frequency energy ratio (top 25%)
    float hiE = 0.0f, totE = 0.0f;
    int hi0 = numFrames * 3 / 4;
    for (int i = 0; i < numFrames; ++i) {
        float e = buf[i] * buf[i];
        totE += e;
        if (i >= hi0) hiE += e;
    }
    lastHighFreqRatio_ = (totE > 1e-10f) ? hiE / totE : 0.25f;
}

// ═══════════════════════════════════════════════════════════════════
//  Heuristic Classifier → Voting Window
// ═══════════════════════════════════════════════════════════════════

int AudioEngine::categoryToStem(const std::string& cat) {
    if (cat == "voice")  return STEM_VOICE;
    if (cat == "music")  return STEM_KEYBOARD;
    if (cat == "urban")  return STEM_TRAFFIC;
    if (cat == "nature") return STEM_BIRDS;
    return STEM_VOICE;
}

void AudioEngine::runClassification(int /*numFrames*/) noexcept {
    float inputDb = inputLevelDb_.load(std::memory_order_relaxed);

    // Build this frame's detection set
    std::set<std::string> frameLabels;

    // Structure for raw detections with confidence
    struct Det { const char* label; const char* cat; float conf; };
    Det dets[10]; int nd = 0;

    // ── Only classify if ABOVE -60dB (very quiet floor) ───────
    if (inputDb > -60.0f) {

        // Speech / Voice — most common
        if (lastZcr_ > 0.10f && inputDb > -45.0f) {
            float c = std::fmin(1.0f, (lastZcr_ - 0.05f) * 2.5f);
            if (inputDb > -25.0f && lastZcr_ > 0.20f)
                dets[nd++] = {"Speech", "voice", c * 0.90f};
            else if (lastZcr_ > 0.15f)
                dets[nd++] = {"Voice", "voice", c * 0.70f};
            else
                dets[nd++] = {"Talking", "voice", c * 0.50f};
        }

        // Whispering
        if (lastZcr_ > 0.25f && inputDb > -55.0f && inputDb < -30.0f
            && lastHighFreqRatio_ > 0.28f)
            dets[nd++] = {"Whispering", "voice", 0.50f};

        // Music / Tonal
        if (lastZcr_ < 0.12f && inputDb > -40.0f
            && lastCentroid_ > 0.25f && lastCentroid_ < 0.75f) {
            float c = std::fmin(1.0f, (0.15f - lastZcr_) * 8.0f);
            if (lastHighFreqRatio_ < 0.22f)
                dets[nd++] = {"Music", "music", c * 0.80f};
            else
                dets[nd++] = {"Keyboard", "music", c * 0.60f};
        }

        // Singing
        if (lastZcr_ > 0.06f && lastZcr_ < 0.20f && inputDb > -35.0f
            && lastCentroid_ > 0.30f && lastCentroid_ < 0.70f)
            dets[nd++] = {"Singing", "music", 0.55f};

        // Traffic
        if (lastZcr_ < 0.12f && inputDb > -35.0f && lastHighFreqRatio_ > 0.18f
            && lastHighFreqRatio_ < 0.38f && lastCentroid_ < 0.50f)
            dets[nd++] = {"Traffic", "urban",
                std::fmin(1.0f, (inputDb + 35.0f) / 25.0f) * 0.75f};

        // Engine Rumble
        if (lastZcr_ < 0.07f && inputDb > -30.0f
            && lastCentroid_ < 0.35f && lastHighFreqRatio_ < 0.18f)
            dets[nd++] = {"Engine Rumble", "urban", 0.60f};

        // Bird Song
        if (lastHighFreqRatio_ > 0.32f && lastCentroid_ > 0.50f && inputDb > -45.0f) {
            float c = std::fmin(1.0f, (lastHighFreqRatio_ - 0.28f) * 3.5f);
            if (lastZcr_ > 0.18f)
                dets[nd++] = {"Bird Song", "nature", c * 0.70f};
        }

        // Wind
        if (nd < 10 && lastZcr_ < 0.09f && inputDb > -50.0f && inputDb < -20.0f
            && lastHighFreqRatio_ > 0.20f && lastCentroid_ > 0.35f)
            dets[nd++] = {"Wind", "nature", 0.50f};

        // Noise / Ambient (catch-all for loud unclear sounds)
        if (nd == 0 && inputDb > -30.0f)
            dets[nd++] = {"Ambient Noise", "urban", 0.40f};
    }

    // Filter by confidence threshold
    for (int i = 0; i < nd; ++i) {
        if (dets[i].conf >= kConfidenceThreshold)
            frameLabels.insert(dets[i].label);
    }

    // ── DEBUG LOGGING — Top 3 detections every ~1 second (~12 classify calls) ──
    logCounter_++;
    if (logCounter_ >= 12) {
        logCounter_ = 0;
        // Sort by confidence (simple selection of top 3)
        if (nd > 0) {
            // Sort dets by conf desc (simple bubble for <=10 items)
            for (int i = 0; i < nd - 1; ++i)
                for (int j = i + 1; j < nd; ++j)
                    if (dets[j].conf > dets[i].conf) std::swap(dets[i], dets[j]);

            char logBuf[256];
            int pos = 0;
            int top = std::min(nd, 3);
            for (int i = 0; i < top; ++i) {
                pos += snprintf(logBuf + pos, sizeof(logBuf) - pos,
                    "%s%s: %.2f", (i > 0 ? ", " : ""), dets[i].label, dets[i].conf);
            }
            LOG_DBG("Detected [%s] | inputDb=%.1f zcr=%.3f cent=%.3f hfr=%.3f | discoveries=%zu",
                    logBuf, inputDb, lastZcr_, lastCentroid_, lastHighFreqRatio_,
                    frameLabels.size());
        } else {
            LOG_DBG("No detections | inputDb=%.1f zcr=%.3f cent=%.3f hfr=%.3f (below threshold?)",
                    inputDb, lastZcr_, lastCentroid_, lastHighFreqRatio_);
        }
    }

    // Push frame into voting window
    {
        std::lock_guard<std::mutex> lock(discoveryMutex_);
        votingWindow_.push_back(std::move(frameLabels));
        while (static_cast<int>(votingWindow_.size()) > kVotingWindowSize)
            votingWindow_.pop_front();
        applyVotingConsensus();
    }
}

// ═══════════════════════════════════════════════════════════════════
//  Consensus Voting
// ═══════════════════════════════════════════════════════════════════

void AudioEngine::applyVotingConsensus() noexcept {
    int windowSize = static_cast<int>(votingWindow_.size());
    if (windowSize == 0) return;

    int64_t now = nowMs();
    float inputDb = inputLevelDb_.load(std::memory_order_relaxed);
    int minVotes = std::max(1, static_cast<int>(std::ceil(windowSize * kConsensusThreshold)));

    // Count votes
    std::map<std::string, int> votes;
    for (auto& frame : votingWindow_)
        for (auto& label : frame)
            votes[label]++;

    // Consensus labels
    std::set<std::string> consensus;
    for (auto& [label, count] : votes)
        if (count >= minVotes) consensus.insert(label);

    // Mark all inactive first
    for (auto& [key, d] : discoveries_)
        d.active = false;

    // Upsert
    for (auto& label : consensus) {
        const char* cat = "voice";
        if (label == "Music" || label == "Keyboard" || label == "Singing") cat = "music";
        else if (label == "Traffic" || label == "Engine Rumble"
                 || label == "Impact" || label == "Ambient Noise") cat = "urban";
        else if (label == "Bird Song" || label == "Chirping" || label == "Wind") cat = "nature";

        auto it = discoveries_.find(label);
        if (it != discoveries_.end()) {
            it->second.energyDb = inputDb;
            it->second.lastSeenMs = now;
            it->second.active = true;
            it->second.confidence = static_cast<float>(votes[label]) / static_cast<float>(windowSize);
        } else {
            DiscoveryInfo d;
            d.id = nextDiscoveryId_++;
            d.label = label;
            d.category = cat;
            d.stemIndex = categoryToStem(d.category);
            d.confidence = static_cast<float>(votes[label]) / static_cast<float>(windowSize);
            d.energyDb = inputDb;
            d.gain = kDefaultGain;
            d.firstSeenMs = now;
            d.lastSeenMs = now;
            d.active = true;
            discoveries_[label] = d;
            LOG_DBG("NEW DISCOVERY: [%s] category=%s confidence=%.0f%% votes=%d/%d",
                    label.c_str(), cat, d.confidence * 100, votes[label], windowSize);
        }
    }
    pruneExpiredDiscoveries();
}

void AudioEngine::pruneExpiredDiscoveries() noexcept {
    int64_t now = nowMs();
    auto it = discoveries_.begin();
    while (it != discoveries_.end()) {
        if (!it->second.active && (now - it->second.lastSeenMs) > kCooldownMs) {
            LOG_DBG("Pruned: [%s] after %lldms inactive",
                    it->first.c_str(), (long long)(now - it->second.lastSeenMs));
            it = discoveries_.erase(it);
        } else {
            ++it;
        }
    }
}

int64_t AudioEngine::nowMs() const noexcept {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

// ═══════════════════════════════════════════════════════════════════
//  Stem energy (audio thread)
// ═══════════════════════════════════════════════════════════════════

void AudioEngine::computeStemEnergy(int numFrames) noexcept {
    if (numFrames <= 0) return;
    float invN = 1.0f / static_cast<float>(numFrames);
    {
        float sq = 0.0f;
        for (int i = 0; i < numFrames; ++i) sq += inputBuffer_[i] * inputBuffer_[i];
        float rms = std::sqrt(sq * invN);
        float db = (rms > 1e-10f) ? 20.0f * std::log10(rms) : kFloorDb;
        float prev = inputLevelDb_.load(std::memory_order_relaxed);
        inputLevelDb_.store(0.3f * db + 0.7f * prev, std::memory_order_relaxed);
    }
    for (int s = 0; s < kNumStems; ++s) {
        float sq = 0.0f;
        for (int i = 0; i < numFrames; ++i) sq += stemBuffers_[s][i] * stemBuffers_[s][i];
        float rms = std::sqrt(sq * invN);
        stemEnergyDb_[s] = (rms > 1e-10f) ? 20.0f * std::log10(rms) : kFloorDb;
    }
}

// ═══════════════════════════════════════════════════════════════════
//  processBlock — REAL-TIME AUDIO CALLBACK
// ═══════════════════════════════════════════════════════════════════

void AudioEngine::processBlock(const float* input, float* output, int numFrames) noexcept {
    if (!input || !output || numFrames <= 0) return;
    if (!ready_.load(std::memory_order_acquire)) {
        std::memcpy(output, input, static_cast<size_t>(numFrames) * sizeof(float));
        return;
    }
    int n = std::min(numFrames, kFrameLen);

    // ════════════════════════════════════════════════════════════
    //  5x DIGITAL PRE-AMP — boost input for better detection
    // ════════════════════════════════════════════════════════════
    for (int i = 0; i < n; ++i)
        inputBuffer_[i] = input[i] * kInputPreAmp;
    if (n < kFrameLen)
        std::memset(inputBuffer_ + n, 0, (kFrameLen - n) * sizeof(float));

    runInference();
    computeStemEnergy(n);
    computeSpectralFeatures(n);

    if (++classifyCounter_ >= kClassifyEveryN) {
        classifyCounter_ = 0;
        runClassification(n);
    }

    mixStems(output, n);
    if (numFrames > n) std::memset(output + n, 0, (numFrames - n) * sizeof(float));
}

void AudioEngine::runInference() noexcept {
#ifdef AURAMIX_TFLITE
    if (!interpreter_) return;
    auto t0 = std::chrono::high_resolution_clock::now();
    TfLiteTensor* inT = TfLiteInterpreterGetInputTensor(interpreter_, 0);
    TfLiteTensorCopyFromBuffer(inT, inputBuffer_, kFrameLen * sizeof(float));
    TfLiteStatus st = TfLiteInterpreterInvoke(interpreter_);
    auto t1 = std::chrono::high_resolution_clock::now();
    lastInferenceUs_.store(std::chrono::duration<float, std::micro>(t1 - t0).count(),
                           std::memory_order_relaxed);
    if (st != kTfLiteOk) {
        for (int s = 0; s < kNumStems; ++s) std::memset(stemBuffers_[s], 0, kFrameLen * sizeof(float));
        return;
    }
    const TfLiteTensor* outT = TfLiteInterpreterGetOutputTensor(interpreter_, 0);
    const float* od = static_cast<const float*>(TfLiteTensorData(outT));
    for (int s = 0; s < kNumStems; ++s)
        std::memcpy(stemBuffers_[s], od + s * kFrameLen, kFrameLen * sizeof(float));
#else
    std::memcpy(stemBuffers_[STEM_VOICE], inputBuffer_, kFrameLen * sizeof(float));
    std::memset(stemBuffers_[STEM_KEYBOARD], 0, kFrameLen * sizeof(float));
    std::memset(stemBuffers_[STEM_TRAFFIC],  0, kFrameLen * sizeof(float));
    std::memset(stemBuffers_[STEM_BIRDS],    0, kFrameLen * sizeof(float));
#endif
}

void AudioEngine::mixStems(float* output, int numFrames) noexcept {
    float g[kNumStems];
    for (int s = 0; s < kNumStems; ++s)
        g[s] = gains_[s].load(std::memory_order_relaxed);
    for (int i = 0; i < numFrames; ++i) {
        float s = stemBuffers_[0][i] * g[0] + stemBuffers_[1][i] * g[1]
                + stemBuffers_[2][i] * g[2] + stemBuffers_[3][i] * g[3];
        output[i] = std::tanh(s);
    }
}

} // namespace auramix
