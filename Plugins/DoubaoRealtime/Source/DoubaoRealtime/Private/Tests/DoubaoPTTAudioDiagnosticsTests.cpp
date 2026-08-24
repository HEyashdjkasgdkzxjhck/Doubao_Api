#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "PTT/DoubaoPTTAudioDiagnostics.h"

namespace
{
    TArray<uint8> MakePcmPacket(int16 Sample)
    {
        TArray<uint8> Bytes;
        Bytes.SetNumUninitialized(640);
        const uint16 Raw = static_cast<uint16>(Sample);
        for (int32 Index = 0; Index < 320; ++Index)
        {
            Bytes[Index * 2] = static_cast<uint8>(Raw & 0xFF);
            Bytes[Index * 2 + 1] = static_cast<uint8>((Raw >> 8) & 0xFF);
        }
        return Bytes;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoPTTDiagnosticsSilenceTest,
    "DoubaoRealtime.Diagnostics.Audio.Silence",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoPTTDiagnosticsSilenceTest::RunTest(const FString& Parameters)
{
    FDoubaoPTTAudioDiagnostics Diagnostics;
    Diagnostics.BeginTurn(1, 10.0);
    Diagnostics.AnalyzePcm16Le(MakePcmPacket(0), 10.1);
    TestEqual(TEXT("Silence peak"), Diagnostics.PeakAmplitude, 0.0);
    TestEqual(TEXT("Silence RMS"), Diagnostics.GetRmsAmplitude(), 0.0);
    TestEqual(TEXT("Silence active ratio"), Diagnostics.GetActiveRatio(), 0.0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoPTTDiagnosticsLowNoiseTest,
    "DoubaoRealtime.Diagnostics.Audio.LowNoise",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoPTTDiagnosticsLowNoiseTest::RunTest(const FString& Parameters)
{
    FDoubaoPTTAudioDiagnostics Diagnostics;
    Diagnostics.BeginTurn(1, 10.0);
    Diagnostics.AnalyzePcm16Le(MakePcmPacket(100), 10.1);
    TestTrue(TEXT("Low noise RMS is below diagnostic threshold"),
        Diagnostics.GetRmsAmplitude() < FDoubaoPTTAudioDiagnostics::ActiveRmsThreshold);
    TestEqual(TEXT("Low noise is not energy-active"), Diagnostics.GetActiveRatio(), 0.0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoPTTDiagnosticsActiveTest,
    "DoubaoRealtime.Diagnostics.Audio.SyntheticActive",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoPTTDiagnosticsActiveTest::RunTest(const FString& Parameters)
{
    FDoubaoPTTAudioDiagnostics Diagnostics;
    Diagnostics.BeginTurn(1, 10.0);
    Diagnostics.AnalyzePcm16Le(MakePcmPacket(16384), 10.1);
    TestTrue(TEXT("Synthetic active RMS exceeds threshold"),
        Diagnostics.GetRmsAmplitude() > FDoubaoPTTAudioDiagnostics::ActiveRmsThreshold);
    TestEqual(TEXT("Synthetic packet is fully active"), Diagnostics.GetActiveRatio(), 1.0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoPTTDiagnosticsMixedTest,
    "DoubaoRealtime.Diagnostics.Audio.MixedAndConsecutiveRun",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoPTTDiagnosticsMixedTest::RunTest(const FString& Parameters)
{
    FDoubaoPTTAudioDiagnostics Diagnostics;
    Diagnostics.BeginTurn(1, 10.0);
    Diagnostics.AnalyzePcm16Le(MakePcmPacket(0), 10.02);
    Diagnostics.AnalyzePcm16Le(MakePcmPacket(16384), 10.04);
    Diagnostics.AnalyzePcm16Le(MakePcmPacket(16384), 10.06);
    Diagnostics.AnalyzePcm16Le(MakePcmPacket(0), 10.08);
    TestEqual(TEXT("Two of four frames are active"), Diagnostics.GetActiveRatio(), 0.5);
    TestEqual(TEXT("Consecutive active duration is 40 ms"), Diagnostics.GetMaxActiveRunMs(), 40.0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoPTTDiagnosticsResetAndCountersTest,
    "DoubaoRealtime.Diagnostics.TurnResetAndEventCounters",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoPTTDiagnosticsResetAndCountersTest::RunTest(const FString& Parameters)
{
    FDoubaoPTTAudioDiagnostics Diagnostics;
    Diagnostics.BeginTurn(1, 10.0);
    Diagnostics.AnalyzePcm16Le(MakePcmPacket(16384), 10.1);
    Diagnostics.CountRawEvent(450);
    Diagnostics.CountRawEvent(451);
    Diagnostics.CountRawEvent(451);
    Diagnostics.CountRawEvent(459);
    TestEqual(TEXT("Turn 1 Event 450 count"), Diagnostics.Event450Count, 1);
    TestEqual(TEXT("Turn 1 Event 451 count"), Diagnostics.Event451Count, 2);
    TestEqual(TEXT("Turn 1 Event 459 count"), Diagnostics.Event459Count, 1);

    Diagnostics.BeginTurn(2, 20.0);
    TestEqual(TEXT("Turn 2 peak resets"), Diagnostics.PeakAmplitude, 0.0);
    TestEqual(TEXT("Turn 2 Event 450 resets"), Diagnostics.Event450Count, 0);
    TestEqual(TEXT("Turn 2 Event 451 resets"), Diagnostics.Event451Count, 0);
    TestEqual(TEXT("Turn 2 Event 459 resets"), Diagnostics.Event459Count, 0);
    Diagnostics.CountRawEvent(451);
    Diagnostics.CountRawEvent(459);
    Diagnostics.CompleteASR(FString());
    TestTrue(TEXT("Empty turn outcome"), Diagnostics.Outcome == EDoubaoASRTurnOutcome::EmptyASR);
    Diagnostics.BeginTurn(3, 30.0);
    Diagnostics.CompleteASR(TEXT("valid"));
    TestTrue(TEXT("Valid text outcome"), Diagnostics.Outcome == EDoubaoASRTurnOutcome::NormalASR);
    Diagnostics.BeginTurn(4, 40.0);
    Diagnostics.MarkASRTimeout();
    TestTrue(TEXT("Watchdog outcome"), Diagnostics.Outcome == EDoubaoASRTurnOutcome::ASRTimeout);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoOutboundSequenceTest,
    "DoubaoRealtime.Diagnostics.TxSequenceMonotonic",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoOutboundSequenceTest::RunTest(const FString& Parameters)
{
    FDoubaoOutboundSequence Sequence;
    TestEqual(TEXT("First outbound sequence"), Sequence.Next(), static_cast<uint64>(1));
    TestEqual(TEXT("Second outbound sequence"), Sequence.Next(), static_cast<uint64>(2));
    TestEqual(TEXT("Third outbound sequence"), Sequence.Next(), static_cast<uint64>(3));
    Sequence.Reset();
    TestEqual(TEXT("Connection reset restarts sequence"), Sequence.Next(), static_cast<uint64>(1));
    return true;
}

#endif
