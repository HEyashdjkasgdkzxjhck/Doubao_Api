#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "VAD/DoubaoVoiceActivityDetector.h"

namespace
{
    TArray<uint8> MakeFrame(int16 Sample)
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

    FDoubaoVoiceActivityDetector MakeDetector()
    {
        FDoubaoVoiceActivityDetector Detector;
        Detector.Configure(FDoubaoVoiceActivityConfig());
        Detector.StartListening();
        return Detector;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoubaoVADSilenceTest,
    "DoubaoRealtime.VAD.SilenceCreatesNoTurn",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDoubaoVADSilenceTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityDetector Detector = MakeDetector();
    const TArray<uint8> Silence = MakeFrame(0);
    bool bStarted = false;
    for (int32 Index = 0; Index < 500; ++Index)
    {
        bStarted |= Detector.ProcessFrame(Silence, false).bSpeechStarted;
    }
    TestFalse(TEXT("Ten seconds of silence creates no turn"), bStarted);
    TestEqual(TEXT("Silence remains Listening"), Detector.GetState(), EDoubaoVoiceActivityState::Listening);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoubaoVADImpulseTest,
    "DoubaoRealtime.VAD.ImpulseBelowConfirmCreatesNoTurn",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDoubaoVADImpulseTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityDetector Detector = MakeDetector();
    const TArray<uint8> Loud = MakeFrame(2000);
    const TArray<uint8> Silence = MakeFrame(0);
    bool bStarted = false;
    for (int32 Index = 0; Index < 3; ++Index) bStarted |= Detector.ProcessFrame(Loud, false).bSpeechStarted;
    for (int32 Index = 0; Index < 20; ++Index) bStarted |= Detector.ProcessFrame(Silence, false).bSpeechStarted;
    TestFalse(TEXT("Three loud frames do not satisfy 120ms confirmation"), bStarted);
    TestEqual(TEXT("Impulse returns to Listening"), Detector.GetState(), EDoubaoVoiceActivityState::Listening);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoubaoVADNormalTurnTest,
    "DoubaoRealtime.VAD.NormalSpeechCreatesExactlyOneTurn",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDoubaoVADNormalTurnTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityDetector Detector = MakeDetector();
    const TArray<uint8> Speech = MakeFrame(1600);
    const TArray<uint8> Silence = MakeFrame(0);
    int32 Starts = 0, Ends = 0;
    for (int32 Index = 0; Index < 15; ++Index) Starts += Detector.ProcessFrame(Silence, false).bSpeechStarted;
    for (int32 Index = 0; Index < 75; ++Index) Starts += Detector.ProcessFrame(Speech, false).bSpeechStarted;
    for (int32 Index = 0; Index < 35; ++Index) Ends += Detector.ProcessFrame(Silence, false).bSpeechEnded;
    TestEqual(TEXT("Normal speech starts one turn"), Starts, 1);
    TestEqual(TEXT("700ms silence ends one turn"), Ends, 1);
    TestEqual(TEXT("Turn awaits ASR after speech end"), Detector.GetState(), EDoubaoVoiceActivityState::AwaitingASRCompletion);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoubaoVADPreRollTest,
    "DoubaoRealtime.VAD.PreRollIsContinuousWithoutDuplicateTriggerFrame",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDoubaoVADPreRollTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityDetector Detector = MakeDetector();
    TArray<TArray<uint8>> Source;
    FDoubaoVoiceActivityFrameResult Start;
    for (int32 Index = 0; Index < 9; ++Index)
    {
        Source.Add(MakeFrame(0));
        Detector.ProcessFrame(Source.Last(), false);
    }
    for (int32 Index = 0; Index < 6; ++Index)
    {
        Source.Add(MakeFrame(static_cast<int16>(1000 + Index)));
        Start = Detector.ProcessFrame(Source.Last(), false);
    }
    TestTrue(TEXT("Sixth speech frame confirms start"), Start.bSpeechStarted);
    TestFalse(TEXT("Trigger frame is owned by PreRoll, not uploaded again"), Start.bUploadCurrentFrame);
    TestEqual(TEXT("300ms PreRoll stores 15 frames"), Start.PreRollFrames, 15);
    TestEqual(TEXT("PreRoll byte count is exact"), Start.PreRollPcm.Num(),
        15 * FDoubaoVoiceActivityDetector::BytesPerFrame);
    for (int32 FrameIndex = 0; FrameIndex < 15; ++FrameIndex)
    {
        TestTrue(FString::Printf(TEXT("PreRoll frame %d matches source exactly"), FrameIndex),
            FMemory::Memcmp(Start.PreRollPcm.GetData() + FrameIndex * FDoubaoVoiceActivityDetector::BytesPerFrame,
                Source[FrameIndex].GetData(), FDoubaoVoiceActivityDetector::BytesPerFrame) == 0);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoubaoVADNaturalPauseTest,
    "DoubaoRealtime.VAD.NaturalPauseDoesNotSplitTurn",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDoubaoVADNaturalPauseTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityDetector Detector = MakeDetector();
    const TArray<uint8> Speech = MakeFrame(1600), Silence = MakeFrame(0);
    int32 Starts = 0, Ends = 0;
    for (int32 Index = 0; Index < 25; ++Index) Starts += Detector.ProcessFrame(Speech, false).bSpeechStarted;
    for (int32 Index = 0; Index < 15; ++Index) Ends += Detector.ProcessFrame(Silence, false).bSpeechEnded;
    for (int32 Index = 0; Index < 35; ++Index) Starts += Detector.ProcessFrame(Speech, false).bSpeechStarted;
    for (int32 Index = 0; Index < 35; ++Index) Ends += Detector.ProcessFrame(Silence, false).bSpeechEnded;
    TestEqual(TEXT("Pause sequence has one start"), Starts, 1);
    TestEqual(TEXT("300ms pause does not end; final 700ms does"), Ends, 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoubaoVADSpeechEndBoundaryTest,
    "DoubaoRealtime.VAD.SpeechEndRequires700ms",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDoubaoVADSpeechEndBoundaryTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityDetector Detector = MakeDetector();
    const TArray<uint8> Speech = MakeFrame(1600), Silence = MakeFrame(0);
    for (int32 Index = 0; Index < 10; ++Index) Detector.ProcessFrame(Speech, false);
    bool bEndedEarly = false;
    for (int32 Index = 0; Index < 34; ++Index) bEndedEarly |= Detector.ProcessFrame(Silence, false).bSpeechEnded;
    TestFalse(TEXT("680ms silence does not end"), bEndedEarly);
    TestTrue(TEXT("700ms silence ends"), Detector.ProcessFrame(Silence, false).bSpeechEnded);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoubaoVADAwaitingGuardTest,
    "DoubaoRealtime.VAD.AwaitingASRBlocksNewTurnUntil459",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDoubaoVADAwaitingGuardTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityDetector Detector = MakeDetector();
    const TArray<uint8> Speech = MakeFrame(1600), Silence = MakeFrame(0);
    for (int32 Index = 0; Index < 10; ++Index) Detector.ProcessFrame(Speech, false);
    for (int32 Index = 0; Index < 35; ++Index) Detector.ProcessFrame(Silence, false);
    bool bStartedWhileAwaiting = false;
    for (int32 Index = 0; Index < 20; ++Index)
        bStartedWhileAwaiting |= Detector.ProcessFrame(Speech, false).bSpeechStarted;
    TestFalse(TEXT("Speech cannot start while awaiting 459"), bStartedWhileAwaiting);
    Detector.CompleteASR();
    bool bStartedAfter459 = false;
    for (int32 Index = 0; Index < 6; ++Index)
        bStartedAfter459 |= Detector.ProcessFrame(Speech, false).bSpeechStarted;
    TestTrue(TEXT("Speech can start after 459 restores Listening"), bStartedAfter459);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoubaoVADTTSGuardTest,
    "DoubaoRealtime.VAD.TTSPlaybackSuppressesSpeechStart",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDoubaoVADTTSGuardTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityDetector Detector = MakeDetector();
    const TArray<uint8> Speech = MakeFrame(1600);
    bool bSuppressedStart = false, bSuppressionObserved = false;
    for (int32 Index = 0; Index < 20; ++Index)
    {
        const FDoubaoVoiceActivityFrameResult Result = Detector.ProcessFrame(Speech, true);
        bSuppressedStart |= Result.bSpeechStarted;
        bSuppressionObserved |= Result.bSpeechSuppressed;
    }
    TestFalse(TEXT("TTS-active speech does not start"), bSuppressedStart);
    TestTrue(TEXT("Suppression is observable"), bSuppressionObserved);
    bool bStartedAfterTTS = false;
    for (int32 Index = 0; Index < 6; ++Index)
        bStartedAfterTTS |= Detector.ProcessFrame(Speech, false).bSpeechStarted;
    TestTrue(TEXT("Speech starts after TTS suppression clears"), bStartedAfterTTS);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoubaoVADLifecycleTest,
    "DoubaoRealtime.VAD.SessionRefreshAndDisconnectResetState",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDoubaoVADLifecycleTest::RunTest(const FString& Parameters)
{
    FDoubaoVoiceActivityDetector Detector = MakeDetector();
    Detector.ProcessFrame(MakeFrame(1600), false);
    Detector.Disable();
    TestEqual(TEXT("Disconnect disables VAD"), Detector.GetState(), EDoubaoVoiceActivityState::Disabled);
    TestEqual(TEXT("Disconnect clears PreRoll"), Detector.GetPreRollFramesStored(), 0);
    Detector.StartListening();
    TestEqual(TEXT("New Event150 restores Listening"), Detector.GetState(), EDoubaoVoiceActivityState::Listening);
    TestEqual(TEXT("Refresh has no ghost PreRoll"), Detector.GetPreRollFramesStored(), 0);
    return true;
}

#endif
