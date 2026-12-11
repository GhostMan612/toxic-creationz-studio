// WO-042: JNI bindings for com.toxiccreationz.studio.AudioBridge.

#include <jni.h>

#include <cstdint>
#include <memory>
#include <mutex>

#include "TcsOboeEngine.h"

namespace
{
std::mutex gEngineMutex;
std::unique_ptr<TcsOboeEngine> gEngine;

TcsOboeEngine* getEngine()
{
    const std::lock_guard<std::mutex> lock (gEngineMutex);

    if (gEngine == nullptr)
        gEngine = std::make_unique<TcsOboeEngine>();

    return gEngine.get();
}
} // namespace

extern "C"
{
JNIEXPORT jboolean JNICALL Java_com_toxiccreationz_studio_AudioBridge_nativeStart (JNIEnv*, jobject)
{
    return getEngine()->start() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_com_toxiccreationz_studio_AudioBridge_nativeStop (JNIEnv*, jobject)
{
    if (gEngine != nullptr)
        gEngine->stop();
}

JNIEXPORT jboolean JNICALL Java_com_toxiccreationz_studio_AudioBridge_nativeIsRunning (JNIEnv*, jobject)
{
    return (gEngine != nullptr && gEngine->isRunning()) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_com_toxiccreationz_studio_AudioBridge_nativeTriggerVoice (
    JNIEnv*, jobject, jint voiceIndex, jfloat velocity)
{
    getEngine()->triggerVoice (voiceIndex, velocity);
}

JNIEXPORT void JNICALL Java_com_toxiccreationz_studio_AudioBridge_nativeSetBpm (
    JNIEnv*, jobject, jdouble bpm)
{
    getEngine()->setBpm (bpm);
}

JNIEXPORT void JNICALL Java_com_toxiccreationz_studio_AudioBridge_nativeSetSwing (
    JNIEnv*, jobject, jfloat swing)
{
    getEngine()->setSwing (swing);
}

JNIEXPORT void JNICALL Java_com_toxiccreationz_studio_AudioBridge_nativeSetSequencerPlaying (
    JNIEnv*, jobject, jboolean playing)
{
    getEngine()->setSequencerPlaying (playing == JNI_TRUE);
}

JNIEXPORT void JNICALL Java_com_toxiccreationz_studio_AudioBridge_nativeToggleStep (
    JNIEnv*, jobject, jint bank, jint voice, jint step)
{
    getEngine()->toggleStep (bank, voice, step);
}

JNIEXPORT void JNICALL Java_com_toxiccreationz_studio_AudioBridge_nativeApplyEuclidean (
    JNIEnv*, jobject, jint bank, jint voice, jint pulses)
{
    getEngine()->applyEuclidean (bank, voice, pulses);
}

JNIEXPORT jint JNICALL Java_com_toxiccreationz_studio_AudioBridge_nativeGetStepMask (
    JNIEnv*, jobject, jint bank, jint voice)
{
    auto& sequencer = getEngine()->getSequencer();
    std::uint32_t mask = 0;

    for (int step = 0; step < tcs::Tr808SequencerState::kNumSteps; ++step)
        if (sequencer.isStepActive (bank, voice, step))
            mask |= (1u << static_cast<unsigned> (step));

    return static_cast<jint> (mask);
}

JNIEXPORT jstring JNICALL Java_com_toxiccreationz_studio_AudioBridge_nativeGetTelemetryJson (
    JNIEnv* env, jobject)
{
    const auto json = getEngine()->getTelemetryJson();
    return env->NewStringUTF (json.c_str());
}
} // extern "C"
