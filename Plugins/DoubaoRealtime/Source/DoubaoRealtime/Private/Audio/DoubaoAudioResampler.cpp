#include "Audio/DoubaoAudioResampler.h"

void FDoubaoAudioResampler::Reset()
{
    MonoBuffer.Reset();
    ReadPosition = 0.0;
    CurrentSourceSampleRate = 0;
    CurrentSourceChannels = 0;
}

void FDoubaoAudioResampler::Process(
    const float* InterleavedAudio,
    int32 NumFrames,
    int32 NumChannels,
    int32 SourceSampleRate,
    TArray<int16>& OutPcm16)
{
    OutPcm16.Reset();
    if (!InterleavedAudio || NumFrames <= 0 || NumChannels <= 0 || SourceSampleRate <= 0)
    {
        return;
    }

    if (CurrentSourceSampleRate != 0 &&
        (CurrentSourceSampleRate != SourceSampleRate || CurrentSourceChannels != NumChannels))
    {
        Reset();
    }
    CurrentSourceSampleRate = SourceSampleRate;
    CurrentSourceChannels = NumChannels;

    MonoBuffer.Reserve(MonoBuffer.Num() + NumFrames);
    for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
    {
        float Mono = 0.0f;
        const int32 BaseIndex = FrameIndex * NumChannels;
        for (int32 ChannelIndex = 0; ChannelIndex < NumChannels; ++ChannelIndex)
        {
            Mono += InterleavedAudio[BaseIndex + ChannelIndex];
        }
        MonoBuffer.Add(Mono / static_cast<float>(NumChannels));
    }

    const double Step = static_cast<double>(SourceSampleRate) / static_cast<double>(OutputSampleRate);
    OutPcm16.Reserve(FMath::CeilToInt(static_cast<double>(NumFrames) / Step) + 1);
    while (ReadPosition + 1.0 < MonoBuffer.Num())
    {
        const int32 LowerIndex = FMath::FloorToInt(ReadPosition);
        const int32 UpperIndex = LowerIndex + 1;
        const float Fraction = static_cast<float>(ReadPosition - LowerIndex);
        const float Sample = FMath::Lerp(MonoBuffer[LowerIndex], MonoBuffer[UpperIndex], Fraction);
        const float Clamped = FMath::Clamp(Sample, -1.0f, 1.0f);
        OutPcm16.Add(static_cast<int16>(FMath::RoundToInt(Clamped * 32767.0f)));
        ReadPosition += Step;
    }

    const int32 ConsumedSamples = FMath::FloorToInt(ReadPosition);
    if (ConsumedSamples > 0)
    {
        MonoBuffer.RemoveAt(0, ConsumedSamples, EAllowShrinking::No);
        ReadPosition -= ConsumedSamples;
    }
}
