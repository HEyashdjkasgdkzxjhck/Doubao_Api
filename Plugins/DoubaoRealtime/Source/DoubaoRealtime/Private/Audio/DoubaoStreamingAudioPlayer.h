#pragma once

#include "CoreMinimal.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundWaveProcedural.h"
#include "UObject/StrongObjectPtr.h"
#include <atomic>

struct FDoubaoResponsePlaybackState
{
    bool bServerTTSActive = false;
    bool bLocalAudioPlaying = false;
    int32 BufferedPCMBytes = 0;
    FString CurrentQuestionID;
    FString CurrentReplyID;
    uint64 Generation = 0;
    bool bDropStaleAudio = false;

    bool BeginResponse(const FString& InQuestionID, const FString& InReplyID)
    {
        if (bDropStaleAudio)
        {
            const bool bHasResponseIdentity = !InQuestionID.IsEmpty() || !InReplyID.IsEmpty();
            const bool bMatchesInterruptedResponse =
                !InterruptedReplyID.IsEmpty() && !InReplyID.IsEmpty()
                    ? InterruptedReplyID == InReplyID
                    : !InterruptedQuestionID.IsEmpty() && !InQuestionID.IsEmpty() &&
                        InterruptedQuestionID == InQuestionID;
            if (!bHasResponseIdentity || bMatchesInterruptedResponse)
            {
                return false;
            }
        }

        if (CurrentQuestionID != InQuestionID || CurrentReplyID != InReplyID)
        {
            ++Generation;
        }
        CurrentQuestionID = InQuestionID;
        CurrentReplyID = InReplyID;
        bServerTTSActive = true;
        bDropStaleAudio = false;
        InterruptedQuestionID.Reset();
        InterruptedReplyID.Reset();
        return true;
    }

    void MarkServerTTSEnded()
    {
        bServerTTSActive = false;
    }

    void UpdateLocalPlayback(bool bInLocalAudioPlaying, int32 InBufferedPCMBytes)
    {
        bLocalAudioPlaying = bInLocalAudioPlaying;
        BufferedPCMBytes = FMath::Max(0, InBufferedPCMBytes);
    }

    bool ShouldInterrupt() const
    {
        return bServerTTSActive || bLocalAudioPlaying || BufferedPCMBytes > 0;
    }

    bool ShouldAcceptAudio() const
    {
        return !bDropStaleAudio;
    }

    void ResetAfterInterrupt()
    {
        ++Generation;
        InterruptedQuestionID = CurrentQuestionID;
        InterruptedReplyID = CurrentReplyID;
        bServerTTSActive = false;
        bLocalAudioPlaying = false;
        BufferedPCMBytes = 0;
        CurrentQuestionID.Reset();
        CurrentReplyID.Reset();
        bDropStaleAudio = true;
    }

    void Reset()
    {
        bServerTTSActive = false;
        bLocalAudioPlaying = false;
        BufferedPCMBytes = 0;
        CurrentQuestionID.Reset();
        CurrentReplyID.Reset();
        InterruptedQuestionID.Reset();
        InterruptedReplyID.Reset();
        Generation = 0;
        bDropStaleAudio = false;
    }

    FString InterruptedQuestionID;
    FString InterruptedReplyID;
};

class FDoubaoStreamingAudioPlayer
{
public:
    FDoubaoStreamingAudioPlayer() = default;
    ~FDoubaoStreamingAudioPlayer();

    bool Initialize(UObject* WorldContextObject, int32 SampleRate, FString& OutError);
    void QueuePcm16(TConstArrayView<uint8> PcmBytes);
    bool RefreshPlaybackState(bool bInServerTTSActive);
    void StopAndClear();
    void Shutdown();
    bool IsLocalAudioPlaying() const;
    int32 GetBufferedPCMBytes() const;

private:
    void HandleProceduralUnderflow(USoundWaveProcedural* InSoundWave, int32 SamplesRequired);

    TStrongObjectPtr<USoundWaveProcedural> SoundWave;
    TStrongObjectPtr<UAudioComponent> AudioComponent;
    bool bLocalAudioPlaying = false;
    std::atomic<bool> bServerTTSActive{false};
    std::atomic<bool> bDrainObserved{false};
};
