#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Diagnostics/DoubaoJsonSanitizer.h"
#include "Diagnostics/DoubaoTransportDiagnostics.h"
#include "Diagnostics/DoubaoWebSocketFragmentAssembler.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoInboundSequenceTest,
    "DoubaoRealtime.Diagnostics.Transport.InboundSequenceMonotonic",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoInboundSequenceTest::RunTest(const FString& Parameters)
{
    FDoubaoInboundTransportDiagnostics Diagnostics;
    TestEqual(TEXT("First frame sequence"), Diagnostics.ObserveFrame(12, TEXT("11 22"), 1.0), static_cast<uint64>(1));
    TestEqual(TEXT("Second frame sequence"), Diagnostics.ObserveFrame(24, TEXT("33 44"), 2.0), static_cast<uint64>(2));
    TestEqual(TEXT("Third frame sequence"), Diagnostics.ObserveFrame(36, TEXT("55 66"), 3.0), static_cast<uint64>(3));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoEvent400SnapshotTest,
    "DoubaoRealtime.Diagnostics.Transport.Event400Snapshot",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoEvent400SnapshotTest::RunTest(const FString& Parameters)
{
    FDoubaoTransportTurnDiagnostics Turn;
    Turn.BeginTurn(7, 10, 100.0);
    Turn.MarkEvent400(15, 102.0, 8, 2, 4);
    TestEqual(TEXT("Event400 inbound sequence"), Turn.InboundFrameSeqAtEvent400, static_cast<uint64>(15));
    TestEqual(TEXT("Event400 parse success snapshot"), Turn.ProtocolParseSuccessCountAtEvent400, static_cast<uint64>(8));
    TestEqual(TEXT("Event400 parse failure snapshot"), Turn.ProtocolParseFailureCountAtEvent400, static_cast<uint64>(2));
    TestEqual(TEXT("Event400 ASR event snapshot"), Turn.ASREventCountAtEvent400, static_cast<uint64>(4));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoZeroFramesAfterEvent400Test,
    "DoubaoRealtime.Diagnostics.Transport.ZeroFramesAfterEvent400",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoZeroFramesAfterEvent400Test::RunTest(const FString& Parameters)
{
    FDoubaoTransportTurnDiagnostics Turn;
    Turn.BeginTurn(1, 3, 10.0);
    Turn.MarkEvent400(5, 11.0, 2, 0, 0);
    TestEqual(TEXT("No frame after Event400"), Turn.GetFramesReceivedAfterEvent400(5), static_cast<uint64>(0));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoThreeFramesAfterEvent400Test,
    "DoubaoRealtime.Diagnostics.Transport.ThreeFramesAfterEvent400",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoThreeFramesAfterEvent400Test::RunTest(const FString& Parameters)
{
    FDoubaoTransportTurnDiagnostics Turn;
    Turn.BeginTurn(1, 3, 10.0);
    Turn.MarkEvent400(5, 11.0, 2, 0, 0);
    TestEqual(TEXT("Three frames after Event400"), Turn.GetFramesReceivedAfterEvent400(8), static_cast<uint64>(3));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoParseFailureCounterTest,
    "DoubaoRealtime.Diagnostics.Transport.ParseFailureDoesNotCountASREvent",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoParseFailureCounterTest::RunTest(const FString& Parameters)
{
    FDoubaoInboundTransportDiagnostics Diagnostics;
    Diagnostics.ObserveFrame(4, TEXT("10 00 00 00"), 1.0);
    Diagnostics.ObserveProtocolResult(false, 0);
    TestEqual(TEXT("Level0 frame counted"), Diagnostics.InboundWebSocketFrameSequence, static_cast<uint64>(1));
    TestEqual(TEXT("Parse failure counted"), Diagnostics.ProtocolParseFailureCount, static_cast<uint64>(1));
    TestEqual(TEXT("ASR event not counted"), Diagnostics.ASREventCount, static_cast<uint64>(0));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoLastParsedFrameSnapshotTest,
    "DoubaoRealtime.Diagnostics.Transport.LastParsedFrameSnapshot",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoLastParsedFrameSnapshotTest::RunTest(const FString& Parameters)
{
    FDoubaoInboundTransportDiagnostics Diagnostics;
    Diagnostics.ObserveProtocolResult(true, 550, 42, 9, 123);
    TestEqual(TEXT("Last parsed frame sequence"), Diagnostics.LastParsedFrameSeq, static_cast<uint64>(42));
    TestEqual(TEXT("Last parsed message type"), Diagnostics.LastParsedMessageType, static_cast<uint8>(9));
    TestEqual(TEXT("Last parsed event"), Diagnostics.LastParsedEventID, 550);
    TestEqual(TEXT("Last parsed payload bytes"), Diagnostics.LastParsedPayloadBytes, 123);

    Diagnostics.ObserveProtocolResult(false, 0, 43, 0, 0);
    TestEqual(TEXT("Parse failure does not erase last successful frame"),
        Diagnostics.LastParsedFrameSeq, static_cast<uint64>(42));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoTwoFragmentAssemblyTest,
    "DoubaoRealtime.Diagnostics.Transport.TwoFragmentAssembly",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoTwoFragmentAssemblyTest::RunTest(const FString& Parameters)
{
    FDoubaoWebSocketFragmentAssembler Assembler;
    TArray<uint8> Complete;
    FDoubaoFragmentAssemblyResult Result;
    FString Error;
    const TArray<uint8> First = {1, 2};
    const TArray<uint8> Second = {3, 4};
    TestTrue(TEXT("First fragment accepted"), Assembler.Append(First.GetData(), First.Num(), false, Complete, Result, Error));
    TestFalse(TEXT("First fragment is incomplete"), Result.bMessageComplete);
    TestTrue(TEXT("No message emitted early"), Complete.IsEmpty());
    TestTrue(TEXT("Final fragment accepted"), Assembler.Append(Second.GetData(), Second.Num(), true, Complete, Result, Error));
    TestTrue(TEXT("Message completes on final fragment"), Result.bMessageComplete);
    TestEqual(TEXT("Two fragments assembled"), Result.FragmentCount, 2);
    TestTrue(TEXT("Assembled bytes preserve order"), Complete == TArray<uint8>({1, 2, 3, 4}));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoThreeFragmentAssemblyTest,
    "DoubaoRealtime.Diagnostics.Transport.ThreeFragmentAssembly",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoThreeFragmentAssemblyTest::RunTest(const FString& Parameters)
{
    FDoubaoWebSocketFragmentAssembler Assembler;
    TArray<uint8> Complete;
    FDoubaoFragmentAssemblyResult Result;
    FString Error;
    const uint8 A = 10;
    const uint8 B = 20;
    const uint8 C = 30;
    Assembler.Append(&A, 1, false, Complete, Result, Error);
    TestTrue(TEXT("No parse after fragment one"), Complete.IsEmpty());
    Assembler.Append(&B, 1, false, Complete, Result, Error);
    TestTrue(TEXT("No parse after fragment two"), Complete.IsEmpty());
    Assembler.Append(&C, 1, true, Complete, Result, Error);
    TestEqual(TEXT("Three fragments assembled"), Result.FragmentCount, 3);
    TestTrue(TEXT("Complete message emitted once"), Complete == TArray<uint8>({10, 20, 30}));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoNewTurnTransportResetTest,
    "DoubaoRealtime.Diagnostics.Transport.NewTurnReset",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoNewTurnTransportResetTest::RunTest(const FString& Parameters)
{
    FDoubaoTransportTurnDiagnostics Turn;
    Turn.BeginTurn(1, 5, 10.0);
    Turn.MarkEvent400(8, 11.0, 3, 1, 2);
    Turn.bSanitized451Logged = true;
    Turn.BeginTurn(2, 12, 20.0);
    TestEqual(TEXT("New turn ID"), Turn.TurnID, static_cast<uint64>(2));
    TestEqual(TEXT("New turn inbound baseline"), Turn.InboundFrameSeqAtTurnStart, static_cast<uint64>(12));
    TestFalse(TEXT("Event400 snapshot reset"), Turn.bEvent400SnapshotValid);
    TestFalse(TEXT("Sanitized JSON trace gate reset"), Turn.bSanitized451Logged);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoJsonSanitizerTest,
    "DoubaoRealtime.Diagnostics.Transport.JsonSanitizer",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoJsonSanitizerTest::RunTest(const FString& Parameters)
{
    const FString Source = TEXT("{\"text\":\"hello\",\"token\":\"secret-token\",\"nested\":{\"access_key\":\"key-value\"},\"items\":[[{\"credential\":\"credential-value\",\"result\":\"kept\"}]]}");
    const FString Sanitized = FDoubaoJsonSanitizer::Sanitize(Source);
    TestFalse(TEXT("Token value removed"), Sanitized.Contains(TEXT("secret-token")));
    TestFalse(TEXT("Access key value removed"), Sanitized.Contains(TEXT("key-value")));
    TestFalse(TEXT("Nested array credential removed"), Sanitized.Contains(TEXT("credential-value")));
    TestTrue(TEXT("Redaction marker present"), Sanitized.Contains(TEXT("<redacted>")));
    TestTrue(TEXT("Ordinary ASR text preserved"), Sanitized.Contains(TEXT("hello")));
    TestTrue(TEXT("Ordinary nested field preserved"), Sanitized.Contains(TEXT("kept")));
    return true;
}

#endif
