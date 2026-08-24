#pragma once

#include "CoreMinimal.h"

struct FDoubaoReconnectPolicy
{
    static bool IsRemoteConnectionExpiration(
        int32 StatusCode,
        const FString& Reason,
        bool bClientRequestedClose)
    {
        return !bClientRequestedClose && StatusCode == 1000 &&
            Reason.Contains(TEXT("connection expired"), ESearchCase::IgnoreCase);
    }

    static bool ShouldReconnectAfterClose(
        int32 StatusCode,
        const FString& Reason,
        bool bWasClean,
        bool bClientRequestedClose)
    {
        if (bClientRequestedClose)
        {
            return false;
        }
        return !bWasClean ||
            IsRemoteConnectionExpiration(StatusCode, Reason, bClientRequestedClose);
    }

    static bool CanSchedule(bool bClientRequestedClose, bool bReconnectAlreadyScheduled)
    {
        return !bClientRequestedClose && !bReconnectAlreadyScheduled;
    }
};
