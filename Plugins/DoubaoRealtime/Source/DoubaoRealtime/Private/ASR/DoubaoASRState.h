#pragma once

#include "CoreMinimal.h"
#include "DoubaoRealtimeTypes.h"

struct FDoubaoASRState
{
    void BeginTurn(uint64 InTurnID)
    {
        CurrentTurnID = InTurnID;
        bASRActive = false;
        bCompletionEmitted = false;
        CurrentQuestionID.Reset();
        LatestASRText.Reset();
        LatestFinalASRText.Reset();
    }

    void Begin(const FString& InQuestionID)
    {
        bASRActive = true;
        bCompletionEmitted = false;
        CurrentQuestionID = InQuestionID;
        LatestASRText.Reset();
        LatestFinalASRText.Reset();
    }

    void Observe(const FString& InQuestionID, const FString& Text, bool bIsInterim)
    {
        if (!bASRActive)
        {
            bASRActive = true;
            bCompletionEmitted = false;
        }
        if (CurrentQuestionID.IsEmpty() && !InQuestionID.IsEmpty())
        {
            CurrentQuestionID = InQuestionID;
        }

        LatestASRText = Text;
        if (!bIsInterim)
        {
            LatestFinalASRText = Text;
        }
    }

    bool Complete(FDoubaoASRResult& OutResult, bool& bOutUsedFinal)
    {
        if (!bASRActive && bCompletionEmitted)
        {
            return false;
        }

        OutResult = FDoubaoASRResult();
        OutResult.QuestionID = CurrentQuestionID;
        OutResult.Text = !LatestFinalASRText.IsEmpty() ? LatestFinalASRText : LatestASRText;
        OutResult.bIsInterim = false;
        bOutUsedFinal = !LatestFinalASRText.IsEmpty();

        bASRActive = false;
        bCompletionEmitted = true;
        return true;
    }

    void Clear()
    {
        bASRActive = false;
        bCompletionEmitted = false;
        CurrentQuestionID.Reset();
        LatestASRText.Reset();
        LatestFinalASRText.Reset();
        CurrentTurnID = 0;
    }

    bool IsActive() const
    {
        return bASRActive;
    }

    uint64 GetCurrentTurnID() const
    {
        return CurrentTurnID;
    }

    bool bASRActive = false;
    bool bCompletionEmitted = false;
    FString CurrentQuestionID;
    FString LatestASRText;
    FString LatestFinalASRText;
    uint64 CurrentTurnID = 0;
};
