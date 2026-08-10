#pragma once

#include "CoreMinimal.h"

enum class EDoubaoMessageType : uint8
{
    FullClientRequest = 0x1,
    AudioOnlyRequest = 0x2,
    FullServerResponse = 0x9,
    AudioOnlyResponse = 0xB,
    Error = 0xF
};

enum class EDoubaoSerialization : uint8
{
    Raw = 0x0,
    Json = 0x1
};

enum class EDoubaoCompression : uint8
{
    None = 0x0
};

namespace DoubaoEvent
{
    constexpr int32 StartConnection = 1;
    constexpr int32 FinishConnection = 2;
    constexpr int32 ConnectionStarted = 50;
    constexpr int32 ConnectionFailed = 51;
    constexpr int32 ConnectionFinished = 52;
    constexpr int32 StartSession = 100;
    constexpr int32 FinishSession = 102;
    constexpr int32 SessionStarted = 150;
    constexpr int32 SessionFinished = 152;
    constexpr int32 SessionFailed = 153;
    constexpr int32 UsageResponse = 154;
    constexpr int32 TaskRequest = 200;
    constexpr int32 ConfigUpdated = 251;
    constexpr int32 SayHello = 300;
    constexpr int32 TTSSentenceStart = 350;
    constexpr int32 TTSSentenceEnd = 351;
    constexpr int32 TTSResponse = 352;
    constexpr int32 TTSEnded = 359;
    constexpr int32 EndASR = 400;
    constexpr int32 ASRInfo = 450;
    constexpr int32 ASRResponse = 451;
    constexpr int32 ASREnded = 459;
    constexpr int32 ChatTextQuery = 501;
    constexpr int32 ChatRAGText = 502;
    constexpr int32 ClientInterrupt = 515;
    constexpr int32 ChatResponse = 550;
    constexpr int32 ChatTextQueryConfirmed = 553;
    constexpr int32 ChatEnded = 559;
    constexpr int32 ConversationCreated = 567;
    constexpr int32 ConversationUpdated = 568;
    constexpr int32 ConversationRetrieved = 569;
    constexpr int32 ConversationTruncated = 570;
    constexpr int32 ConversationDeleted = 571;
    constexpr int32 DialogCommonError = 599;
}

struct FDoubaoParsedFrame
{
    bool bValid = false;
    uint8 ProtocolVersion = 0;
    uint8 HeaderSizeWords = 0;
    EDoubaoMessageType MessageType = EDoubaoMessageType::Error;
    uint8 MessageFlags = 0;
    EDoubaoSerialization Serialization = EDoubaoSerialization::Raw;
    EDoubaoCompression Compression = EDoubaoCompression::None;
    int32 Event = 0;
    int32 ErrorCode = 0;
    FString SessionID;
    TArray<uint8> Payload;
    FString ParseError;

    FString PayloadAsUtf8() const;
};

class FDoubaoBinaryProtocol final
{
public:
    static constexpr uint8 ProtocolVersion = 1;
    static constexpr uint8 HeaderSizeWords = 1;
    static constexpr uint8 EventFlag = 0x4;

    static TArray<uint8> BuildEventFrame(
        EDoubaoMessageType MessageType,
        int32 Event,
        TConstArrayView<uint8> Payload,
        EDoubaoSerialization Serialization,
        const FString& SessionID = FString());

    static TArray<uint8> BuildJsonEvent(int32 Event, const FString& JsonPayload, const FString& SessionID = FString());
    static TArray<uint8> BuildAudioEvent(int32 Event, TConstArrayView<uint8> PcmBytes, const FString& SessionID);
    static FDoubaoParsedFrame Parse(TConstArrayView<uint8> Data);

    static void WriteUInt32BE(TArray<uint8>& Out, uint32 Value);
    static void WriteInt32BE(TArray<uint8>& Out, int32 Value);
    static bool ReadUInt32BE(TConstArrayView<uint8> Data, int32& Offset, uint32& OutValue);
    static bool ReadInt32BE(TConstArrayView<uint8> Data, int32& Offset, int32& OutValue);
    static void WriteStringWithLength(TArray<uint8>& Out, const FString& Value);
    static bool ReadStringWithLength(TConstArrayView<uint8> Data, int32& Offset, FString& OutValue);

private:
    static bool FrameCarriesSessionID(EDoubaoMessageType MessageType, int32 Event);
};
