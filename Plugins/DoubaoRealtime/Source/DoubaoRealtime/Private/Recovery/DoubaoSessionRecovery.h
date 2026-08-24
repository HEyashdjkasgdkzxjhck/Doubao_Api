#pragma once

#include "CoreMinimal.h"

enum class EDoubaoSessionRecoveryState : uint8
{
    None,
    SessionGrace,
    RecoveringSession,
    RecoveringConnection,
    Failed
};

enum class EDoubaoSessionRecoveryReason : uint8
{
    None,
    ASRTimeout,
    FirstNoContent
};

inline const TCHAR* DoubaoSessionRecoveryReasonToString(EDoubaoSessionRecoveryReason Reason)
{
    switch (Reason)
    {
    case EDoubaoSessionRecoveryReason::ASRTimeout:
        return TEXT("ASRTimeout");
    case EDoubaoSessionRecoveryReason::FirstNoContent:
        return TEXT("FirstNoContent");
    default:
        return TEXT("None");
    }
}

inline const TCHAR* DoubaoSessionRecoveryStateToString(EDoubaoSessionRecoveryState State)
{
    switch (State)
    {
    case EDoubaoSessionRecoveryState::SessionGrace:
        return TEXT("SessionGrace");
    case EDoubaoSessionRecoveryState::RecoveringSession:
        return TEXT("RecoveringSession");
    case EDoubaoSessionRecoveryState::RecoveringConnection:
        return TEXT("RecoveringConnection");
    case EDoubaoSessionRecoveryState::Failed:
        return TEXT("Failed");
    default:
        return TEXT("None");
    }
}
