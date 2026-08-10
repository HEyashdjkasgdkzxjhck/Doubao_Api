#include "Protocol/DoubaoBinaryProtocol.h"

#include "Containers/StringConv.h"

FString FDoubaoParsedFrame::PayloadAsUtf8() const
{
    if (Payload.IsEmpty())
    {
        return FString();
    }

    FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(Payload.GetData()), Payload.Num());
    return FString(Converted.Length(), Converted.Get());
}

TArray<uint8> FDoubaoBinaryProtocol::BuildEventFrame(
    EDoubaoMessageType MessageType,
    int32 Event,
    TConstArrayView<uint8> Payload,
    EDoubaoSerialization Serialization,
    const FString& SessionID)
{
    FTCHARToUTF8 SessionUtf8(*SessionID);
    TArray<uint8> Frame;
    Frame.Reserve(12 + SessionUtf8.Length() + Payload.Num());
    Frame.Add(static_cast<uint8>((ProtocolVersion << 4) | HeaderSizeWords));
    Frame.Add(static_cast<uint8>((static_cast<uint8>(MessageType) << 4) | EventFlag));
    Frame.Add(static_cast<uint8>((static_cast<uint8>(Serialization) << 4) | static_cast<uint8>(EDoubaoCompression::None)));
    Frame.Add(0);
    WriteInt32BE(Frame, Event);

    if (!SessionID.IsEmpty())
    {
        WriteStringWithLength(Frame, SessionID);
    }

    WriteUInt32BE(Frame, static_cast<uint32>(Payload.Num()));
    Frame.Append(Payload.GetData(), Payload.Num());
    return Frame;
}

TArray<uint8> FDoubaoBinaryProtocol::BuildJsonEvent(int32 Event, const FString& JsonPayload, const FString& SessionID)
{
    FTCHARToUTF8 Utf8(*JsonPayload);
    const TConstArrayView<uint8> Payload(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
    return BuildEventFrame(EDoubaoMessageType::FullClientRequest, Event, Payload, EDoubaoSerialization::Json, SessionID);
}

TArray<uint8> FDoubaoBinaryProtocol::BuildAudioEvent(int32 Event, TConstArrayView<uint8> PcmBytes, const FString& SessionID)
{
    return BuildEventFrame(EDoubaoMessageType::AudioOnlyRequest, Event, PcmBytes, EDoubaoSerialization::Raw, SessionID);
}

FDoubaoParsedFrame FDoubaoBinaryProtocol::Parse(TConstArrayView<uint8> Data)
{
    FDoubaoParsedFrame Result;
    if (Data.Num() < 4)
    {
        Result.ParseError = TEXT("Frame is shorter than the 4-byte protocol header");
        return Result;
    }

    Result.ProtocolVersion = Data[0] >> 4;
    Result.HeaderSizeWords = Data[0] & 0x0F;
    Result.MessageType = static_cast<EDoubaoMessageType>(Data[1] >> 4);
    Result.MessageFlags = Data[1] & 0x0F;
    Result.Serialization = static_cast<EDoubaoSerialization>(Data[2] >> 4);
    Result.Compression = static_cast<EDoubaoCompression>(Data[2] & 0x0F);

    if (Result.ProtocolVersion != ProtocolVersion)
    {
        Result.ParseError = FString::Printf(TEXT("Unsupported protocol version %u"), Result.ProtocolVersion);
        return Result;
    }
    if (Result.HeaderSizeWords < HeaderSizeWords)
    {
        Result.ParseError = TEXT("Invalid header size");
        return Result;
    }
    if (Result.Compression != EDoubaoCompression::None)
    {
        Result.ParseError = TEXT("Compressed frames are not supported by this plugin version");
        return Result;
    }

    int32 Offset = Result.HeaderSizeWords * 4;
    if (Offset > Data.Num())
    {
        Result.ParseError = TEXT("Declared header size exceeds frame length");
        return Result;
    }

    if (Result.MessageType == EDoubaoMessageType::Error && (Result.MessageFlags & EventFlag) == 0)
    {
        if (!ReadInt32BE(Data, Offset, Result.ErrorCode))
        {
            Result.ParseError = TEXT("Error frame is missing its status code");
            return Result;
        }
    }
    else if ((Result.MessageFlags & EventFlag) != 0)
    {
        if (!ReadInt32BE(Data, Offset, Result.Event))
        {
            Result.ParseError = TEXT("Event frame is missing its event ID");
            return Result;
        }

        if (FrameCarriesSessionID(Result.MessageType, Result.Event) &&
            !ReadStringWithLength(Data, Offset, Result.SessionID))
        {
            Result.ParseError = TEXT("Event frame has an invalid or missing session ID");
            return Result;
        }
    }

    uint32 PayloadSize = 0;
    if (!ReadUInt32BE(Data, Offset, PayloadSize))
    {
        Result.ParseError = TEXT("Frame is missing its payload size");
        return Result;
    }
    if (PayloadSize > static_cast<uint32>(Data.Num() - Offset))
    {
        Result.ParseError = FString::Printf(TEXT("Payload declares %u bytes but only %d remain"), PayloadSize, Data.Num() - Offset);
        return Result;
    }

    Result.Payload.Append(Data.GetData() + Offset, static_cast<int32>(PayloadSize));
    Result.bValid = true;
    return Result;
}

void FDoubaoBinaryProtocol::WriteUInt32BE(TArray<uint8>& Out, uint32 Value)
{
    Out.Add(static_cast<uint8>((Value >> 24) & 0xFF));
    Out.Add(static_cast<uint8>((Value >> 16) & 0xFF));
    Out.Add(static_cast<uint8>((Value >> 8) & 0xFF));
    Out.Add(static_cast<uint8>(Value & 0xFF));
}

void FDoubaoBinaryProtocol::WriteInt32BE(TArray<uint8>& Out, int32 Value)
{
    WriteUInt32BE(Out, static_cast<uint32>(Value));
}

bool FDoubaoBinaryProtocol::ReadUInt32BE(TConstArrayView<uint8> Data, int32& Offset, uint32& OutValue)
{
    if (Offset < 0 || Offset > Data.Num() - 4)
    {
        return false;
    }

    OutValue = (static_cast<uint32>(Data[Offset]) << 24) |
        (static_cast<uint32>(Data[Offset + 1]) << 16) |
        (static_cast<uint32>(Data[Offset + 2]) << 8) |
        static_cast<uint32>(Data[Offset + 3]);
    Offset += 4;
    return true;
}

bool FDoubaoBinaryProtocol::ReadInt32BE(TConstArrayView<uint8> Data, int32& Offset, int32& OutValue)
{
    uint32 UnsignedValue = 0;
    if (!ReadUInt32BE(Data, Offset, UnsignedValue))
    {
        return false;
    }
    OutValue = static_cast<int32>(UnsignedValue);
    return true;
}

void FDoubaoBinaryProtocol::WriteStringWithLength(TArray<uint8>& Out, const FString& Value)
{
    FTCHARToUTF8 Utf8(*Value);
    WriteUInt32BE(Out, static_cast<uint32>(Utf8.Length()));
    Out.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
}

bool FDoubaoBinaryProtocol::ReadStringWithLength(TConstArrayView<uint8> Data, int32& Offset, FString& OutValue)
{
    uint32 StringSize = 0;
    if (!ReadUInt32BE(Data, Offset, StringSize) || StringSize > static_cast<uint32>(Data.Num() - Offset))
    {
        return false;
    }

    FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(Data.GetData() + Offset), static_cast<int32>(StringSize));
    OutValue = FString(Converted.Length(), Converted.Get());
    Offset += static_cast<int32>(StringSize);
    return true;
}

bool FDoubaoBinaryProtocol::FrameCarriesSessionID(EDoubaoMessageType MessageType, int32 Event)
{
    if (MessageType == EDoubaoMessageType::FullServerResponse || MessageType == EDoubaoMessageType::AudioOnlyResponse)
    {
        return true;
    }

    if (MessageType == EDoubaoMessageType::FullClientRequest || MessageType == EDoubaoMessageType::AudioOnlyRequest)
    {
        return Event != DoubaoEvent::StartConnection && Event != DoubaoEvent::FinishConnection;
    }

    return false;
}
