#pragma once

#include "CoreMinimal.h"

class FDoubaoAudioResampler
{
public:
    static constexpr int32 OutputSampleRate = 16000;

    void Reset();
    void Process(const float* InterleavedAudio, int32 NumFrames, int32 NumChannels, int32 SourceSampleRate, TArray<int16>& OutPcm16);

private:
    TArray<float> MonoBuffer;
    double ReadPosition = 0.0;
    int32 CurrentSourceSampleRate = 0;
    int32 CurrentSourceChannels = 0;
};
