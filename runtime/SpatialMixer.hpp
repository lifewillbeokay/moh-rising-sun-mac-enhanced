// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "SpatialAudio.hpp"

#include <AudioToolbox/AudioToolbox.h>
#include <array>
#include <cmath>
#include <cstring>

namespace enhanced::audio {
// A pull-only mixer. No output device, separate playback queue or resampling.
// A GameCube AX processing pass advances 5 ms at 32 kHz.

class SpatialMixer {
    AudioUnit unit = nullptr;
    double time = 0;
    std::array<unsigned, Buses> live{};
    static OSStatus read(void* ctx, AudioUnitRenderActionFlags*, const AudioTimeStamp*,
                         UInt32, UInt32 count, AudioBufferList* data) {
        if (!data || count > Frames || data->mNumberBuffers != 1)
            return kAudio_ParamError;
        auto& out = data->mBuffers[0];
        auto& input = *static_cast<Samples*>(ctx);
        if (!out.mData)
            out.mData = input.data();
        else if (out.mDataByteSize >= count * sizeof(float))
            std::memcpy(out.mData, input.data(), count * sizeof(float));
        else
            return kAudio_ParamError;
        out.mDataByteSize = count * sizeof(float);
        return noErr;
    }
    template<class T>
    bool set(UInt32 key, UInt32 scope, UInt32 index, const T& value) {
        return AudioUnitSetProperty(unit, key, scope, index, &value, sizeof(value)) == noErr;
    }
    bool param(unsigned index, UInt32 key, float value) {
        return AudioUnitSetParameter(unit, key, kAudioUnitScope_Input, index, value, 0) == noErr;
    }
public:
    std::array<Samples, Buses> inputs{};
    Samples left{}, right{};
    SpatialMixer() = default;
    SpatialMixer(const SpatialMixer&) = delete;
    SpatialMixer& operator=(const SpatialMixer&) = delete;
    ~SpatialMixer() {
        if (unit) {
            AudioUnitUninitialize(unit);
            AudioComponentInstanceDispose(unit);
        }
    }
    bool init() {
        AudioComponentDescription desc{kAudioUnitType_Mixer, kAudioUnitSubType_SpatialMixer,
                                       kAudioUnitManufacturer_Apple, 0, 0};
        auto component = AudioComponentFindNext(nullptr, &desc);
        if (!component || AudioComponentInstanceNew(component, &unit) != noErr)
            return false;
        const UInt32 in = kAudioUnitScope_Input, global = kAudioUnitScope_Global;
        AudioStreamBasicDescription format{};
        FillOutASBDForLPCM(format, 32000, 2, 32, 32, true, false, true);
        if (!set(kAudioUnitProperty_ElementCount, in, 0, UInt32(Buses)) ||
            !set(kAudioUnitProperty_SpatialMixerOutputType, global, 0, UInt32(kSpatialMixerOutputType_Headphones)) ||
            !set(kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0, format) ||
            !set(kAudioUnitProperty_UsesInternalReverb, global, 0, UInt32(0)))
            return false;
        format.mChannelsPerFrame = 1;
        for (unsigned i = 0; i < Buses; ++i) {
            AURenderCallbackStruct cb{read, &inputs[i]};
            if (!set(kAudioUnitProperty_StreamFormat, in, i, format) ||
                !set(kAudioUnitProperty_SetRenderCallback, in, i, cb) ||
                !set(kAudioUnitProperty_SpatializationAlgorithm, in, i, UInt32(kSpatializationAlgorithm_UseOutputType)) ||
                !set(kAudioUnitProperty_SpatialMixerRenderingFlags, in, i, UInt32(kSpatialMixerRenderingFlags_InterAuralDelay)) ||
                !param(i, kSpatialMixerParam_Enable, 0) ||
                !param(i, kSpatialMixerParam_Distance, 1) ||
                !param(i, kSpatialMixerParam_ReverbBlend, 0))
                return false;
        }
        return AudioUnitInitialize(unit) == noErr;
    }
    bool point(unsigned i, Direction d) {
        if (!live[i] && !param(i, kSpatialMixerParam_Enable, 1))
            return false;
        live[i] = 2;
        return param(i, kSpatialMixerParam_Azimuth, d.azimuth) &&
               param(i, kSpatialMixerParam_Elevation, d.elevation);
    }
    bool silence(unsigned i) {
        if (!live[i])
            return true;
        // Flush one quiet block through the filter before deactivating it.
        inputs[i].fill(0);
        return --live[i] || param(i, kSpatialMixerParam_Enable, 0);
    }
    bool reset() {
        return AudioUnitReset(unit, kAudioUnitScope_Global, 0) == noErr;
    }
    bool render() {
        AudioTimeStamp stamp{};
        stamp.mFlags = kAudioTimeStampSampleTimeValid;
        stamp.mSampleTime = time;
        time += Frames;
        struct {
            UInt32 count;
            AudioBuffer channels[2];
        } output{2, {{1, sizeof(Samples), left.data()}, {1, sizeof(Samples), right.data()}}};
        AudioUnitRenderActionFlags flags = 0;
        if (AudioUnitRender(unit, &flags, &stamp, 0, Frames,
                            reinterpret_cast<AudioBufferList*>(&output)) != noErr)
            return false;
        for (unsigned i = 0; i < Frames; ++i)
            if (!(std::abs(left[i]) <= 64 && std::abs(right[i]) <= 64))
                return false;
        return true;
    }
};
}
