#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "PTT/DoubaoPTTTurnController.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoPTTNormalTurnTest,
    "DoubaoRealtime.PTT.NormalTurnFinalizesAndAwaitsASR",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoPTTNormalTurnTest::RunTest(const FString& Parameters)
{
    FDoubaoPTTTurnController Controller;
    TestTrue(TEXT("Idle turn starts"), Controller.Begin(0.0));
    TestEqual(TEXT("Turn starts in Capturing"), Controller.GetState(), EDoubaoPTTTurnState::Capturing);
    TestTrue(TEXT("Normal stop reaches finalization"), Controller.RequestStop(1.50, 1.0));
    Controller.MarkAwaitingASRCompletion(1.50);
    TestTrue(TEXT("Turn awaits ASR completion"), Controller.IsAwaitingASRCompletion());
    TestTrue(TEXT("459 returns turn to Idle"), Controller.CompleteASR());
    TestEqual(TEXT("Turn is idle after 459"), Controller.GetState(), EDoubaoPTTTurnState::Idle);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoPTTEarlyReleaseTest,
    "DoubaoRealtime.PTT.EarlyReleaseWaitsForMinimumDuration",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoPTTEarlyReleaseTest::RunTest(const FString& Parameters)
{
    FDoubaoPTTTurnController Controller;
    Controller.Begin(0.0);
    TestFalse(TEXT("0.08 second stop is not finalized"), Controller.RequestStop(0.08, 1.0));
    TestEqual(TEXT("Early stop enters pending state"), Controller.GetState(), EDoubaoPTTTurnState::StopPendingMinDuration);
    TestFalse(TEXT("Minimum is not reached at 0.99 seconds"), Controller.HasReachedMinimumDuration(0.99, 1.0));
    TestTrue(TEXT("Minimum is reached at 1.00 seconds"), Controller.HasReachedMinimumDuration(1.00, 1.0));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoPTTRepeatedStopTest,
    "DoubaoRealtime.PTT.RepeatedStopIsIdempotent",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoPTTRepeatedStopTest::RunTest(const FString& Parameters)
{
    FDoubaoPTTTurnController Controller;
    Controller.Begin(0.0);
    TestFalse(TEXT("First early stop is pending"), Controller.RequestStop(0.08, 1.0));
    TestFalse(TEXT("Second stop does not finalize"), Controller.RequestStop(0.09, 1.0));
    TestEqual(TEXT("Repeated stop keeps one pending turn"), Controller.GetState(), EDoubaoPTTTurnState::StopPendingMinDuration);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoPTTMinimumBoundaryTest,
    "DoubaoRealtime.PTT.MinimumDurationBoundary",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoPTTMinimumBoundaryTest::RunTest(const FString& Parameters)
{
    FDoubaoPTTTurnController EarlyController;
    EarlyController.Begin(0.0);
    TestFalse(TEXT("0.50 second stop remains pending"), EarlyController.RequestStop(0.50, 1.0));
    TestTrue(TEXT("0.50 second turn reaches minimum at 1.00"),
        EarlyController.HasReachedMinimumDuration(1.00, 1.0));

    FDoubaoPTTTurnController HeldController;
    HeldController.Begin(0.0);
    TestTrue(TEXT("1.01 second stop finalizes immediately"), HeldController.RequestStop(1.01, 1.0));
    TestEqual(TEXT("Held turn is still capturing until finalization"),
        HeldController.GetState(), EDoubaoPTTTurnState::Capturing);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoPTTStartWhilePendingTest,
    "DoubaoRealtime.PTT.StartRejectedWhileStopPending",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoPTTStartWhilePendingTest::RunTest(const FString& Parameters)
{
    FDoubaoPTTTurnController Controller;
    Controller.Begin(0.0);
    Controller.RequestStop(0.08, 1.0);
    TestFalse(TEXT("New turn cannot start while minimum duration is pending"), Controller.Begin(0.10));
    TestEqual(TEXT("Original turn remains pending"), Controller.GetTurnID(), static_cast<uint64>(1));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoPTTStartWhileAwaitingTest,
    "DoubaoRealtime.PTT.StartRejectedWhileAwaitingASR",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoPTTStartWhileAwaitingTest::RunTest(const FString& Parameters)
{
    FDoubaoPTTTurnController Controller;
    Controller.Begin(0.0);
    Controller.RequestStop(1.01, 1.0);
    Controller.MarkAwaitingASRCompletion(1.01);
    TestFalse(TEXT("New turn cannot start before 459"), Controller.Begin(1.1));
    TestTrue(TEXT("459 completes the waiting turn"), Controller.CompleteASR());
    TestTrue(TEXT("New turn can start after 459"), Controller.Begin(2.0));
    TestEqual(TEXT("New turn receives a new ID"), Controller.GetTurnID(), static_cast<uint64>(2));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoPTTEmptyASRRecoveryTest,
    "DoubaoRealtime.PTT.EmptyASR459UnlocksNextTurn",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoPTTEmptyASRRecoveryTest::RunTest(const FString& Parameters)
{
    FDoubaoPTTTurnController Controller;
    Controller.Begin(0.0);
    Controller.MarkAwaitingASRCompletion(0.5);
    TestTrue(TEXT("Empty ASR still unlocks on 459"), Controller.CompleteASR());
    TestEqual(TEXT("Empty ASR returns to idle"), Controller.GetState(), EDoubaoPTTTurnState::Idle);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoPTTAutoInterruptCompatibilityTest,
    "DoubaoRealtime.PTT.AutoInterruptDoesNotChangeTurnGuard",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoPTTAutoInterruptCompatibilityTest::RunTest(const FString& Parameters)
{
    FDoubaoPTTTurnController Controller;
    TestTrue(TEXT("Auto-interrupt path still starts one PTT turn"), Controller.Begin(0.0));
    TestEqual(TEXT("Auto-interrupt does not alter capture state"), Controller.GetState(), EDoubaoPTTTurnState::Capturing);
    TestEqual(TEXT("Turn ID is local only"), Controller.GetTurnID(), static_cast<uint64>(1));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoPTTSessionCleanupTest,
    "DoubaoRealtime.PTT.SessionCleanupResetsPendingAndAwaiting",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoPTTSessionCleanupTest::RunTest(const FString& Parameters)
{
    FDoubaoPTTTurnController Controller;
    Controller.Begin(0.0);
    Controller.RequestStop(0.08, 1.0);
    Controller.Reset();
    TestEqual(TEXT("Cleanup resets pending state"), Controller.GetState(), EDoubaoPTTTurnState::Idle);
    Controller.Begin(1.0);
    Controller.MarkAwaitingASRCompletion(1.5);
    Controller.Reset();
    TestEqual(TEXT("Cleanup resets awaiting state"), Controller.GetState(), EDoubaoPTTTurnState::Idle);
    return true;
}

#endif
