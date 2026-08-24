#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "PTT/DoubaoNoContentRecovery.h"
#include "Protocol/DoubaoBinaryProtocol.h"
#include "Recovery/DoubaoSessionRecovery.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoubaoNewSessionHistoryTest,
    "DoubaoRealtime.NoContentDualRecovery.NewSessionStartsWithoutSuccessfulASR",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDoubaoNewSessionHistoryTest::RunTest(const FString& Parameters)
{
    FDoubaoNoContentRecovery Policy;
    Policy.BeginSession();
    TestFalse(TEXT("new Session has no successful ASR turn"), Policy.HasSuccessfulASRTurnInCurrentSession());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoubaoNormalASRMarksHistoryTest,
    "DoubaoRealtime.NoContentDualRecovery.NormalASRMarksSessionSuccessful",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDoubaoNormalASRMarksHistoryTest::RunTest(const FString& Parameters)
{
    FDoubaoNoContentRecovery Policy;
    Policy.BeginSession();
    TestTrue(TEXT("non-empty completed ASR marks success"), Policy.MarkSuccessfulASRTurn(1, false, TEXT("hello")));
    TestTrue(TEXT("Session retains successful ASR state"), Policy.HasSuccessfulASRTurnInCurrentSession());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoubaoEmptyASRDoesNotMarkHistoryTest,
    "DoubaoRealtime.NoContentDualRecovery.EmptyASRDoesNotMarkSessionSuccessful",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDoubaoEmptyASRDoesNotMarkHistoryTest::RunTest(const FString& Parameters)
{
    FDoubaoNoContentRecovery Policy;
    Policy.BeginSession();
    TestFalse(TEXT("no_content completion cannot mark success"), Policy.MarkSuccessfulASRTurn(1, true, TEXT("")));
    TestFalse(TEXT("empty completion cannot mark success"), Policy.MarkSuccessfulASRTurn(1, false, TEXT("  ")));
    TestFalse(TEXT("Session remains without successful ASR"), Policy.HasSuccessfulASRTurnInCurrentSession());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoubaoFirstNoContentStrategyTest,
    "DoubaoRealtime.NoContentDualRecovery.FirstNoContentSelectsSessionRefreshOnly",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDoubaoFirstNoContentStrategyTest::RunTest(const FString& Parameters)
{
    FDoubaoNoContentRecovery Policy;
    Policy.BeginSession();
    TestEqual(TEXT("first NoContent selects SessionRefresh"),
        Policy.ObserveNoContent(1, true, true), EDoubaoNoContentRecoveryStrategy::SessionRefresh);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoubaoPostNormalNoContentStrategyTest,
    "DoubaoRealtime.NoContentDualRecovery.PostNormalNoContentSelectsEvent515Only",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDoubaoPostNormalNoContentStrategyTest::RunTest(const FString& Parameters)
{
    FDoubaoNoContentRecovery Policy;
    Policy.BeginSession();
    Policy.MarkSuccessfulASRTurn(1, false, TEXT("normal"));
    TestEqual(TEXT("post-normal NoContent selects Event515"),
        Policy.ObserveNoContent(2, true, true), EDoubaoNoContentRecoveryStrategy::Event515);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoubaoNewSessionResetsHistoryTest,
    "DoubaoRealtime.NoContentDualRecovery.RefreshEvent150ResetsSessionHistory",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDoubaoNewSessionResetsHistoryTest::RunTest(const FString& Parameters)
{
    FDoubaoNoContentRecovery Policy;
    Policy.BeginSession();
    Policy.MarkSuccessfulASRTurn(1, false, TEXT("normal"));
    Policy.BeginSession();
    TestFalse(TEXT("new Event150 resets Session success history"), Policy.HasSuccessfulASRTurnInCurrentSession());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoubaoSessionBNormalThenNoContentTest,
    "DoubaoRealtime.NoContentDualRecovery.SessionBNormalThenNoContentUsesEvent515",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDoubaoSessionBNormalThenNoContentTest::RunTest(const FString& Parameters)
{
    FDoubaoNoContentRecovery Policy;
    Policy.BeginSession();
    TestEqual(TEXT("Session A first NoContent refreshes"), Policy.ObserveNoContent(1, true, true),
        EDoubaoNoContentRecoveryStrategy::SessionRefresh);
    Policy.BeginSession();
    TestTrue(TEXT("Session B normal ASR marks success"), Policy.MarkSuccessfulASRTurn(2, false, TEXT("normal")));
    TestEqual(TEXT("Session B later NoContent uses Event515"), Policy.ObserveNoContent(3, true, true),
        EDoubaoNoContentRecoveryStrategy::Event515);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoubaoDuplicateNoContentTest,
    "DoubaoRealtime.NoContentDualRecovery.Duplicate459StartsOneRecovery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDoubaoDuplicateNoContentTest::RunTest(const FString& Parameters)
{
    FDoubaoNoContentRecovery Policy;
    Policy.BeginSession();
    TestEqual(TEXT("first 459 selects refresh"), Policy.ObserveNoContent(1, true, true),
        EDoubaoNoContentRecoveryStrategy::SessionRefresh);
    TestEqual(TEXT("duplicate 459 is ignored"), Policy.ObserveNoContent(1, true, true),
        EDoubaoNoContentRecoveryStrategy::None);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoubaoRefreshDeferredStartTest,
    "DoubaoRealtime.NoContentDualRecovery.StartDuringRefreshDefersAndExecutes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDoubaoRefreshDeferredStartTest::RunTest(const FString& Parameters)
{
    FDoubaoNoContentRecovery Policy;
    Policy.DeferPTTStart();
    TestTrue(TEXT("refresh retains PTT intent"), Policy.HasDeferredPTTStart());
    Policy.BeginSession();
    TestTrue(TEXT("Event150 does not discard held intent"), Policy.ConsumeDeferredPTTStart());
    TestFalse(TEXT("deferred start executes once"), Policy.ConsumeDeferredPTTStart());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoubaoRefreshDeferredCancelTest,
    "DoubaoRealtime.NoContentDualRecovery.ReleaseDuringRefreshCancelsWithoutGhostStart",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDoubaoRefreshDeferredCancelTest::RunTest(const FString& Parameters)
{
    FDoubaoNoContentRecovery Policy;
    Policy.DeferPTTStart();
    TestTrue(TEXT("release cancels deferred start"), Policy.CancelDeferredPTTStart());
    Policy.BeginSession();
    TestFalse(TEXT("Event150 cannot ghost-start microphone"), Policy.ConsumeDeferredPTTStart());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoubaoASRTimeoutReasonRegressionTest,
    "DoubaoRealtime.NoContentDualRecovery.ASRTimeoutRecoveryReasonUnchanged",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDoubaoASRTimeoutReasonRegressionTest::RunTest(const FString& Parameters)
{
    TestEqual(TEXT("ASR timeout remains a distinct recovery reason"),
        FString(DoubaoSessionRecoveryReasonToString(EDoubaoSessionRecoveryReason::ASRTimeout)),
        FString(TEXT("ASRTimeout")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoubaoAutoInterruptRegressionTest,
    "DoubaoRealtime.NoContentDualRecovery.TTSAutoInterruptEvent515Unchanged",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDoubaoAutoInterruptRegressionTest::RunTest(const FString& Parameters)
{
    const FString SessionID = TEXT("active-session");
    const FDoubaoParsedFrame Frame = FDoubaoBinaryProtocol::Parse(
        FDoubaoBinaryProtocol::BuildJsonEvent(DoubaoEvent::ClientInterrupt, TEXT("{}"), SessionID));
    TestTrue(TEXT("AutoInterrupt frame remains valid"), Frame.bValid);
    TestEqual(TEXT("AutoInterrupt still uses Event515"), Frame.Event, DoubaoEvent::ClientInterrupt);
    TestEqual(TEXT("AutoInterrupt still uses active Session"), Frame.SessionID, SessionID);
    return true;
}

#endif
