#pragma once

#include "CoreMinimal.h"

enum class EDoubaoNoContentRecoveryStrategy : uint8
{
    None,
    Event515,
    SessionRefresh
};

inline const TCHAR* DoubaoNoContentRecoveryStrategyToString(EDoubaoNoContentRecoveryStrategy Strategy)
{
    switch (Strategy)
    {
    case EDoubaoNoContentRecoveryStrategy::Event515:
        return TEXT("Event515");
    case EDoubaoNoContentRecoveryStrategy::SessionRefresh:
        return TEXT("SessionRefresh");
    default:
        return TEXT("None");
    }
}

class FDoubaoNoContentRecovery
{
public:
    void BeginSession()
    {
        bHasSuccessfulASRTurnInCurrentSession = false;
        LastHandledNoContentTurnID = 0;
    }

    bool MarkSuccessfulASRTurn(uint64 TurnID, bool bNoContent, const FString& FinalText)
    {
        if (TurnID == 0 || bNoContent || FinalText.TrimStartAndEnd().IsEmpty())
        {
            return false;
        }
        bHasSuccessfulASRTurnInCurrentSession = true;
        return true;
    }

    EDoubaoNoContentRecoveryStrategy ObserveNoContent(
        uint64 TurnID, bool bNoContent, bool bCurrentFirstCompletion)
    {
        if (!bNoContent || !bCurrentFirstCompletion || TurnID == 0 ||
            TurnID == LastHandledNoContentTurnID)
        {
            return EDoubaoNoContentRecoveryStrategy::None;
        }
        LastHandledNoContentTurnID = TurnID;
        return bHasSuccessfulASRTurnInCurrentSession
            ? EDoubaoNoContentRecoveryStrategy::Event515
            : EDoubaoNoContentRecoveryStrategy::SessionRefresh;
    }

    void DeferPTTStart() { bDeferredPTTStartAfterSessionRefresh = true; }

    bool CancelDeferredPTTStart()
    {
        if (!bDeferredPTTStartAfterSessionRefresh)
        {
            return false;
        }
        bDeferredPTTStartAfterSessionRefresh = false;
        return true;
    }

    bool ConsumeDeferredPTTStart()
    {
        if (!bDeferredPTTStartAfterSessionRefresh)
        {
            return false;
        }
        bDeferredPTTStartAfterSessionRefresh = false;
        return true;
    }

    bool HasSuccessfulASRTurnInCurrentSession() const
    {
        return bHasSuccessfulASRTurnInCurrentSession;
    }

    bool HasDeferredPTTStart() const { return bDeferredPTTStartAfterSessionRefresh; }

    void ResetAll()
    {
        BeginSession();
        bDeferredPTTStartAfterSessionRefresh = false;
    }

private:
    bool bHasSuccessfulASRTurnInCurrentSession = false;
    bool bDeferredPTTStartAfterSessionRefresh = false;
    uint64 LastHandledNoContentTurnID = 0;
};
