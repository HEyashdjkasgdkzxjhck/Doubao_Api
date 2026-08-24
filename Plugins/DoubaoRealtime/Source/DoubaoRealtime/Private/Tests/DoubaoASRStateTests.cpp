#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "ASR/DoubaoASRState.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoASRFinalTextPriorityTest,
    "DoubaoRealtime.ASR.CompletedUsesFinalText",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoASRFinalTextPriorityTest::RunTest(const FString& Parameters)
{
    FDoubaoASRState State;
    State.Begin(TEXT("q-1"));
    State.Observe(TEXT("q-1"), TEXT("你好"), true);
    State.Observe(TEXT("q-1"), TEXT("你好帮我查一下"), true);
    State.Observe(TEXT("q-1"), TEXT("你好帮我查一下报警"), false);

    FDoubaoASRResult Completed;
    bool bUsedFinal = false;
    TestTrue(TEXT("ASR completes once"), State.Complete(Completed, bUsedFinal));
    TestEqual(TEXT("Final text has priority"), Completed.Text, FString(TEXT("你好帮我查一下报警")));
    TestFalse(TEXT("Completed result is not interim"), Completed.bIsInterim);
    TestTrue(TEXT("Final candidate was used"), bUsedFinal);
    TestEqual(TEXT("Question ID is preserved"), Completed.QuestionID, FString(TEXT("q-1")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoASRInterimFallbackTest,
    "DoubaoRealtime.ASR.CompletedFallsBackToLatestInterim",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoASRInterimFallbackTest::RunTest(const FString& Parameters)
{
    FDoubaoASRState State;
    State.Begin(TEXT("q-2"));
    State.Observe(TEXT("q-2"), TEXT("帮我"), true);
    State.Observe(TEXT("q-2"), TEXT("帮我查天气"), true);

    FDoubaoASRResult Completed;
    bool bUsedFinal = true;
    TestTrue(TEXT("ASR completes with interim fallback"), State.Complete(Completed, bUsedFinal));
    TestEqual(TEXT("Latest interim is used"), Completed.Text, FString(TEXT("帮我查天气")));
    TestFalse(TEXT("Interim fallback is reported as final"), Completed.bIsInterim);
    TestFalse(TEXT("Final candidate was not used"), bUsedFinal);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoASRDoesNotConcatenateTest,
    "DoubaoRealtime.ASR.KeepsLatestRevisionOnly",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoASRDoesNotConcatenateTest::RunTest(const FString& Parameters)
{
    FDoubaoASRState State;
    State.Observe(TEXT("q-3"), TEXT("你好"), true);
    State.Observe(TEXT("q-3"), TEXT("你好世界"), true);
    State.Observe(TEXT("q-3"), TEXT("你好世界今天"), true);

    FDoubaoASRResult Completed;
    bool bUsedFinal = false;
    State.Complete(Completed, bUsedFinal);
    TestEqual(TEXT("ASR revisions are not concatenated"), Completed.Text, FString(TEXT("你好世界今天")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoASREmptyCompletionTest,
    "DoubaoRealtime.ASR.EmptyEndedStillCompletes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoASREmptyCompletionTest::RunTest(const FString& Parameters)
{
    FDoubaoASRState State;
    State.Begin(TEXT("q-empty"));

    FDoubaoASRResult Completed;
    bool bUsedFinal = true;
    TestTrue(TEXT("Empty ASR still completes"), State.Complete(Completed, bUsedFinal));
    TestEqual(TEXT("Empty ASR text is preserved"), Completed.Text, FString());
    TestEqual(TEXT("Empty ASR question ID is preserved"), Completed.QuestionID, FString(TEXT("q-empty")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoASRMultipleRoundsTest,
    "DoubaoRealtime.ASR.SeparateQuestionRounds",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoASRMultipleRoundsTest::RunTest(const FString& Parameters)
{
    FDoubaoASRState State;
    State.Begin(TEXT("q-1"));
    State.Observe(TEXT("q-1"), TEXT("第一句话"), false);

    FDoubaoASRResult First;
    bool bUsedFinal = false;
    State.Complete(First, bUsedFinal);

    State.Begin(TEXT("q-2"));
    State.Observe(TEXT("q-2"), TEXT("第二句话"), false);
    FDoubaoASRResult Second;
    State.Complete(Second, bUsedFinal);

    TestEqual(TEXT("First round is isolated"), First.Text, FString(TEXT("第一句话")));
    TestEqual(TEXT("Second round is isolated"), Second.Text, FString(TEXT("第二句话")));
    TestEqual(TEXT("Second question ID is current"), Second.QuestionID, FString(TEXT("q-2")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoASRDuplicateEndedTest,
    "DoubaoRealtime.ASR.DuplicateEndedBroadcastGuard",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoASRDuplicateEndedTest::RunTest(const FString& Parameters)
{
    FDoubaoASRState State;
    State.Begin(TEXT("q-duplicate"));
    State.Observe(TEXT("q-duplicate"), TEXT("只应完成一次"), false);

    FDoubaoASRResult First;
    FDoubaoASRResult Second;
    bool bUsedFinal = false;
    TestTrue(TEXT("First ASR ended is accepted"), State.Complete(First, bUsedFinal));
    TestFalse(TEXT("Duplicate ASR ended is ignored"), State.Complete(Second, bUsedFinal));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoASRSessionClearTest,
    "DoubaoRealtime.ASR.SessionClearRemovesPreviousText",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoASRSessionClearTest::RunTest(const FString& Parameters)
{
    FDoubaoASRState State;
    State.Begin(TEXT("q-old"));
    State.Observe(TEXT("q-old"), TEXT("旧语句"), true);
    State.Clear();

    State.Begin(TEXT("q-new"));
    FDoubaoASRResult Completed;
    bool bUsedFinal = false;
    State.Complete(Completed, bUsedFinal);
    TestEqual(TEXT("Old text does not cross session state"), Completed.Text, FString());
    TestEqual(TEXT("New question ID is used"), Completed.QuestionID, FString(TEXT("q-new")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoASRNoStartEndedTest,
    "DoubaoRealtime.ASR.EndedWithoutStartStillCompletes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoASRNoStartEndedTest::RunTest(const FString& Parameters)
{
    FDoubaoASRState State;
    FDoubaoASRResult Completed;
    bool bUsedFinal = true;
    TestTrue(TEXT("ASR ended without ASR info is tolerated"), State.Complete(Completed, bUsedFinal));
    TestEqual(TEXT("No-start completion is empty"), Completed.Text, FString());
    TestFalse(TEXT("No-start completion has no final candidate"), bUsedFinal);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoASRTurnResetAfterCompletedTest,
    "DoubaoRealtime.ASR.BeginTurnClearsCompletionGuard",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoASRTurnResetAfterCompletedTest::RunTest(const FString& Parameters)
{
    FDoubaoASRState State;
    State.BeginTurn(1);
    State.Begin(TEXT("q-1"));
    State.Observe(TEXT("q-1"), TEXT("有效文本"), false);
    FDoubaoASRResult Result;
    bool bUsedFinal = false;
    TestTrue(TEXT("Turn 1 first 459 completes"), State.Complete(Result, bUsedFinal));
    TestFalse(TEXT("Turn 1 duplicate 459 is rejected"), State.Complete(Result, bUsedFinal));

    State.BeginTurn(2);
    TestEqual(TEXT("Turn ID advances"), State.GetCurrentTurnID(), static_cast<uint64>(2));
    TestFalse(TEXT("Completion guard resets"), State.bCompletionEmitted);
    TestTrue(TEXT("Previous question is cleared"), State.CurrentQuestionID.IsEmpty());
    TestTrue(TEXT("Previous text is cleared"), State.LatestASRText.IsEmpty());
    TestTrue(TEXT("Empty 451 plus 459 completes new turn"), State.Complete(Result, bUsedFinal));
    TestTrue(TEXT("Empty turn result remains empty"), Result.Text.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoASRTurnWithoutServerStartTest,
    "DoubaoRealtime.ASR.BeginTurn459Without450CompletesOnce",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoASRTurnWithoutServerStartTest::RunTest(const FString& Parameters)
{
    FDoubaoASRState State;
    State.BeginTurn(3);
    FDoubaoASRResult First;
    FDoubaoASRResult Duplicate;
    bool bUsedFinal = false;
    TestTrue(TEXT("First 459 without 450 or 451 completes"), State.Complete(First, bUsedFinal));
    TestFalse(TEXT("Second 459 in same turn is duplicate"), State.Complete(Duplicate, bUsedFinal));
    return true;
}

#endif
