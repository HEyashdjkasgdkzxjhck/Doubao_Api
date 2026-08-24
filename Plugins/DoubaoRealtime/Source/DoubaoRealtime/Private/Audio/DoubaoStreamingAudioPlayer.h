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
        if (IsInterruptedResponse(InQuestionID, InReplyID))
        {
            return false;
        }
        if (bDropStaleAudio)
        {
            const bool bHasResponseIdentity = !InQuestionID.IsEmpty() || !InReplyID.IsEmpty();
            if (!bHasResponseIdentity)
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
        return true;
    }

    bool IsInterruptedResponse(const FString& QuestionID, const FString& ReplyID) const
    {
        if (!ReplyID.IsEmpty() && !InterruptedReplyID.IsEmpty())
        {
            return ReplyID == InterruptedReplyID;
        }
        return !QuestionID.IsEmpty() && !InterruptedQuestionID.IsEmpty() &&
            QuestionID == InterruptedQuestionID;
    }

    bool ShouldAcceptControlEvent(const FString& QuestionID, const FString& ReplyID) const
    {
        if (IsInterruptedResponse(QuestionID, ReplyID))
        {
            return false;
        }
        if (bDropStaleAudio && QuestionID.IsEmpty() && ReplyID.IsEmpty())
        {
            return false;
        }
        if (!ReplyID.IsEmpty() && !CurrentReplyID.IsEmpty() && ReplyID != CurrentReplyID)
        {
            return false;
        }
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
