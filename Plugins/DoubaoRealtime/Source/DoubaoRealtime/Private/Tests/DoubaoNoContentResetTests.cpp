#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "PTT/DoubaoNoContentReset.h"
#include "Protocol/DoubaoBinaryProtocol.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoNoContentNormalCompletionTest,
    "DoubaoRealtime.NoContentReset.Normal459DoesNothing",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoNoContentNormalCompletionTest::RunTest(const FString& Parameters)
{
    FDoubaoNoContentReset Reset;
    TestFalse(TEXT("no_content=false does not request 515"), Reset.ObserveCompletion(1, false, true));
    TestFalse(TEXT("barrier remains inactive"), Reset.IsBarrierActive());
    TestEqual(TEXT("normal turn is not counted as no-content"), Reset.GetStats().NoContentTurns, uint64(0));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoNoContentTriggerAndDedupTest,
    "DoubaoRealtime.NoContentReset.NoContent459TriggersOncePerTurn",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoNoContentTriggerAndDedupTest::RunTest(const FString& Parameters)
{
    FDoubaoNoContentReset Reset;
    TestFalse(TEXT("non-current completion is ignored"), Reset.ObserveCompletion(2, true, false));
    TestTrue(TEXT("first current no-content completion requests 515"), Reset.ObserveCompletion(2, true, true));
    TestFalse(TEXT("duplicate 459 does not request another 515"), Reset.ObserveCompletion(2, true, true));
    Reset.MarkSendSucceeded(2, 175, 10.0);
    TestTrue(TEXT("successful 515 starts barrier"), Reset.IsBarrierActive());
    TestEqual(TEXT("515 sequence is retained"), Reset.GetEvent515TxSequence(), uint64(175));
    TestTrue(TEXT("next turn can independently trigger"), Reset.ObserveCompletion(3, true, true));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoNoContentEvent515FrameTest,
    "DoubaoRealtime.NoContentReset.Event515IsEmptyJsonForCurrentSession",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoNoContentEvent515FrameTest::RunTest(const FString& Parameters)
{
    const FString SessionID = TEXT("current-session-id");
    const FDoubaoParsedFrame Frame = FDoubaoBinaryProtocol::Parse(
        FDoubaoBinaryProtocol::BuildJsonEvent(DoubaoEvent::ClientInterrupt, TEXT("{}"), SessionID));
    TestTrue(TEXT("frame parses"), Frame.bValid);
    TestEqual(TEXT("event is 515"), Frame.Event, DoubaoEvent::ClientInterrupt);
    TestEqual(TEXT("current session ID is carried"), Frame.SessionID, SessionID);
    TestEqual(TEXT("payload is exactly empty JSON"), Frame.PayloadAsUtf8(), FString(TEXT("{}")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoNoContentBarrierBoundaryTest,
    "DoubaoRealtime.NoContentReset.BarrierBlocksUntil100ms",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoNoContentBarrierBoundaryTest::RunTest(const FString& Parameters)
{
    FDoubaoNoContentReset Reset;
    Reset.ObserveCompletion(4, true, true);
    Reset.MarkSendSucceeded(4, 10, 20.0);
    TestTrue(TEXT("audio is blocked immediately after 515"), Reset.IsBlocking(20.0));
    TestTrue(TEXT("audio is blocked at 99ms"), Reset.IsBlocking(20.099));
    TestFalse(TEXT("audio is allowed at 100ms"), Reset.IsBlocking(20.100));
    TestTrue(TEXT("barrier completes at 100ms"), Reset.CompleteBarrierIfReady(20.100));
    TestFalse(TEXT("barrier is inactive after completion"), Reset.IsBarrierActive());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoNoContentDeferredStartTest,
    "DoubaoRealtime.NoContentReset.StartDuringBarrierIsDeferredAndExecuted",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoNoContentDeferredStartTest::RunTest(const FString& Parameters)
{
    FDoubaoNoContentReset Reset;
    Reset.ObserveCompletion(5, true, true);
    Reset.MarkSendSucceeded(5, 20, 30.0);
    double RemainingMs = 0.0;
    TestEqual(TEXT("start at 20ms is deferred"), Reset.RequestStart(30.020, RemainingMs),
        EDoubaoBarrierStartResult::Deferred);
    TestTrue(TEXT("deferred request is retained"), Reset.HasDeferredStart());
    TestTrue(TEXT("barrier becomes ready"), Reset.CompleteBarrierIfReady(30.100));
    TestTrue(TEXT("deferred start executes once"), Reset.ConsumeDeferredStart());
    TestFalse(TEXT("deferred start cannot execute twice"), Reset.ConsumeDeferredStart());
    TestEqual(TEXT("execution counter increments"), Reset.GetStats().DeferredStartsExecuted, uint64(1));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoNoContentDeferredCancelTest,
    "DoubaoRealtime.NoContentReset.ReleaseCancelsDeferredStart",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoNoContentDeferredCancelTest::RunTest(const FString& Parameters)
{
    FDoubaoNoContentReset Reset;
    Reset.ObserveCompletion(6, true, true);
    Reset.MarkSendSucceeded(6, 30, 40.0);
    double RemainingMs = 0.0;
    Reset.RequestStart(40.010, RemainingMs);
    TestTrue(TEXT("release cancels deferred start"), Reset.CancelDeferredStart());
    TestFalse(TEXT("repeated release is idempotent"), Reset.CancelDeferredStart());
    TestTrue(TEXT("barrier still completes normally"), Reset.CompleteBarrierIfReady(40.100));
    TestFalse(TEXT("cancelled start is not executed"), Reset.ConsumeDeferredStart());
    TestEqual(TEXT("cancel counter increments"), Reset.GetStats().DeferredStartsCancelled, uint64(1));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoNoContentSendFailureTest,
    "DoubaoRealtime.NoContentReset.SendFailureDoesNotRetryOrStartBarrier",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoNoContentSendFailureTest::RunTest(const FString& Parameters)
{
    FDoubaoNoContentReset Reset;
    TestTrue(TEXT("first no-content completion requests send"), Reset.ObserveCompletion(7, true, true));
    Reset.MarkSendFailed();
    TestFalse(TEXT("send failure does not fake a barrier"), Reset.IsBarrierActive());
    TestFalse(TEXT("duplicate completion does not retry forever"), Reset.ObserveCompletion(7, true, true));
    TestEqual(TEXT("one send failure is counted"), Reset.GetStats().ResetSendFailed, uint64(1));
    return true;
}

#endif
