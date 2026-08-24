#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Audio/DoubaoStreamingAudioPlayer.h"
#include "Protocol/DoubaoBinaryProtocol.h"
#include "Protocol/DoubaoSessionPayload.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoStartConnectionFrameTest,
    "DoubaoRealtime.Protocol.StartConnectionReferenceFrame",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoStartConnectionFrameTest::RunTest(const FString& Parameters)
{
    const TArray<uint8> Actual = FDoubaoBinaryProtocol::BuildJsonEvent(DoubaoEvent::StartConnection, TEXT("{}"));
    const TArray<uint8> Expected = {17, 20, 16, 0, 0, 0, 0, 1, 0, 0, 0, 2, 123, 125};
    TestEqual(TEXT("StartConnection byte count"), Actual.Num(), Expected.Num());
    TestTrue(TEXT("StartConnection bytes match the reference frame"), Actual == Expected);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoBigEndianTest,
    "DoubaoRealtime.Protocol.BigEndianRoundTrip",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoBigEndianTest::RunTest(const FString& Parameters)
{
    TArray<uint8> Bytes;
    FDoubaoBinaryProtocol::WriteInt32BE(Bytes, 100);
    const TArray<uint8> Expected = {0, 0, 0, 100};
    TestTrue(TEXT("100 is encoded big endian"), Bytes == Expected);

    int32 Offset = 0;
    int32 Value = 0;
    TestTrue(TEXT("Big endian value can be read"), FDoubaoBinaryProtocol::ReadInt32BE(Bytes, Offset, Value));
    TestEqual(TEXT("Round-trip value"), Value, 100);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoServerFrameParseTest,
    "DoubaoRealtime.Protocol.ServerFrameParse",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoServerFrameParseTest::RunTest(const FString& Parameters)
{
    const FString SessionID = TEXT("01234567-89ab-cdef-0123-456789abcdef");
    FTCHARToUTF8 PayloadUtf8(TEXT("{\"dialog_id\":\"dialog-1\"}"));
    const TArray<uint8> Bytes = FDoubaoBinaryProtocol::BuildEventFrame(
        EDoubaoMessageType::FullServerResponse,
        DoubaoEvent::SessionStarted,
        TConstArrayView<uint8>(reinterpret_cast<const uint8*>(PayloadUtf8.Get()), PayloadUtf8.Length()),
        EDoubaoSerialization::Json,
        SessionID);

    const FDoubaoParsedFrame Parsed = FDoubaoBinaryProtocol::Parse(Bytes);
    TestTrue(TEXT("Server frame parses"), Parsed.bValid);
    TestEqual(TEXT("Event ID"), Parsed.Event, DoubaoEvent::SessionStarted);
    TestEqual(TEXT("Session ID"), Parsed.SessionID, SessionID);
    TestEqual(TEXT("JSON payload"), Parsed.PayloadAsUtf8(), FString(TEXT("{\"dialog_id\":\"dialog-1\"}")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoStartSessionFrameTest,
    "DoubaoRealtime.Protocol.StartSessionFrame",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoStartSessionFrameTest::RunTest(const FString& Parameters)
{
    const FString SessionID = TEXT("01234567-89ab-cdef-0123-456789abcdef");
    FDoubaoSessionPayloadConfig Config;
    Config.BotName = TEXT("Test Bot");
    Config.InputMode = TEXT("push_to_talk");
    Config.Model = TEXT("1.2.1.1");
    Config.Speaker = TEXT("test-speaker");
    const FString Json = FDoubaoSessionPayload::Build(Config);
    const TArray<uint8> Bytes = FDoubaoBinaryProtocol::BuildJsonEvent(DoubaoEvent::StartSession, Json, SessionID);
    const FDoubaoParsedFrame Parsed = FDoubaoBinaryProtocol::Parse(Bytes);

    TestTrue(TEXT("StartSession frame parses"), Parsed.bValid);
    TestEqual(TEXT("StartSession event"), Parsed.Event, DoubaoEvent::StartSession);
    TestEqual(TEXT("StartSession session ID"), Parsed.SessionID, SessionID);
    TestEqual(TEXT("StartSession payload"), Parsed.PayloadAsUtf8(), Json);

    TSharedPtr<FJsonObject> Root;
    const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
    TestTrue(TEXT("StartSession JSON parses"), FJsonSerializer::Deserialize(Reader, Root) && Root.IsValid());
    if (!Root.IsValid())
    {
        return false;
    }
    const TSharedPtr<FJsonObject>* Asr = nullptr;
    const TSharedPtr<FJsonObject>* Tts = nullptr;
    const TSharedPtr<FJsonObject>* Extra = nullptr;
    const bool bHasAsr = Root->TryGetObjectField(TEXT("asr"), Asr) && Asr && Asr->IsValid();
    TestTrue(TEXT("ASR is an object"), bHasAsr);
    TestTrue(TEXT("ASR extra is a non-null object"), bHasAsr && (*Asr)->TryGetObjectField(TEXT("extra"), Extra) && Extra && Extra->IsValid());
    Extra = nullptr;
    const bool bHasTts = Root->TryGetObjectField(TEXT("tts"), Tts) && Tts && Tts->IsValid();
    TestTrue(TEXT("TTS is an object"), bHasTts);
    TestTrue(TEXT("TTS extra is a non-null object"), bHasTts && (*Tts)->TryGetObjectField(TEXT("extra"), Extra) && Extra && Extra->IsValid());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoAudioTaskRequestFrameTest,
    "DoubaoRealtime.Protocol.AudioTaskRequestFrame",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoAudioTaskRequestFrameTest::RunTest(const FString& Parameters)
{
    const FString SessionID = TEXT("01234567-89ab-cdef-0123-456789abcdef");
    TArray<uint8> Pcm16LittleEndian;
    Pcm16LittleEndian.SetNumUninitialized(640);
    for (int32 ByteIndex = 0; ByteIndex < Pcm16LittleEndian.Num(); ByteIndex += 2)
    {
        const uint16 Sample = static_cast<uint16>(ByteIndex / 2);
        Pcm16LittleEndian[ByteIndex] = static_cast<uint8>(Sample & 0xFF);
        Pcm16LittleEndian[ByteIndex + 1] = static_cast<uint8>((Sample >> 8) & 0xFF);
    }

    const TArray<uint8> Bytes = FDoubaoBinaryProtocol::BuildAudioEvent(
        DoubaoEvent::TaskRequest, Pcm16LittleEndian, SessionID);
    const FDoubaoParsedFrame Parsed = FDoubaoBinaryProtocol::Parse(Bytes);

    TestTrue(TEXT("Audio TaskRequest frame parses"), Parsed.bValid);
    TestEqual(TEXT("Message type is Audio-only request"), static_cast<uint8>(Parsed.MessageType), static_cast<uint8>(EDoubaoMessageType::AudioOnlyRequest));
    TestEqual(TEXT("Event ID is 200"), Parsed.Event, DoubaoEvent::TaskRequest);
    TestEqual(TEXT("Session ID is present"), Parsed.SessionID, SessionID);
    TestEqual(TEXT("Serialization is raw"), static_cast<uint8>(Parsed.Serialization), static_cast<uint8>(EDoubaoSerialization::Raw));
    TestEqual(TEXT("Payload is 640 bytes"), Parsed.Payload.Num(), 640);
    TestTrue(TEXT("PCM16LE payload is unchanged"), Parsed.Payload == Pcm16LittleEndian);
    TestEqual(TEXT("Protocol/event header byte"), Bytes[1], static_cast<uint8>(0x24));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoResponseIdleStateTest,
    "DoubaoRealtime.Response.IdleDoesNotInterrupt",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoResponseIdleStateTest::RunTest(const FString& Parameters)
{
    FDoubaoResponsePlaybackState State;
    TestFalse(TEXT("Idle response does not require interrupt"), State.ShouldInterrupt());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoResponseServerActiveTest,
    "DoubaoRealtime.Response.ServerActiveInterrupts",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoResponseServerActiveTest::RunTest(const FString& Parameters)
{
    FDoubaoResponsePlaybackState State;
    TestTrue(TEXT("Response A starts"), State.BeginResponse(TEXT("question-a"), TEXT("reply-a")));
    TestTrue(TEXT("Active server TTS requires interrupt"), State.ShouldInterrupt());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoResponseLocalTailTest,
    "DoubaoRealtime.Response.LocalTailAfterServerEndInterrupts",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoResponseLocalTailTest::RunTest(const FString& Parameters)
{
    FDoubaoResponsePlaybackState State;
    State.BeginResponse(TEXT("question-a"), TEXT("reply-a"));
    State.UpdateLocalPlayback(true, 4096);
    State.MarkServerTTSEnded();

    TestFalse(TEXT("Event 359 only ends server TTS"), State.bServerTTSActive);
    TestTrue(TEXT("Local playback remains active after Event 359"), State.bLocalAudioPlaying);
    TestEqual(TEXT("Buffered PCM remains tracked"), State.BufferedPCMBytes, 4096);
    TestTrue(TEXT("Local tail still requires interrupt"), State.ShouldInterrupt());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoResponseInterruptResetTest,
    "DoubaoRealtime.Response.InterruptClearsPlaybackAndBuildsEvent515",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoResponseInterruptResetTest::RunTest(const FString& Parameters)
{
    FDoubaoResponsePlaybackState State;
    State.BeginResponse(TEXT("question-a"), TEXT("reply-a"));
    State.UpdateLocalPlayback(true, 4096);
    State.ResetAfterInterrupt();

    TestFalse(TEXT("Interrupt clears local playing state"), State.bLocalAudioPlaying);
    TestEqual(TEXT("Interrupt clears buffered PCM state"), State.BufferedPCMBytes, 0);
    TestFalse(TEXT("Interrupted response no longer requires interrupt"), State.ShouldInterrupt());

    const FString SessionID = TEXT("01234567-89ab-cdef-0123-456789abcdef");
    const FDoubaoParsedFrame Parsed = FDoubaoBinaryProtocol::Parse(
        FDoubaoBinaryProtocol::BuildJsonEvent(DoubaoEvent::ClientInterrupt, TEXT("{}"), SessionID));
    TestTrue(TEXT("ClientInterrupt frame parses"), Parsed.bValid);
    TestEqual(TEXT("ClientInterrupt uses Event 515"), Parsed.Event, DoubaoEvent::ClientInterrupt);
    TestEqual(TEXT("ClientInterrupt carries session ID"), Parsed.SessionID, SessionID);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoResponseStalePcmGuardTest,
    "DoubaoRealtime.Response.InterruptedReplyRejectsStalePcm",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoResponseStalePcmGuardTest::RunTest(const FString& Parameters)
{
    FDoubaoResponsePlaybackState State;
    TestTrue(TEXT("Response A starts"), State.BeginResponse(TEXT("question-a"), TEXT("reply-a")));
    State.ResetAfterInterrupt();

    TestFalse(TEXT("PCM is rejected immediately after interrupt"), State.ShouldAcceptAudio());
    TestFalse(TEXT("A stale sentence start cannot reactivate response A"),
        State.BeginResponse(TEXT("question-a"), TEXT("reply-a")));
    TestFalse(TEXT("Response A residual PCM remains rejected"), State.ShouldAcceptAudio());
    TestTrue(TEXT("A different reply starts a new generation"),
        State.BeginResponse(TEXT("question-b"), TEXT("reply-b")));
    TestTrue(TEXT("PCM for response B is accepted"), State.ShouldAcceptAudio());
    return true;
}

#endif
