#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Audio/DoubaoStreamingAudioPlayer.h"
#include "VAD/DoubaoVoiceActivityDetector.h"

namespace
{
    TArray<uint8> MakeBargeFrame(int16 Sample)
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

    FDoubaoVoiceActivityDetector MakeBargeDetector()
    {
        FDoubaoVoiceActivityDetector Detector;
        Detector.Configure(FDoubaoVoiceActivityConfig());
        Detector.StartListening();
        return Detector;
    }
}

#define DOUBAO_BARGE_TEST(ClassName, TestName) \
    IMPLEMENT_SIMPLE_AUTOMATION_TEST(ClassName, "DoubaoRealtime.BargeIn." TestName, \
        EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

DOUBAO_BARGE_TEST(FDoubaoBargeSilenceTest, "SilenceDoesNotInterrupt")
bool FDoubaoBargeSilenceTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityDetector Detector = MakeBargeDetector();
    int32 Starts = 0;
    for (int32 Index = 0; Index < 100; ++Index)
        Starts += Detector.ProcessFrame(MakeBargeFrame(0), false, true).bBargeInConfirmed;
    TestEqual(TEXT("TTS-time silence creates no Barge-in"), Starts, 0);
    return true;
}

DOUBAO_BARGE_TEST(FDoubaoBargeImpulseTest, "NoiseBelow200msDoesNotInterrupt")
bool FDoubaoBargeImpulseTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityDetector Detector = MakeBargeDetector();
    bool bConfirmed = false;
    for (int32 Index = 0; Index < 5; ++Index)
        bConfirmed |= Detector.ProcessFrame(MakeBargeFrame(1000), false, true).bBargeInConfirmed;
    const FDoubaoVoiceActivityFrameResult Cancel = Detector.ProcessFrame(MakeBargeFrame(0), false, true);
    TestFalse(TEXT("100ms noise does not confirm"), bConfirmed);
    TestTrue(TEXT("Short candidate is cancelled"), Cancel.bBargeInCandidateCancelled);
    return true;
}

DOUBAO_BARGE_TEST(FDoubaoBargeConfirmTest, "SpeechConfirmsAt200ms")
bool FDoubaoBargeConfirmTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityDetector Detector = MakeBargeDetector();
    FDoubaoVoiceActivityFrameResult Result;
    for (int32 Index = 0; Index < 10; ++Index)
        Result = Detector.ProcessFrame(MakeBargeFrame(1000), false, true);
    TestTrue(TEXT("200ms speech confirms Barge-in"), Result.bBargeInConfirmed);
    TestEqual(TEXT("Confirmed duration is exact"), Result.ConfirmedMs, 200);
    return true;
}

DOUBAO_BARGE_TEST(FDoubaoBargeStrictThresholdTest, "UsesHigherThresholdThanNormalVAD")
bool FDoubaoBargeStrictThresholdTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityDetector Detector = MakeBargeDetector();
    bool bConfirmed = false;
    for (int32 Index = 0; Index < 20; ++Index)
        bConfirmed |= Detector.ProcessFrame(MakeBargeFrame(350), false, true).bBargeInConfirmed;
    TestFalse(TEXT("RMS between normal and Barge-in thresholds is rejected"), bConfirmed);
    return true;
}

DOUBAO_BARGE_TEST(FDoubaoBargePreRollTest, "PreRollContainsTriggerFrames")
bool FDoubaoBargePreRollTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityDetector Detector = MakeBargeDetector();
    TArray<TArray<uint8>> Source;
    FDoubaoVoiceActivityFrameResult Result;
    for (int32 Index = 0; Index < 5; ++Index)
    {
        Source.Add(MakeBargeFrame(0));
        Detector.ProcessFrame(Source.Last(), false, true);
    }
    for (int32 Index = 0; Index < 10; ++Index)
    {
        Source.Add(MakeBargeFrame(static_cast<int16>(1000 + Index)));
        Result = Detector.ProcessFrame(Source.Last(), false, true);
    }
    TestTrue(TEXT("Barge-in confirms"), Result.bBargeInConfirmed);
    TestEqual(TEXT("Full 300ms PreRoll is retained"), Result.PreRollFrames, 15);
    for (int32 Index = 0; Index < Source.Num(); ++Index)
    {
        TestTrue(FString::Printf(TEXT("PreRoll frame %d is continuous"), Index),
            FMemory::Memcmp(Result.PreRollPcm.GetData() + Index * FDoubaoVoiceActivityDetector::BytesPerFrame,
                Source[Index].GetData(), FDoubaoVoiceActivityDetector::BytesPerFrame) == 0);
    }
    return true;
}

DOUBAO_BARGE_TEST(FDoubaoBargeDuplicateFrameTest, "TriggerFrameIsNotUploadedTwice")
bool FDoubaoBargeDuplicateFrameTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityDetector Detector = MakeBargeDetector();
    FDoubaoVoiceActivityFrameResult Result;
    for (int32 Index = 0; Index < 10; ++Index)
        Result = Detector.ProcessFrame(MakeBargeFrame(1000), false, true);
    TestTrue(TEXT("Confirmed frame belongs to PreRoll"), Result.bBargeInConfirmed);
    TestFalse(TEXT("Confirmed frame is not also realtime upload"), Result.bUploadCurrentFrame);
    TestTrue(TEXT("Next frame is realtime upload"),
        Detector.ProcessFrame(MakeBargeFrame(1000), false, true).bUploadCurrentFrame);
    return true;
}

DOUBAO_BARGE_TEST(FDoubaoBargeSpeechEndTest, "TurnEndsAfter700msSilence")
bool FDoubaoBargeSpeechEndTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityDetector Detector = MakeBargeDetector();
    for (int32 Index = 0; Index < 20; ++Index)
        Detector.ProcessFrame(MakeBargeFrame(1000), false, true);
    bool bEnded = false;
    for (int32 Index = 0; Index < 34; ++Index)
        bEnded |= Detector.ProcessFrame(MakeBargeFrame(0), false, true).bSpeechEnded;
    TestFalse(TEXT("680ms does not end"), bEnded);
    TestTrue(TEXT("700ms ends Barge-in Turn"),
        Detector.ProcessFrame(MakeBargeFrame(0), false, true).bSpeechEnded);
    return true;
}

DOUBAO_BARGE_TEST(FDoubaoBargeSingleCommitTest, "OneConfirmationPerTurn")
bool FDoubaoBargeSingleCommitTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityDetector Detector = MakeBargeDetector();
    int32 Confirmations = 0;
    for (int32 Index = 0; Index < 40; ++Index)
        Confirmations += Detector.ProcessFrame(MakeBargeFrame(1000), false, true).bBargeInConfirmed;
    TestEqual(TEXT("Continuous speech confirms exactly once"), Confirmations, 1);
    return true;
}

DOUBAO_BARGE_TEST(FDoubaoBargeLocalTailTest, "LocalPlaybackOnlyStillUsesBargeProfile")
bool FDoubaoBargeLocalTailTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityDetector Detector = MakeBargeDetector();
    bool bConfirmed = false;
    for (int32 Index = 0; Index < 10; ++Index)
        bConfirmed |= Detector.ProcessFrame(MakeBargeFrame(1000), false, true).bBargeInConfirmed;
    TestTrue(TEXT("Local playback-only profile can confirm"), bConfirmed);
    return true;
}

DOUBAO_BARGE_TEST(FDoubaoBargeDisabledTest, "DisabledRestoresSuppression")
bool FDoubaoBargeDisabledTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityDetector Detector = MakeBargeDetector();
    bool bStarted = false;
    for (int32 Index = 0; Index < 20; ++Index)
        bStarted |= Detector.ProcessFrame(MakeBargeFrame(1000), true, false).bSpeechStarted;
    TestFalse(TEXT("Suppressed TTS speech creates no Turn"), bStarted);
    return true;
}

DOUBAO_BARGE_TEST(FDoubaoBargeAwaitingTest, "Awaiting459BlocksBargeIn")
bool FDoubaoBargeAwaitingTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityDetector Detector = MakeBargeDetector();
    for (int32 Index = 0; Index < 10; ++Index)
        Detector.ProcessFrame(MakeBargeFrame(1000), false, true);
    for (int32 Index = 0; Index < 35; ++Index)
        Detector.ProcessFrame(MakeBargeFrame(0), false, true);
    bool bSecondStart = false;
    for (int32 Index = 0; Index < 20; ++Index)
        bSecondStart |= Detector.ProcessFrame(MakeBargeFrame(1000), false, true).bSpeechStarted;
    TestFalse(TEXT("Awaiting ASR completion blocks another Barge-in"), bSecondStart);
    return true;
}

DOUBAO_BARGE_TEST(FDoubaoBargeRetryTest, "CancelledCandidateCanRetry")
bool FDoubaoBargeRetryTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityDetector Detector = MakeBargeDetector();
    for (int32 Index = 0; Index < 5; ++Index)
        Detector.ProcessFrame(MakeBargeFrame(1000), false, true);
    Detector.ProcessFrame(MakeBargeFrame(0), false, true);
    bool bConfirmed = false;
    for (int32 Index = 0; Index < 10; ++Index)
        bConfirmed |= Detector.ProcessFrame(MakeBargeFrame(1000), false, true).bBargeInConfirmed;
    TestTrue(TEXT("A cancelled candidate does not poison the next attempt"), bConfirmed);
    return true;
}

DOUBAO_BARGE_TEST(FDoubaoBargeClampTest, "ConfigurationClampsSafely")
bool FDoubaoBargeClampTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityConfig Config;
    Config.BargeInStartRmsThreshold = 1.0f;
    Config.BargeInConfirmMs = 1;
    FDoubaoVoiceActivityDetector Detector;
    Detector.Configure(Config);
    TestEqual(TEXT("Barge threshold clamps to maximum"), Detector.GetConfig().BargeInStartRmsThreshold, 0.1f);
    TestEqual(TEXT("Barge confirm clamps to minimum"), Detector.GetConfig().BargeInConfirmMs, 100);
    return true;
}

DOUBAO_BARGE_TEST(FDoubaoBargeLateReplyTest, "InterruptedReplyLateEventsAreRejected")
bool FDoubaoBargeLateReplyTest::RunTest(const FString& Parameters)
{
    FDoubaoResponsePlaybackState State;
    State.BeginResponse(TEXT("question-old"), TEXT("reply-old"));
    State.UpdateLocalPlayback(true, 4096);
    State.ResetAfterInterrupt();
    TestFalse(TEXT("Late old start is rejected"), State.BeginResponse(TEXT("question-old"), TEXT("reply-old")));
    TestFalse(TEXT("Late old control event is rejected"),
        State.ShouldAcceptControlEvent(TEXT("question-old"), TEXT("reply-old")));
    TestFalse(TEXT("Late old PCM is rejected"), State.ShouldAcceptAudio());
    return true;
}

DOUBAO_BARGE_TEST(FDoubaoBargeNewReplyTest, "NewReplyPlaybackIsAccepted")
bool FDoubaoBargeNewReplyTest::RunTest(const FString& Parameters)
{
    FDoubaoResponsePlaybackState State;
    State.BeginResponse(TEXT("question-old"), TEXT("reply-old"));
    State.ResetAfterInterrupt();
    TestTrue(TEXT("New reply starts"), State.BeginResponse(TEXT("question-new"), TEXT("reply-new")));
    TestTrue(TEXT("New reply PCM is accepted"), State.ShouldAcceptAudio());
    TestTrue(TEXT("New reply control events are accepted"),
        State.ShouldAcceptControlEvent(TEXT("question-new"), TEXT("reply-new")));
    TestFalse(TEXT("Late old control remains rejected after new start"),
        State.ShouldAcceptControlEvent(TEXT("question-old"), TEXT("reply-old")));
    return true;
}

DOUBAO_BARGE_TEST(FDoubaoBargeNormalRegressionTest, "NormalVoiceActivityThresholdUnchanged")
bool FDoubaoBargeNormalRegressionTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityDetector Detector = MakeBargeDetector();
    bool bStarted = false;
    for (int32 Index = 0; Index < 6; ++Index)
        bStarted |= Detector.ProcessFrame(MakeBargeFrame(350), false, false).bSpeechStarted;
    TestTrue(TEXT("Normal VAD still starts at its lower 120ms profile"), bStarted);
    return true;
}

#undef DOUBAO_BARGE_TEST

#endif
