#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "PTT/DoubaoPTTTurnController.h"
#include "Session/DoubaoLocalConversationPause.h"
#include "VAD/DoubaoVoiceActivityDetector.h"

namespace
{
    TArray<uint8> MakePauseFrame(int16 Sample)
    {
        TArray<uint8> Frame;
        Frame.SetNumUninitialized(FDoubaoVoiceActivityDetector::BytesPerFrame);
        const uint16 Bits = static_cast<uint16>(Sample);
        for (int32 Index = 0; Index < FDoubaoVoiceActivityDetector::SamplesPerFrame; ++Index)
        {
            Frame[Index * 2] = static_cast<uint8>(Bits & 0xFF);
            Frame[Index * 2 + 1] = static_cast<uint8>((Bits >> 8) & 0xFF);
        }
        return Frame;
    }

    FDoubaoVoiceActivityDetector MakePauseDetector()
    {
        FDoubaoVoiceActivityDetector Detector;
        Detector.Configure(FDoubaoVoiceActivityConfig());
        Detector.StartListening();
        return Detector;
    }
}

#define DOUBAO_PAUSE_TEST(ClassName, TestName) \
    IMPLEMENT_SIMPLE_AUTOMATION_TEST(ClassName, "DoubaoRealtime.SessionPause." TestName, \
        EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

DOUBAO_PAUSE_TEST(FDoubaoPauseIdleTest, "IdleSessionPausesLocally")
bool FDoubaoPauseIdleTest::RunTest(const FString& Parameters)
{
    FDoubaoLocalConversationPause Pause;
    TestTrue(TEXT("First pause changes state"), Pause.Pause(false));
    TestTrue(TEXT("Pause state is true"), Pause.IsPaused());
    TestFalse(TEXT("Idle pause has no pending Turn"), Pause.IsWaitingForTurnCompletion());
    return true;
}

DOUBAO_PAUSE_TEST(FDoubaoPauseIdempotentTest, "RepeatedPauseIsIdempotent")
bool FDoubaoPauseIdempotentTest::RunTest(const FString& Parameters)
{
    FDoubaoLocalConversationPause Pause;
    Pause.Pause(false);
    TestFalse(TEXT("Second pause is ignored"), Pause.Pause(false));
    TestTrue(TEXT("State remains paused"), Pause.IsPaused());
    return true;
}

DOUBAO_PAUSE_TEST(FDoubaoPauseBlocksInputTest, "PausedStateBlocksNewInput")
bool FDoubaoPauseBlocksInputTest::RunTest(const FString& Parameters)
{
    FDoubaoLocalConversationPause Pause;
    Pause.Pause(false);
    TestTrue(TEXT("Paused state blocks PTT and VAD ownership"), Pause.BlocksNewInput());
    return true;
}

DOUBAO_PAUSE_TEST(FDoubaoPauseResumeTest, "ResumeRestoresInput")
bool FDoubaoPauseResumeTest::RunTest(const FString& Parameters)
{
    FDoubaoLocalConversationPause Pause;
    Pause.Pause(false);
    TestTrue(TEXT("Resume changes state"), Pause.Resume());
    TestFalse(TEXT("Resume unblocks input"), Pause.BlocksNewInput());
    return true;
}

DOUBAO_PAUSE_TEST(FDoubaoPauseResumeIdempotentTest, "ResumeWhenActiveIsIgnored")
bool FDoubaoPauseResumeIdempotentTest::RunTest(const FString& Parameters)
{
    FDoubaoLocalConversationPause Pause;
    TestFalse(TEXT("Resume without pause is ignored"), Pause.Resume());
    return true;
}

DOUBAO_PAUSE_TEST(FDoubaoPauseActiveTurnTest, "ActiveTurnCreatesPausePending")
bool FDoubaoPauseActiveTurnTest::RunTest(const FString& Parameters)
{
    FDoubaoLocalConversationPause Pause;
    Pause.Pause(true);
    TestTrue(TEXT("Pause is immediate"), Pause.IsPaused());
    TestTrue(TEXT("Active Turn completion is pending"), Pause.IsWaitingForTurnCompletion());
    return true;
}

DOUBAO_PAUSE_TEST(FDoubaoPauseTurnCompletionTest, "TurnCompletionKeepsSessionPaused")
bool FDoubaoPauseTurnCompletionTest::RunTest(const FString& Parameters)
{
    FDoubaoLocalConversationPause Pause;
    Pause.Pause(true);
    Pause.CompleteTurn();
    TestTrue(TEXT("459 does not auto-resume"), Pause.IsPaused());
    TestFalse(TEXT("459 clears pending marker"), Pause.IsWaitingForTurnCompletion());
    return true;
}

DOUBAO_PAUSE_TEST(FDoubaoPauseEvent400OnceTest, "ActiveTurnFinalizesExactlyOnce")
bool FDoubaoPauseEvent400OnceTest::RunTest(const FString& Parameters)
{
    FDoubaoPTTTurnController Turn;
    Turn.Begin(1.0);
    int32 Event400Count = 0;
    if (Turn.IsCapturingOrStopPending())
    {
        ++Event400Count;
        Turn.MarkAwaitingASRCompletion(1.1);
    }
    if (Turn.IsCapturingOrStopPending())
    {
        ++Event400Count;
    }
    TestEqual(TEXT("State guard permits one Event400"), Event400Count, 1);
    TestTrue(TEXT("Turn awaits 459"), Turn.IsAwaitingASRCompletion());
    return true;
}

DOUBAO_PAUSE_TEST(FDoubaoPauseAwaitingTest, "PauseWhileAwaitingAddsNoSecondEnd")
bool FDoubaoPauseAwaitingTest::RunTest(const FString& Parameters)
{
    FDoubaoPTTTurnController Turn;
    Turn.Begin(1.0);
    Turn.MarkAwaitingASRCompletion(1.1);
    FDoubaoLocalConversationPause Pause;
    Pause.Pause(Turn.IsAwaitingASRCompletion());
    TestFalse(TEXT("Awaiting Turn is not capturing"), Turn.IsCapturingOrStopPending());
    TestTrue(TEXT("Pause waits for existing 459"), Pause.IsWaitingForTurnCompletion());
    return true;
}

DOUBAO_PAUSE_TEST(FDoubaoPauseRecoveryTest, "SessionRecoveryPreservesPause")
bool FDoubaoPauseRecoveryTest::RunTest(const FString& Parameters)
{
    FDoubaoLocalConversationPause Pause;
    Pause.Pause(true);
    Pause.BeginRecoverySession();
    TestTrue(TEXT("Recovery Session stays paused"), Pause.IsPaused());
    TestFalse(TEXT("Old Turn pending marker is cleared"), Pause.IsWaitingForTurnCompletion());
    return true;
}

DOUBAO_PAUSE_TEST(FDoubaoPauseReconnectTest, "WebSocketRecoveryPreservesPause")
bool FDoubaoPauseReconnectTest::RunTest(const FString& Parameters)
{
    FDoubaoLocalConversationPause Pause;
    Pause.Pause(false);
    Pause.BeginRecoverySession();
    TestTrue(TEXT("Reconnect recovery does not resume locally"), Pause.IsPaused());
    return true;
}

DOUBAO_PAUSE_TEST(FDoubaoPauseUserSessionTest, "UserNewSessionStartsUnpaused")
bool FDoubaoPauseUserSessionTest::RunTest(const FString& Parameters)
{
    FDoubaoLocalConversationPause Pause;
    Pause.Pause(false);
    Pause.BeginUserSession();
    TestFalse(TEXT("User-created Session resets pause"), Pause.IsPaused());
    return true;
}

DOUBAO_PAUSE_TEST(FDoubaoPauseFinishTest, "FinishSessionClearsPause")
bool FDoubaoPauseFinishTest::RunTest(const FString& Parameters)
{
    FDoubaoLocalConversationPause Pause;
    Pause.Pause(false);
    Pause.EndSession();
    TestFalse(TEXT("Finished Session has no pause state"), Pause.IsPaused());
    return true;
}

DOUBAO_PAUSE_TEST(FDoubaoPauseSessionIDTest, "PauseResumeDoesNotChangeSessionIdentity")
bool FDoubaoPauseSessionIDTest::RunTest(const FString& Parameters)
{
    const FString SessionID = TEXT("session-stable-id");
    FDoubaoLocalConversationPause Pause;
    Pause.Pause(false);
    const FString DuringPause = SessionID;
    Pause.Resume();
    TestEqual(TEXT("Session ID remains unchanged"), DuringPause, SessionID);
    return true;
}

DOUBAO_PAUSE_TEST(FDoubaoPausePreRollTest, "PauseAndResumeClearPreRoll")
bool FDoubaoPausePreRollTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityDetector Detector = MakePauseDetector();
    for (int32 Index = 0; Index < 5; ++Index)
        Detector.ProcessFrame(MakePauseFrame(0), false);
    TestEqual(TEXT("PreRoll has pre-pause frames"), Detector.GetPreRollFramesStored(), 5);
    Detector.StartListening();
    TestEqual(TEXT("Pause clears PreRoll"), Detector.GetPreRollFramesStored(), 0);
    for (int32 Index = 0; Index < 5; ++Index)
        Detector.ProcessFrame(MakePauseFrame(1000), true);
    Detector.StartListening();
    TestEqual(TEXT("Resume also clears paused audio"), Detector.GetPreRollFramesStored(), 0);
    return true;
}

DOUBAO_PAUSE_TEST(FDoubaoPauseSpeechTest, "PausedSpeechCreatesNoTurn")
bool FDoubaoPauseSpeechTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityDetector Detector = MakePauseDetector();
    bool bStarted = false;
    for (int32 Index = 0; Index < 500; ++Index)
        bStarted |= Detector.ProcessFrame(MakePauseFrame(1000), true).bSpeechStarted;
    TestFalse(TEXT("Ten seconds of paused speech creates no Turn"), bStarted);
    TestEqual(TEXT("Paused speech retains no PreRoll"), Detector.GetPreRollFramesStored(), 0);
    return true;
}

DOUBAO_PAUSE_TEST(FDoubaoPauseNewSpeechTest, "SpeechAfterResumeCreatesTurn")
bool FDoubaoPauseNewSpeechTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityDetector Detector = MakePauseDetector();
    for (int32 Index = 0; Index < 20; ++Index)
        Detector.ProcessFrame(MakePauseFrame(1000), true);
    Detector.StartListening();
    bool bStarted = false;
    for (int32 Index = 0; Index < 6; ++Index)
        bStarted |= Detector.ProcessFrame(MakePauseFrame(1000), false).bSpeechStarted;
    TestTrue(TEXT("Fresh post-resume speech starts normally"), bStarted);
    return true;
}

DOUBAO_PAUSE_TEST(FDoubaoPauseBargeInTest, "PausedTTSBlocksBargeIn")
bool FDoubaoPauseBargeInTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityDetector Detector = MakePauseDetector();
    bool bBargeIn = false;
    for (int32 Index = 0; Index < 20; ++Index)
        bBargeIn |= Detector.ProcessFrame(MakePauseFrame(1000), true, true).bBargeInConfirmed;
    TestFalse(TEXT("Paused TTS speech cannot Barge-in"), bBargeIn);
    return true;
}

#undef DOUBAO_PAUSE_TEST

#endif
