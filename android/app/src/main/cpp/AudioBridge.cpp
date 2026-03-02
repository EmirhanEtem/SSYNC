#include <jni.h>
#include <string>
#include <android/log.h>
#include <android/asset_manager.h>
#include <android/asset_manager_jni.h>
#include "AudioEngine.h"
#include "OboeAudioStream.h"

#define LOG_TAG "AuraMix-JNI"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO,  LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

static auramix::AudioEngine g_engine;
static bool g_initialised = false;

extern "C" {

JNIEXPORT jboolean JNICALL
Java_com_auramixapp_AudioModule_nativeInit(JNIEnv* env, jobject, jstring modelPath) {
    if (g_initialised) {
        auramix::stopOboeStream();
        auramix::destroyOboeStream();
        g_engine.shutdown();
        g_initialised = false;
    }
    const char* p = env->GetStringUTFChars(modelPath, nullptr);
    std::string path(p);
    env->ReleaseStringUTFChars(modelPath, p);
    if (!g_engine.init(path)) { LOGE("nativeInit FAILED"); return JNI_FALSE; }
    auramix::createOboeStream(g_engine);
    g_initialised = true;
    LOGI("nativeInit success");
    return JNI_TRUE;
}

JNIEXPORT jboolean JNICALL
Java_com_auramixapp_AudioModule_nativeStart(JNIEnv*, jobject) {
    if (!g_initialised) { LOGE("nativeStart: not initialised"); return JNI_FALSE; }
    return auramix::startOboeStream() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_auramixapp_AudioModule_nativeStop(JNIEnv*, jobject) {
    auramix::stopOboeStream();
}

JNIEXPORT void JNICALL
Java_com_auramixapp_AudioModule_nativeSetGain(JNIEnv*, jobject, jint stem, jfloat gain) {
    g_engine.setGain(static_cast<int>(stem), static_cast<float>(gain));
}

JNIEXPORT jfloat JNICALL
Java_com_auramixapp_AudioModule_nativeGetGain(JNIEnv*, jobject, jint stem) {
    return static_cast<jfloat>(g_engine.getGain(static_cast<int>(stem)));
}

JNIEXPORT jboolean JNICALL
Java_com_auramixapp_AudioModule_nativeIsReady(JNIEnv*, jobject) {
    return g_engine.isReady() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jfloat JNICALL
Java_com_auramixapp_AudioModule_nativeGetInferenceTimeUs(JNIEnv*, jobject) {
    return static_cast<jfloat>(g_engine.getLastInferenceTimeUs());
}

JNIEXPORT jfloat JNICALL
Java_com_auramixapp_AudioModule_nativeGetInputLevelDb(JNIEnv*, jobject) {
    return static_cast<jfloat>(g_engine.getInputLevelDb());
}

// ── Discovery API ──────────────────────────────────────────────
JNIEXPORT jstring JNICALL
Java_com_auramixapp_AudioModule_nativeGetDiscoveredSounds(JNIEnv* env, jobject) {
    std::string json = g_engine.getDiscoveriesJson();
    return env->NewStringUTF(json.c_str());
}

JNIEXPORT void JNICALL
Java_com_auramixapp_AudioModule_nativeSetDiscoveryGain(JNIEnv*, jobject, jint id, jfloat gain) {
    g_engine.setDiscoveryGain(static_cast<int>(id), static_cast<float>(gain));
}

JNIEXPORT jint JNICALL
Java_com_auramixapp_AudioModule_nativeGetDiscoveryCount(JNIEnv*, jobject) {
    return static_cast<jint>(g_engine.getDiscoveryCount());
}

JNIEXPORT void JNICALL
Java_com_auramixapp_AudioModule_nativeShutdown(JNIEnv*, jobject) {
    auramix::stopOboeStream();
    auramix::destroyOboeStream();
    g_engine.shutdown();
    g_initialised = false;
    LOGI("nativeShutdown complete");
}

} // extern "C"
