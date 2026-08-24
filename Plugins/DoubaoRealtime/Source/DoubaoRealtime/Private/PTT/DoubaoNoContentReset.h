#pragma once

#include "CoreMinimal.h"

enum class EDoubaoBarrierStartResult : uint8
{
    Allowed,
    Deferred
};

struct FDoubaoNoContentResetStats
{
    uint64 NoContentTurns = 0;
    uint64 ResetSent = 0;
    uint64 ResetSendFailed = 0;
    uint64 DeferredStarts = 0;
    uint64 DeferredStartsCancelled = 0;
    uint64 DeferredStartsExecuted = 0;
};

class FDoubaoNoContentReset
{
public:
    static constexpr double BarrierSeconds = 0.100;

    bool ObserveCompletion(uint64 TurnID, bool bNoContent, bool bCurrentFirstCompletion)
    {
        if (!bNoContent || !bCurrentFirstCompletion || TurnID == 0 || TurnID == LastHandledTurnID)
        {
            return false;
        }
        LastHandledTurnID = TurnID;
        ++Stats.NoContentTurns;
        return true;
    }

    void MarkSendSucceeded(uint64 TurnID, uint64 TxSequence, double Now)
    {
        SourceTurnID = TurnID;
        Event515TxSequence = TxSequence;
        BarrierStartTime = Now;
        ReadyTime = Now + BarrierSeconds;
        bBarrierActive = true;
        bDeferredStart = false;
        ++Stats.ResetSent;
    }

    void MarkSendFailed()
    {
        ++Stats.ResetSendFailed;
    }

    EDoubaoBarrierStartResult RequestStart(double Now, double& OutRemainingMilliseconds)
    {
        OutRemainingMilliseconds = 0.0;
        if (!IsBlocking(Now))
        {
            if (CompleteBarrierIfReady(Now) && bDeferredStart)
            {
                bDeferredStart = false;
                ++Stats.DeferredStartsExecuted;
            }
            return EDoubaoBarrierStartResult::Allowed;
        }

        if (!bDeferredStart)
        {
            bDeferredStart = true;
            ++Stats.DeferredStarts;
        }
        OutRemainingMilliseconds = FMath::Max(0.0, (ReadyTime - Now) * 1000.0);
        return EDoubaoBarrierStartResult::Deferred;
    }

    bool CancelDeferredStart()
    {
        if (!bDeferredStart)
        {
            return false;
        }
        bDeferredStart = false;
        ++Stats.DeferredStartsCancelled;
        return true;
    }

    bool CompleteBarrierIfReady(double Now)
    {
        if (!bBarrierActive || Now < ReadyTime)
        {
            return false;
        }
        bBarrierActive = false;
        return true;
    }

    bool ConsumeDeferredStart()
    {
        if (!bDeferredStart)
        {
            return false;
        }
        bDeferredStart = false;
        ++Stats.DeferredStartsExecuted;
        return true;
    }

    bool IsBlocking(double Now) const { return bBarrierActive && Now < ReadyTime; }
    bool IsBarrierActive() const { return bBarrierActive; }
    bool HasDeferredStart() const { return bDeferredStart; }
    uint64 GetSourceTurnID() const { return SourceTurnID; }
    uint64 GetEvent515TxSequence() const { return Event515TxSequence; }
    double GetBarrierStartTime() const { return BarrierStartTime; }
    double GetReadyTime() const { return ReadyTime; }
    const FDoubaoNoContentResetStats& GetStats() const { return Stats; }

    void Reset()
    {
        bBarrierActive = false;
        bDeferredStart = false;
        SourceTurnID = 0;
        Event515TxSequence = 0;
        BarrierStartTime = 0.0;
        ReadyTime = 0.0;
        LastHandledTurnID = 0;
    }

private:
    bool bBarrierActive = false;
    bool bDeferredStart = false;
    uint64 SourceTurnID = 0;
    uint64 Event515TxSequence = 0;
    uint64 LastHandledTurnID = 0;
    double BarrierStartTime = 0.0;
    double ReadyTime = 0.0;
    FDoubaoNoContentResetStats Stats;
};
