#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Chat/DoubaoChatResponseAggregator.h"

namespace
{
    FDoubaoChatResult MakeFragment(const TCHAR* QuestionID, const TCHAR* ReplyID, const TCHAR* Content)
    {
        FDoubaoChatResult Result;
        Result.QuestionID = QuestionID;
        Result.ReplyID = ReplyID;
        Result.Content = Content;
        return Result;
    }

    bool Append(FDoubaoChatResponseAggregator& Aggregator, const FDoubaoChatResult& Fragment)
    {
        bool bStarted = false;
        return Aggregator.Append(Fragment, bStarted);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoChatAggregationChineseTest,
    "DoubaoRealtime.ChatAggregation.ConcatenatesChineseFragments",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoChatAggregationChineseTest::RunTest(const FString& Parameters)
{
    FDoubaoChatResponseAggregator Aggregator;
    TestTrue(TEXT("First fragment accepted"), Append(Aggregator, MakeFragment(TEXT("q-a"), TEXT("r-a"), TEXT("你好"))));
    TestTrue(TEXT("Second fragment accepted"), Append(Aggregator, MakeFragment(TEXT("q-a"), TEXT("r-a"), TEXT("呀"))));

    FDoubaoChatResult Completed;
    int32 FragmentCount = 0;
    TestTrue(TEXT("Reply completes"), Aggregator.Complete(TEXT("q-a"), TEXT("r-a"), Completed, FragmentCount));
    TestEqual(TEXT("Fragments concatenate exactly"), Completed.Content, FString(TEXT("你好呀")));
    TestEqual(TEXT("Fragment count"), FragmentCount, 2);
    TestEqual(TEXT("Completed buffer removed"), Aggregator.NumPending(), 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoChatAggregationPreservesFormattingTest,
    "DoubaoRealtime.ChatAggregation.PreservesFormatting",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoChatAggregationPreservesFormattingTest::RunTest(const FString& Parameters)
{
    FDoubaoChatResponseAggregator Aggregator;
    Append(Aggregator, MakeFragment(TEXT("q-a"), TEXT("r-a"), TEXT("你好，")));
    Append(Aggregator, MakeFragment(TEXT("q-a"), TEXT("r-a"), TEXT("world!")));

    FDoubaoChatResult Completed;
    int32 FragmentCount = 0;
    Aggregator.Complete(TEXT("q-a"), TEXT("r-a"), Completed, FragmentCount);
    TestEqual(TEXT("No space or trim is added"), Completed.Content, FString(TEXT("你好，world!")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoChatAggregationReplyIsolationTest,
    "DoubaoRealtime.ChatAggregation.IsolatesInterleavedReplies",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoChatAggregationReplyIsolationTest::RunTest(const FString& Parameters)
{
    FDoubaoChatResponseAggregator Aggregator;
    Append(Aggregator, MakeFragment(TEXT("q-a"), TEXT("r-a"), TEXT("A1")));
    Append(Aggregator, MakeFragment(TEXT("q-b"), TEXT("r-b"), TEXT("B1")));
    Append(Aggregator, MakeFragment(TEXT("q-a"), TEXT("r-a"), TEXT("A2")));
    Append(Aggregator, MakeFragment(TEXT("q-b"), TEXT("r-b"), TEXT("B2")));

    FDoubaoChatResult A;
    FDoubaoChatResult B;
    int32 FragmentCount = 0;
    Aggregator.Complete(TEXT("q-a"), TEXT("r-a"), A, FragmentCount);
    Aggregator.Complete(TEXT("q-b"), TEXT("r-b"), B, FragmentCount);
    TestEqual(TEXT("Reply A remains isolated"), A.Content, FString(TEXT("A1A2")));
    TestEqual(TEXT("Reply B remains isolated"), B.Content, FString(TEXT("B1B2")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoChatAggregationInterruptIsolationTest,
    "DoubaoRealtime.ChatAggregation.InterruptDoesNotPolluteNextReply",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoChatAggregationInterruptIsolationTest::RunTest(const FString& Parameters)
{
    FDoubaoChatResponseAggregator Aggregator;
    Append(Aggregator, MakeFragment(TEXT("q-a"), TEXT("r-a"), TEXT("这是第一段回复")));
    Aggregator.Interrupt(FString(), FString());
    TestTrue(TEXT("Fallback interrupt marks pending reply A stale"), Aggregator.IsStale(TEXT("q-a"), TEXT("r-a")));
    TestTrue(TEXT("Reply B is accepted"), Append(Aggregator, MakeFragment(TEXT("q-b"), TEXT("r-b"), TEXT("新的回答"))));

    FDoubaoChatResult Completed;
    int32 FragmentCount = 0;
    TestTrue(TEXT("Reply B completes"), Aggregator.Complete(TEXT("q-b"), TEXT("r-b"), Completed, FragmentCount));
    TestEqual(TEXT("Reply A does not pollute B"), Completed.Content, FString(TEXT("新的回答")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoChatAggregationEmptyCompletionTest,
    "DoubaoRealtime.ChatAggregation.BroadcastsEmptyLifecycleCompletion",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoChatAggregationEmptyCompletionTest::RunTest(const FString& Parameters)
{
    FDoubaoChatResponseAggregator Aggregator;
    FDoubaoChatResult Completed;
    int32 FragmentCount = -1;

    TestTrue(TEXT("A valid 559 without 550 still completes"),
        Aggregator.Complete(TEXT("q-a"), TEXT("r-a"), Completed, FragmentCount));
    TestEqual(TEXT("Empty lifecycle completion has no content"), Completed.Content, FString());
    TestEqual(TEXT("Empty lifecycle completion has zero fragments"), FragmentCount, 0);
    TestEqual(TEXT("Question ID is preserved"), Completed.QuestionID, FString(TEXT("q-a")));
    TestEqual(TEXT("Reply ID is preserved"), Completed.ReplyID, FString(TEXT("r-a")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoChatAggregationStaleReplyTest,
    "DoubaoRealtime.ChatAggregation.RejectsStaleReplyAfterInterrupt",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoChatAggregationStaleReplyTest::RunTest(const FString& Parameters)
{
    FDoubaoChatResponseAggregator Aggregator;
    Append(Aggregator, MakeFragment(TEXT("q-a"), TEXT("r-a"), TEXT("A1")));
    Aggregator.Interrupt(TEXT("q-a"), TEXT("r-a"));

    TestFalse(TEXT("Late stale fragment is rejected"), Append(Aggregator, MakeFragment(TEXT("q-a"), TEXT("r-a"), TEXT("A2"))));
    FDoubaoChatResult Completed;
    int32 FragmentCount = 0;
    TestFalse(TEXT("Late stale completion is rejected"), Aggregator.Complete(TEXT("q-a"), TEXT("r-a"), Completed, FragmentCount));
    TestEqual(TEXT("Stale reply does not recreate a buffer"), Aggregator.NumPending(), 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoChatAggregationSessionClearTest,
    "DoubaoRealtime.ChatAggregation.SessionClearRemovesPendingResponses",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoChatAggregationSessionClearTest::RunTest(const FString& Parameters)
{
    FDoubaoChatResponseAggregator Aggregator;
    Append(Aggregator, MakeFragment(TEXT("q-a"), TEXT("r-a"), TEXT("A1")));
    Append(Aggregator, MakeFragment(TEXT("q-b"), TEXT("r-b"), TEXT("B1")));
    TestEqual(TEXT("Two replies are pending"), Aggregator.NumPending(), 2);
    Aggregator.Clear();
    TestEqual(TEXT("Session clear removes all pending replies"), Aggregator.NumPending(), 0);
    TestFalse(TEXT("Session clear removes stale identities"), Aggregator.IsStale(TEXT("q-a"), TEXT("r-a")));
    return true;
}

#endif
