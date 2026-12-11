package com.toxiccreationz.studio

/** WO-042: thin, null-safe Kotlin wrapper over the Oboe JNI engine. */
object AudioBridge {
    init {
        System.loadLibrary("tcs_android_audio")
    }

    external fun nativeStart(): Boolean
    external fun nativeStop()
    external fun nativeIsRunning(): Boolean

    external fun nativeTriggerVoice(voiceIndex: Int, velocity: Float)
    external fun nativeSetBpm(bpm: Double)
    external fun nativeSetSwing(swing: Float)
    external fun nativeSetSequencerPlaying(playing: Boolean)

    external fun nativeToggleStep(bank: Int, voice: Int, step: Int)
    external fun nativeApplyEuclidean(bank: Int, voice: Int, pulses: Int)
    external fun nativeGetStepMask(bank: Int, voice: Int): Int

    external fun nativeGetTelemetryJson(): String
}
