#pragma once

#include "CoreMinimal.h"

enum class EDoubaoASRTurnOutcome : uint8
{
    Unknown,
    NormalASR,
    EmptyASR,
    ASRTimeout
};

inline const TCHAR* DoubaoASRTurnOutcomeToString(EDoubaoASRTurnOutcome Outcome)
{
    switch (Outcome)
    {
    case EDoubaoASRTurnOutcome::NormalASR:
        return TEXT("NormalASR");
    case EDoubaoASRTurnOutcome::EmptyASR:
        return TEXT("EmptyASR");
    case EDoubaoASRTurnOutcome::ASRTimeout:
        return TEXT("ASRTimeout");
    default:
        return TEXT("Unknown");
    }
}

struct FDoubaoOutboundSequence
{
    uint64 Next()
    {
        return ++Value;
    }

    void Reset()
    {
        Value = 0;
    }

    uint64 Value = 0;
};

struct FDoubaoPTTAudioDiagnostics
{
    static constexpr double ActiveRmsThreshold = 0.01;
    static constexpr double FrameDurationMs = 20.0;

    void BeginTurn(uint64 InTurnID, double InStartTime)
    {
        *this = FDoubaoPTTAudioDiagnostics();
        TurnID = InTurnID;
        StartTime = InStartTime;
    }

    void AnalyzePcm16Le(TConstArrayView<uint8> PcmBytes, double Now)
    {
        if (PcmBytes.Num() < 2)
        {
            return;
        }

        double FrameSquares = 0.0;
        const int32 SampleCount = PcmBytes.Num() / 2;
        for (int32 Index = 0; Index < SampleCount; ++Index)
        {
            const uint16 Raw = static_cast<uint16>(PcmBytes[Index * 2]) |
                (static_cast<uint16>(PcmBytes[Index * 2 + 1]) << 8);
            const int16 Sample = static_cast<int16>(Raw);
            const double Normalized = static_cast<double>(Sample) / 32768.0;
            const double Absolute = FMath::Abs(Normalized);
            PeakAmplitude = FMath::Max(PeakAmplitude, Absolute);
            SumSquares += Normalized * Normalized;
            SumAbsolute += Absolute;
            FrameSquares += Normalized * Normalized;
        }

        TotalAnalyzedSamples += SampleCount;
        ++TotalAnalyzedFrames;
        const double FrameRms = FMath::Sqrt(FrameSquares / static_cast<double>(SampleCount));
        if (FrameRms >= ActiveRmsThreshold)
        {
            ++ActiveFrameCount;
            ++CurrentConsecutiveActiveFrames;
            MaxConsecutiveActiveFrames = FMath::Max(MaxConsecutiveActiveFrames, CurrentConsecutiveActiveFrames);
            if (FirstActiveAudioTime <= 0.0)
            {
                FirstActiveAudioTime = Now;
            }
            LastActiveAudioTime = Now;
        }
        else
        {
            CurrentConsecutiveActiveFrames = 0;
        }
    }

    void CountRawEvent(int32 EventID)
    {
        if (EventID == 450)
        {
            ++Event450Count;
        }
        else if (EventID == 451)
        {
            ++Event451Count;
        }
        else if (EventID == 459)
        {
            ++Event459Count;
        }
    }

    void CompleteASR(const FString& FinalOrFallbackText)
    {
        Outcome = FinalOrFallbackText.IsEmpty()
            ? EDoubaoASRTurnOutcome::EmptyASR
            : EDoubaoASRTurnOutcome::NormalASR;
    }

    void MarkASRTimeout()
    {
        Outcome = EDoubaoASRTurnOutcome::ASRTimeout;
    }

    double GetRmsAmplitude() const
    {
        return TotalAnalyzedSamples > 0
            ? FMath::Sqrt(SumSquares / static_cast<double>(TotalAnalyzedSamples))
            : 0.0;
    }

    double GetMeanAbsoluteAmplitude() const
    {
        return TotalAnalyzedSamples > 0
            ? SumAbsolute / static_cast<double>(TotalAnalyzedSamples)
            : 0.0;
    }

    double GetActiveRatio() const
    {
        return TotalAnalyzedFrames > 0
            ? static_cast<double>(ActiveFrameCount) / static_cast<double>(TotalAnalyzedFrames)
            : 0.0;
    }

    double GetMaxActiveRunMs() const
    {
        return static_cast<double>(MaxConsecutiveActiveFrames) * FrameDurationMs;
    }

    uint64 GetPendingAudioPackets() const
    {
        const uint64 RemovedPackets = PacketsDequeued + DiscardedPacketsAfterDrain;
        return PacketsQueued >= RemovedPackets ? PacketsQueued - RemovedPackets : 0;
    }

    uint64 TurnID = 0;
    double StartTime = 0.0;
    double StopRequestedTime = 0.0;
    double FinalStopTime = 0.0;
    uint64 CapturedFrames = 0;
    uint64 CapturedSamples = 0;
    uint64 PcmBytesGenerated = 0;
    uint64 PacketsQueued = 0;
    uint64 PacketsDequeued = 0;
    uint64 PacketsSent = 0;
    uint64 DiscardedPacketsAfterDrain = 0;
    double PeakAmplitude = 0.0;
    double SumSquares = 0.0;
    double SumAbsolute = 0.0;
    uint64 TotalAnalyzedSamples = 0;
    uint64 ActiveFrameCount = 0;
    uint64 TotalAnalyzedFrames = 0;
    uint64 CurrentConsecutiveActiveFrames = 0;
    uint64 MaxConsecutiveActiveFrames = 0;
    double FirstActiveAudioTime = 0.0;
    double LastActiveAudioTime = 0.0;
    int32 Event450Count = 0;
    int32 Event451Count = 0;
    int32 Event459Count = 0;
    int32 LatestASRTextChars = 0;
    int32 LatestFinalTextChars = 0;
    FString QuestionID;
    EDoubaoASRTurnOutcome Outcome = EDoubaoASRTurnOutcome::Unknown;
    uint64 FirstAudioTxSequence = 0;
    uint64 LastAudioTxSequence = 0;
    uint64 Event400TxSequence = 0;
    uint32 AudioSendThreadID = 0;
    uint32 Event400ThreadID = 0;
};
