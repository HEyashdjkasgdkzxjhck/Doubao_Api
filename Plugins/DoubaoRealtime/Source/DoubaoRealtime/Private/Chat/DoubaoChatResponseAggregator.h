#pragma once

#include "CoreMinimal.h"
#include "DoubaoRealtimeTypes.h"

struct FDoubaoPendingChatResponse
{
    FString QuestionID;
    FString ReplyID;
    FString Content;
    int32 FragmentCount = 0;
};

class FDoubaoChatResponseAggregator
{
public:
    bool IsStale(const FString& QuestionID, const FString& ReplyID) const
    {
        if (!ReplyID.IsEmpty())
        {
            return InterruptedReplyIDs.Contains(ReplyID);
        }
        return !QuestionID.IsEmpty() && InterruptedQuestionIDs.Contains(QuestionID);
    }

    bool Append(const FDoubaoChatResult& Fragment, bool& bOutStarted)
    {
        bOutStarted = false;
        if (Fragment.ReplyID.IsEmpty() || IsStale(Fragment.QuestionID, Fragment.ReplyID))
        {
            return false;
        }

        FDoubaoPendingChatResponse* Pending = PendingResponses.Find(Fragment.ReplyID);
        if (!Pending)
        {
            FDoubaoPendingChatResponse NewPending;
            NewPending.QuestionID = Fragment.QuestionID;
            NewPending.ReplyID = Fragment.ReplyID;
            Pending = &PendingResponses.Add(Fragment.ReplyID, MoveTemp(NewPending));
            bOutStarted = true;
        }
        else if (Pending->QuestionID.IsEmpty() && !Fragment.QuestionID.IsEmpty())
        {
            Pending->QuestionID = Fragment.QuestionID;
        }

        Pending->Content += Fragment.Content;
        ++Pending->FragmentCount;
        return true;
    }

    bool Complete(
        const FString& QuestionID,
        const FString& ReplyID,
        FDoubaoChatResult& OutResult,
        int32& OutFragmentCount)
    {
        OutResult = FDoubaoChatResult();
        OutFragmentCount = 0;
        if (ReplyID.IsEmpty() || IsStale(QuestionID, ReplyID))
        {
            return false;
        }

        OutResult.QuestionID = QuestionID;
        OutResult.ReplyID = ReplyID;
        if (const FDoubaoPendingChatResponse* Pending = PendingResponses.Find(ReplyID))
        {
            OutResult.Content = Pending->Content;
            if (OutResult.QuestionID.IsEmpty())
            {
                OutResult.QuestionID = Pending->QuestionID;
            }
            OutFragmentCount = Pending->FragmentCount;
            PendingResponses.Remove(ReplyID);
        }
        return true;
    }

    void Interrupt(const FString& QuestionID, const FString& ReplyID)
    {
        if (!ReplyID.IsEmpty())
        {
            InterruptedReplyIDs.Add(ReplyID);
            PendingResponses.Remove(ReplyID);
        }
        if (!QuestionID.IsEmpty())
        {
            InterruptedQuestionIDs.Add(QuestionID);
        }

        if (ReplyID.IsEmpty())
        {
            for (const TPair<FString, FDoubaoPendingChatResponse>& Pair : PendingResponses)
            {
                InterruptedReplyIDs.Add(Pair.Key);
                if (!Pair.Value.QuestionID.IsEmpty())
                {
                    InterruptedQuestionIDs.Add(Pair.Value.QuestionID);
                }
            }
            PendingResponses.Reset();
        }
    }

    void Clear()
    {
        PendingResponses.Reset();
        InterruptedReplyIDs.Reset();
        InterruptedQuestionIDs.Reset();
    }

    int32 NumPending() const
    {
        return PendingResponses.Num();
    }

private:
    TMap<FString, FDoubaoPendingChatResponse> PendingResponses;
    TSet<FString> InterruptedReplyIDs;
    TSet<FString> InterruptedQuestionIDs;
};
