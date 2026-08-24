#include "VAD/DoubaoVoiceActivityDetector.h"

void FDoubaoVoiceActivityDetector::Configure(const FDoubaoVoiceActivityConfig& InConfig)
{
    Config.SpeechStartRmsThreshold = FMath::Clamp(InConfig.SpeechStartRmsThreshold, 0.001f, 0.1f);
    Config.SpeechEndRmsThreshold = FMath::Clamp(InConfig.SpeechEndRmsThreshold, 0.0005f, 0.1f);
    if (Config.SpeechEndRmsThreshold >= Config.SpeechStartRmsThreshold)
    {
        Config.SpeechEndRmsThreshold = FMath::Max(0.0005f, Config.SpeechStartRmsThreshold * 0.5f);
    }
    Config.SpeechStartConfirmMs = FMath::Clamp(InConfig.SpeechStartConfirmMs, 60, 500);
    Config.SpeechEndSilenceMs = FMath::Clamp(InConfig.SpeechEndSilenceMs, 300, 2000);
    Config.PreRollMs = FMath::Clamp(InConfig.PreRollMs, 0, 1000);
    Config.MinSpeechDurationMs = FMath::Clamp(InConfig.MinSpeechDurationMs, 100, 1000);
    Config.BargeInStartRmsThreshold = FMath::Clamp(InConfig.BargeInStartRmsThreshold, 0.005f, 0.1f);
    if (Config.BargeInStartRmsThreshold <= Config.SpeechEndRmsThreshold)
    {
        Config.BargeInStartRmsThreshold = FMath::Min(
            0.1f, Config.SpeechEndRmsThreshold + 0.0005f);
    }
    Config.BargeInConfirmMs = FMath::Clamp(InConfig.BargeInConfirmMs, 100, 600);

    PreRollCapacityFrames = FMath::DivideAndRoundUp(Config.PreRollMs, FrameMs);
    PreRollStorage.SetNumZeroed(PreRollCapacityFrames * BytesPerFrame);
    ResetDetection(true);
}

void FDoubaoVoiceActivityDetector::StartListening()
{
    ResetDetection(true);
    State = EDoubaoVoiceActivityState::Listening;
}

void FDoubaoVoiceActivityDetector::Disable()
{
    ResetDetection(true);
    State = EDoubaoVoiceActivityState::Disabled;
}

void FDoubaoVoiceActivityDetector::MarkAwaitingASRCompletion()
{
    ResetCandidate();
    EndSilenceFrameCount = 0;
    PreRollCount = 0;
    PreRollWriteIndex = 0;
    State = EDoubaoVoiceActivityState::AwaitingASRCompletion;
}

void FDoubaoVoiceActivityDetector::CompleteASR()
{
    if (State == EDoubaoVoiceActivityState::AwaitingASRCompletion)
    {
        StartListening();
    }
}

FDoubaoVoiceActivityFrameResult FDoubaoVoiceActivityDetector::ProcessFrame(
    TConstArrayView<uint8> Pcm16Le,
    bool bSuppressSpeechStart,
    bool bUseBargeInProfile)
{
    FDoubaoVoiceActivityFrameResult Result;
    double FrameSquareSum = 0.0;
    AnalyzeFrame(Pcm16Le, Result.Rms, Result.Peak, FrameSquareSum);
    if (Pcm16Le.Num() != BytesPerFrame || State == EDoubaoVoiceActivityState::Disabled ||
        State == EDoubaoVoiceActivityState::AwaitingASRCompletion)
    {
        return Result;
    }

    if (State == EDoubaoVoiceActivityState::Listening ||
        State == EDoubaoVoiceActivityState::SpeechCandidate ||
        State == EDoubaoVoiceActivityState::BargeInCandidate)
    {
        if (bSuppressSpeechStart)
        {
            Result.bSpeechSuppressed = Result.Rms >= Config.SpeechStartRmsThreshold;
            ResetDetection(true);
            State = EDoubaoVoiceActivityState::Listening;
            return Result;
        }

        PushPreRoll(Pcm16Le);
        if (CandidateFrameCount > 0 && bCandidateUsesBargeInProfile != bUseBargeInProfile)
        {
            Result.bBargeInCandidateCancelled = bCandidateUsesBargeInProfile;
            Result.CandidateAccumulatedMs = CandidateFrameCount * FrameMs;
            ResetCandidate();
            State = EDoubaoVoiceActivityState::Listening;
        }

        const float StartThreshold = bUseBargeInProfile
            ? Config.BargeInStartRmsThreshold
            : Config.SpeechStartRmsThreshold;
        const int32 StartConfirmMs = bUseBargeInProfile
            ? Config.BargeInConfirmMs
            : Config.SpeechStartConfirmMs;
        if (Result.Rms >= StartThreshold)
        {
            if (CandidateFrameCount == 0)
            {
                bCandidateUsesBargeInProfile = bUseBargeInProfile;
                Result.bBargeInCandidateStarted = bUseBargeInProfile;
            }
            ++CandidateFrameCount;
            CandidatePeak = FMath::Max(CandidatePeak, Result.Peak);
            CandidateSquareSum += FrameSquareSum;
            CandidateSampleCount += SamplesPerFrame;
            State = bUseBargeInProfile
                ? EDoubaoVoiceActivityState::BargeInCandidate
                : EDoubaoVoiceActivityState::SpeechCandidate;
            const int32 RequiredFrames = FMath::DivideAndRoundUp(StartConfirmMs, FrameMs);
            if (CandidateFrameCount >= RequiredFrames)
            {
                Result.bSpeechStarted = true;
                Result.bBargeInConfirmed = bUseBargeInProfile;
                Result.ConfirmedMs = CandidateFrameCount * FrameMs;
                Result.PreRollFrames = PreRollCount;
                CopyPreRoll(Result.PreRollPcm);
                State = EDoubaoVoiceActivityState::Speaking;
                SpeechFrameCount = CandidateFrameCount;
                ActiveSpeechFrameCount = CandidateFrameCount;
                TurnPeak = CandidatePeak;
                TurnSquareSum = CandidateSquareSum;
                TurnSampleCount = CandidateSampleCount;
                PreRollCount = 0;
                PreRollWriteIndex = 0;
            }
        }
        else
        {
            Result.bBargeInCandidateCancelled = CandidateFrameCount > 0 && bCandidateUsesBargeInProfile;
            Result.CandidateAccumulatedMs = CandidateFrameCount * FrameMs;
            ResetCandidate();
            State = EDoubaoVoiceActivityState::Listening;
        }
        return Result;
    }

    Result.bUploadCurrentFrame = true;
    ++SpeechFrameCount;
    TurnPeak = FMath::Max(TurnPeak, Result.Peak);
    TurnSquareSum += FrameSquareSum;
    TurnSampleCount += SamplesPerFrame;
    if (Result.Rms > Config.SpeechEndRmsThreshold)
    {
        ++ActiveSpeechFrameCount;
        EndSilenceFrameCount = 0;
        State = EDoubaoVoiceActivityState::Speaking;
    }
    else
    {
        ++EndSilenceFrameCount;
        State = EDoubaoVoiceActivityState::EndSilencePending;
        const int32 RequiredSilenceFrames = FMath::DivideAndRoundUp(Config.SpeechEndSilenceMs, FrameMs);
        if (EndSilenceFrameCount >= RequiredSilenceFrames)
        {
            Result.bSpeechEnded = true;
            Result.TrailingSilenceMs = EndSilenceFrameCount * FrameMs;
            Result.SpeechDurationMs = SpeechFrameCount * FrameMs;
            MarkAwaitingASRCompletion();
        }
    }
    return Result;
}

void FDoubaoVoiceActivityDetector::ResetDetection(bool bClearPreRoll)
{
    ResetCandidate();
    EndSilenceFrameCount = 0;
    SpeechFrameCount = 0;
    ActiveSpeechFrameCount = 0;
    TurnPeak = 0.0f;
    TurnSquareSum = 0.0;
    TurnSampleCount = 0;
    if (bClearPreRoll)
    {
        PreRollWriteIndex = 0;
        PreRollCount = 0;
    }
}

void FDoubaoVoiceActivityDetector::ResetCandidate()
{
    CandidateFrameCount = 0;
    CandidatePeak = 0.0f;
    CandidateSquareSum = 0.0;
    CandidateSampleCount = 0;
    bCandidateUsesBargeInProfile = false;
}

void FDoubaoVoiceActivityDetector::PushPreRoll(TConstArrayView<uint8> Frame)
{
    if (PreRollCapacityFrames <= 0 || Frame.Num() != BytesPerFrame)
    {
        return;
    }
    FMemory::Memcpy(PreRollStorage.GetData() + PreRollWriteIndex * BytesPerFrame, Frame.GetData(), BytesPerFrame);
    PreRollWriteIndex = (PreRollWriteIndex + 1) % PreRollCapacityFrames;
    PreRollCount = FMath::Min(PreRollCount + 1, PreRollCapacityFrames);
}

void FDoubaoVoiceActivityDetector::CopyPreRoll(TArray<uint8>& OutPcm) const
{
    OutPcm.SetNumUninitialized(PreRollCount * BytesPerFrame);
    const int32 OldestIndex = PreRollCount == PreRollCapacityFrames ? PreRollWriteIndex : 0;
    for (int32 FrameIndex = 0; FrameIndex < PreRollCount; ++FrameIndex)
    {
        const int32 SourceIndex = (OldestIndex + FrameIndex) % PreRollCapacityFrames;
        FMemory::Memcpy(OutPcm.GetData() + FrameIndex * BytesPerFrame,
            PreRollStorage.GetData() + SourceIndex * BytesPerFrame, BytesPerFrame);
    }
}

void FDoubaoVoiceActivityDetector::AnalyzeFrame(
    TConstArrayView<uint8> Pcm16Le,
    float& OutRms,
    float& OutPeak,
    double& OutSquareSum)
{
    OutRms = 0.0f;
    OutPeak = 0.0f;
    OutSquareSum = 0.0;
    if (Pcm16Le.Num() != BytesPerFrame)
    {
        return;
    }
    for (int32 Index = 0; Index < SamplesPerFrame; ++Index)
    {
        const uint16 Bits = static_cast<uint16>(Pcm16Le[Index * 2]) |
            (static_cast<uint16>(Pcm16Le[Index * 2 + 1]) << 8);
        const int16 Sample = static_cast<int16>(Bits);
        const double Normalized = static_cast<double>(Sample) / 32768.0;
        OutSquareSum += Normalized * Normalized;
        OutPeak = FMath::Max(OutPeak, static_cast<float>(FMath::Abs(Normalized)));
    }
    OutRms = static_cast<float>(FMath::Sqrt(OutSquareSum / SamplesPerFrame));
}
