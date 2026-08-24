#pragma once

#include "CoreMinimal.h"

struct FDoubaoTransportTurnDiagnostics
{
    void BeginTurn(uint64 InTurnID, uint64 CurrentInboundFrameSequence, double InTurnStartTime)
    {
        *this = FDoubaoTransportTurnDiagnostics();
        TurnID = InTurnID;
        InboundFrameSeqAtTurnStart = CurrentInboundFrameSequence;
        TurnStartTime = InTurnStartTime;
    }

    void MarkEvent400(
        uint64 CurrentInboundFrameSequence,
        double InEvent400SendTime,
        uint64 CurrentProtocolParseSuccessCount,
        uint64 CurrentProtocolParseFailureCount,
        uint64 CurrentASREventCount)
    {
        InboundFrameSeqAtEvent400 = CurrentInboundFrameSequence;
        Event400SendTime = InEvent400SendTime;
        ProtocolParseSuccessCountAtEvent400 = CurrentProtocolParseSuccessCount;
        ProtocolParseFailureCountAtEvent400 = CurrentProtocolParseFailureCount;
        ASREventCountAtEvent400 = CurrentASREventCount;
        bEvent400SnapshotValid = true;
    }

    void MarkASRCompletion(uint64 CurrentInboundFrameSequence, double InCompletionTime)
    {
        InboundFrameSeqAtASRCompletion = CurrentInboundFrameSequence;
        ASRCompletionTime = InCompletionTime;
    }

    uint64 GetFramesReceivedAfterEvent400(uint64 CurrentInboundFrameSequence) const
    {
        if (!bEvent400SnapshotValid || CurrentInboundFrameSequence < InboundFrameSeqAtEvent400)
        {
            return 0;
        }
        return CurrentInboundFrameSequence - InboundFrameSeqAtEvent400;
    }

    uint64 GetProtocolParseSuccessesAfterEvent400(uint64 CurrentCount) const
    {
        return bEvent400SnapshotValid && CurrentCount >= ProtocolParseSuccessCountAtEvent400
            ? CurrentCount - ProtocolParseSuccessCountAtEvent400
            : 0;
    }

    uint64 GetProtocolParseFailuresAfterEvent400(uint64 CurrentCount) const
    {
        return bEvent400SnapshotValid && CurrentCount >= ProtocolParseFailureCountAtEvent400
            ? CurrentCount - ProtocolParseFailureCountAtEvent400
            : 0;
    }

    uint64 GetASREventsAfterEvent400(uint64 CurrentCount) const
    {
        return bEvent400SnapshotValid && CurrentCount >= ASREventCountAtEvent400
            ? CurrentCount - ASREventCountAtEvent400
            : 0;
    }

    uint64 TurnID = 0;
    uint64 InboundFrameSeqAtTurnStart = 0;
    uint64 InboundFrameSeqAtEvent400 = 0;
    uint64 InboundFrameSeqAtASRCompletion = 0;
    uint64 ProtocolParseSuccessCountAtEvent400 = 0;
    uint64 ProtocolParseFailureCountAtEvent400 = 0;
    uint64 ASREventCountAtEvent400 = 0;
    double TurnStartTime = 0.0;
    double LastAudioSendTime = 0.0;
    double Event400SendTime = 0.0;
    double FirstASRServerFrameTime = 0.0;
    double ASRCompletionTime = 0.0;
    bool bEvent400SnapshotValid = false;
    bool bSanitized451Logged = false;
    bool bSanitized459Logged = false;
};

struct FDoubaoInboundTransportDiagnostics
{
    uint64 ObserveFrame(int32 Bytes, const FString& FirstHeaderBytes, double Timestamp)
    {
        LastWSFrameSeq = ++InboundWebSocketFrameSequence;
        LastWSFrameTimestamp = Timestamp;
        LastWSFrameBytes = Bytes;
        LastWSFrameFirstHeaderBytes = FirstHeaderBytes;
        return LastWSFrameSeq;
    }

    void ObserveProtocolResult(
        bool bParseSuccess,
        int32 EventID,
        uint64 FrameSequence = 0,
        uint8 MessageType = 0,
        int32 PayloadBytes = 0)
    {
        if (!bParseSuccess)
        {
            ++ProtocolParseFailureCount;
            return;
        }

        ++ProtocolParseSuccessCount;
        LastParsedFrameSeq = FrameSequence;
        LastParsedMessageType = MessageType;
        LastParsedEventID = EventID;
        LastParsedPayloadBytes = PayloadBytes;
        if (EventID == 450 || EventID == 451 || EventID == 459)
        {
            ++ASREventCount;
        }
    }

    void Reset()
    {
        *this = FDoubaoInboundTransportDiagnostics();
    }

    uint64 InboundWebSocketFrameSequence = 0;
    uint64 LastWSFrameSeq = 0;
    double LastWSFrameTimestamp = 0.0;
    int32 LastWSFrameBytes = 0;
    FString LastWSFrameFirstHeaderBytes;
    uint64 ProtocolParseSuccessCount = 0;
    uint64 ProtocolParseFailureCount = 0;
    uint64 ASREventCount = 0;
    uint64 LastParsedFrameSeq = 0;
    uint8 LastParsedMessageType = 0;
    int32 LastParsedEventID = 0;
    int32 LastParsedPayloadBytes = 0;
};
