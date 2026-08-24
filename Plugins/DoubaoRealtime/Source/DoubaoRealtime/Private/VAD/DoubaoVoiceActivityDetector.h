#pragma once

#include "CoreMinimal.h"

enum class EDoubaoVoiceActivityState : uint8
{
    Disabled,
    Listening,
    SpeechCandidate,
    BargeInCandidate,
    Speaking,
    EndSilencePending,
    AwaitingASRCompletion
};

inline const TCHAR* DoubaoVoiceActivityStateToString(EDoubaoVoiceActivityState State)
{
    switch (State)
    {
    case EDoubaoVoiceActivityState::Listening: return TEXT("Listening");
    case EDoubaoVoiceActivityState::SpeechCandidate: return TEXT("SpeechCandidate");
    case EDoubaoVoiceActivityState::BargeInCandidate: return TEXT("BargeInCandidate");
    case EDoubaoVoiceActivityState::Speaking: return TEXT("Speaking");
    case EDoubaoVoiceActivityState::EndSilencePending: return TEXT("EndSilencePending");
    case EDoubaoVoiceActivityState::AwaitingASRCompletion: return TEXT("AwaitingASRCompletion");
    default: return TEXT("Disabled");
    }
}

struct FDoubaoVoiceActivityConfig
{
    float SpeechStartRmsThreshold = 0.008f;
    float SpeechEndRmsThreshold = 0.004f;
    int32 SpeechStartConfirmMs = 120;
    int32 SpeechEndSilenceMs = 700;
    int32 PreRollMs = 300;
    int32 MinSpeechDurationMs = 300;
    float BargeInStartRmsThreshold = 0.015f;
    int32 BargeInConfirmMs = 200;
};

struct FDoubaoVoiceActivityFrameResult
{
    bool bSpeechStarted = false;
    bool bSpeechEnded = false;
    bool bSpeechSuppressed = false;
    bool bBargeInCandidateStarted = false;
    bool bBargeInCandidateCancelled = false;
    bool bBargeInConfirmed = false;
    bool bUploadCurrentFrame = false;
    float Rms = 0.0f;
    float Peak = 0.0f;
    int32 ConfirmedMs = 0;
    int32 CandidateAccumulatedMs = 0;
    int32 TrailingSilenceMs = 0;
    int32 SpeechDurationMs = 0;
    int32 PreRollFrames = 0;
    TArray<uint8> PreRollPcm;
};

class FDoubaoVoiceActivityDetector
{
public:
    static constexpr int32 FrameMs = 20;
    static constexpr int32 SamplesPerFrame = 320;
    static constexpr int32 BytesPerFrame = SamplesPerFrame * sizeof(int16);

    void Configure(const FDoubaoVoiceActivityConfig& InConfig);
    void StartListening();
    void Disable();
    void MarkAwaitingASRCompletion();
    void CompleteASR();
    FDoubaoVoiceActivityFrameResult ProcessFrame(TConstArrayView<uint8> Pcm16Le,
        bool bSuppressSpeechStart, bool bUseBargeInProfile = false);

    EDoubaoVoiceActivityState GetState() const { return State; }
    const FDoubaoVoiceActivityConfig& GetConfig() const { return Config; }
    int32 GetPreRollFramesStored() const { return PreRollCount; }
    int32 GetSpeechFrameCount() const { return SpeechFrameCount; }
    int32 GetActiveSpeechFrameCount() const { return ActiveSpeechFrameCount; }
    float GetTurnPeak() const { return TurnPeak; }
    double GetTurnSquareSum() const { return TurnSquareSum; }
    int64 GetTurnSampleCount() const { return TurnSampleCount; }

private:
    void ResetDetection(bool bClearPreRoll);
    void ResetCandidate();
    void PushPreRoll(TConstArrayView<uint8> Frame);
    void CopyPreRoll(TArray<uint8>& OutPcm) const;
    static void AnalyzeFrame(TConstArrayView<uint8> Pcm16Le, float& OutRms, float& OutPeak, double& OutSquareSum);

    FDoubaoVoiceActivityConfig Config;
    EDoubaoVoiceActivityState State = EDoubaoVoiceActivityState::Disabled;
    TArray<uint8> PreRollStorage;
    int32 PreRollCapacityFrames = 0;
    int32 PreRollWriteIndex = 0;
    int32 PreRollCount = 0;
    int32 CandidateFrameCount = 0;
    float CandidatePeak = 0.0f;
    double CandidateSquareSum = 0.0;
    int64 CandidateSampleCount = 0;
    bool bCandidateUsesBargeInProfile = false;
    int32 EndSilenceFrameCount = 0;
    int32 SpeechFrameCount = 0;
    int32 ActiveSpeechFrameCount = 0;
    float TurnPeak = 0.0f;
    double TurnSquareSum = 0.0;
    int64 TurnSampleCount = 0;
};
