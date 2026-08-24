#pragma once

#include "CoreMinimal.h"

enum class EDoubaoPTTTurnState : uint8
{
    Idle,
    Capturing,
    StopPendingMinDuration,
    AwaitingASRCompletion
};

inline const TCHAR* DoubaoPTTTurnStateToString(EDoubaoPTTTurnState State)
{
    switch (State)
    {
    case EDoubaoPTTTurnState::Capturing:
        return TEXT("Capturing");
    case EDoubaoPTTTurnState::StopPendingMinDuration:
        return TEXT("StopPendingMinDuration");
    case EDoubaoPTTTurnState::AwaitingASRCompletion:
        return TEXT("AwaitingASRCompletion");
    default:
        return TEXT("Idle");
    }
}

class FDoubaoPTTTurnController
{
public:
    bool Begin(double InStartTime)
    {
        if (State != EDoubaoPTTTurnState::Idle)
        {
            return false;
        }

        ++TurnID;
        State = EDoubaoPTTTurnState::Capturing;
        StartTime = InStartTime;
        EndASRSentTime = 0.0;
        bStopRequested = false;
        return true;
    }

    bool RequestStop(double Now, double MinimumDuration)
    {
        if (State != EDoubaoPTTTurnState::Capturing)
        {
            return false;
        }
        if (Now - StartTime >= MinimumDuration)
        {
            return true;
        }

        bStopRequested = true;
        State = EDoubaoPTTTurnState::StopPendingMinDuration;
        return false;
    }

    bool HasReachedMinimumDuration(double Now, double MinimumDuration) const
    {
        return State == EDoubaoPTTTurnState::StopPendingMinDuration &&
            Now - StartTime >= MinimumDuration;
    }

    void MarkAwaitingASRCompletion(double InEndASRSentTime)
    {
        State = EDoubaoPTTTurnState::AwaitingASRCompletion;
        EndASRSentTime = InEndASRSentTime;
        bStopRequested = true;
    }

    bool CompleteASR()
    {
        if (State != EDoubaoPTTTurnState::AwaitingASRCompletion)
        {
            return false;
        }
        State = EDoubaoPTTTurnState::Idle;
        bStopRequested = false;
        return true;
    }

    void Reset()
    {
        State = EDoubaoPTTTurnState::Idle;
        StartTime = 0.0;
        EndASRSentTime = 0.0;
        bStopRequested = false;
    }

    EDoubaoPTTTurnState GetState() const { return State; }
    uint64 GetTurnID() const { return TurnID; }
    double GetStartTime() const { return StartTime; }
    double GetEndASRSentTime() const { return EndASRSentTime; }
    bool IsCapturingOrStopPending() const
    {
        return State == EDoubaoPTTTurnState::Capturing ||
            State == EDoubaoPTTTurnState::StopPendingMinDuration;
    }
    bool IsAwaitingASRCompletion() const
    {
        return State == EDoubaoPTTTurnState::AwaitingASRCompletion;
    }
    bool IsStopPending() const
    {
        return State == EDoubaoPTTTurnState::StopPendingMinDuration;
    }

private:
    EDoubaoPTTTurnState State = EDoubaoPTTTurnState::Idle;
    uint64 TurnID = 0;
    double StartTime = 0.0;
    double EndASRSentTime = 0.0;
    bool bStopRequested = false;
};
