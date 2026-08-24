#include "Network/DoubaoWebSocketClient.h"

#include "DoubaoRealtimeLog.h"
#include "HAL/PlatformTime.h"
#include "IWebSocket.h"
#include "Modules/ModuleManager.h"
#include "WebSocketsModule.h"

namespace
{
    FString FormatHeaderBytes(const void* Data, SIZE_T Size)
    {
        constexpr SIZE_T MaxHeaderBytes = 12;
        const SIZE_T Count = FMath::Min(Size, MaxHeaderBytes);
        const uint8* Bytes = static_cast<const uint8*>(Data);
        FString Result;
        for (SIZE_T Index = 0; Index < Count; ++Index)
        {
            if (!Result.IsEmpty())
            {
                Result += TEXT(" ");
            }
            Result += FString::Printf(TEXT("%02X"), Bytes[Index]);
        }
        return Result.IsEmpty() ? TEXT("<none>") : Result;
    }
}

FDoubaoWebSocketClient::~FDoubaoWebSocketClient()
{
    Shutdown();
}

void FDoubaoWebSocketClient::SetCallbacks(
    FConnectedCallback InConnected,
    FErrorCallback InError,
    FClosedCallback InClosed,
    FLevelZeroFrameCallback InLevelZeroFrame,
    FBinaryMessageCallback InBinaryMessage)
{
    ConnectedCallback = MoveTemp(InConnected);
    ErrorCallback = MoveTemp(InError);
    ClosedCallback = MoveTemp(InClosed);
    LevelZeroFrameCallback = MoveTemp(InLevelZeroFrame);
    BinaryMessageCallback = MoveTemp(InBinaryMessage);
}

bool FDoubaoWebSocketClient::Connect(const FDoubaoWebSocketConfig& Config, FString& OutError)
{
    if (Socket.IsValid())
    {
        OutError = TEXT("A WebSocket instance already exists");
        return false;
    }

    if (Config.Endpoint.IsEmpty() || Config.AppID.IsEmpty() || Config.AccessKey.IsEmpty() ||
        Config.ResourceID.IsEmpty() || Config.AppKey.IsEmpty() || Config.ConnectionID.IsEmpty())
    {
        OutError = TEXT("Endpoint, App ID, Access Key, Resource ID, App Key, and Connection ID are required");
        return false;
    }

    FWebSocketsModule& WebSocketsModule = FModuleManager::LoadModuleChecked<FWebSocketsModule>(TEXT("WebSockets"));

    TMap<FString, FString> Headers;
    Headers.Add(TEXT("X-Api-App-ID"), Config.AppID);
    Headers.Add(TEXT("X-Api-Access-Key"), Config.AccessKey);
    Headers.Add(TEXT("X-Api-Resource-Id"), Config.ResourceID);
    Headers.Add(TEXT("X-Api-App-Key"), Config.AppKey);
    Headers.Add(TEXT("X-Api-Connect-Id"), Config.ConnectionID);

    bShuttingDown = false;
    ResetFragmentBuffer();
    Socket = WebSocketsModule.CreateWebSocket(Config.Endpoint, FString(), Headers);
    BindDelegates();

    UE_LOG(LogDoubaoRealtime, Log, TEXT("WebSocket Connecting Endpoint=%s ConnectionID=%s"), *Config.Endpoint, *Config.ConnectionID);
    Socket->Connect();
    return true;
}

void FDoubaoWebSocketClient::Disconnect(int32 Code, const FString& Reason)
{
    if (!Socket.IsValid())
    {
        return;
    }

    if (Socket->IsConnected())
    {
        Socket->Close(Code, Reason);
    }
    else
    {
        UnbindDelegates();
        Socket.Reset();
        ResetFragmentBuffer();
    }
}

void FDoubaoWebSocketClient::Shutdown()
{
    bShuttingDown = true;
    if (Socket.IsValid())
    {
        UnbindDelegates();
        if (Socket->IsConnected())
        {
            Socket->Close(1000, TEXT("Subsystem shutdown"));
        }
        Socket.Reset();
    }
    ResetFragmentBuffer();
}

bool FDoubaoWebSocketClient::SendBinary(
    TConstArrayView<uint8> Data,
    FString& OutError,
    int32 EventID,
    uint64 OutboundSequence,
    int32 PayloadBytes)
{
    if (!Socket.IsValid() || !Socket->IsConnected())
    {
        OutError = TEXT("WebSocket is not connected");
        return false;
    }

    if (Data.IsEmpty())
    {
        OutError = TEXT("Cannot send an empty binary frame");
        return false;
    }

    Socket->Send(Data.GetData(), static_cast<SIZE_T>(Data.Num()), true);
    LastOutboundSequence = OutboundSequence;
    if (EventID == 400)
    {
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("TX WS ENQUEUE Event=400 OutboundSeq=%llu PayloadBytes=%d FrameBytes=%d ThreadId=%u WebSocketConnected=true Timestamp=%.6f WriteCompletionObservable=NO"),
            OutboundSequence,
            PayloadBytes,
            Data.Num(),
            FPlatformTLS::GetCurrentThreadId(),
            FPlatformTime::Seconds());
    }
    return true;
}

bool FDoubaoWebSocketClient::IsConnected() const
{
    return Socket.IsValid() && Socket->IsConnected();
}

void FDoubaoWebSocketClient::BindDelegates()
{
    check(Socket.IsValid());
    ConnectedHandle = Socket->OnConnected().AddRaw(this, &FDoubaoWebSocketClient::HandleConnected);
    ConnectionErrorHandle = Socket->OnConnectionError().AddRaw(this, &FDoubaoWebSocketClient::HandleConnectionError);
    ClosedHandle = Socket->OnClosed().AddRaw(this, &FDoubaoWebSocketClient::HandleClosed);
    MessageHandle = Socket->OnMessage().AddRaw(this, &FDoubaoWebSocketClient::HandleTextMessage);
    BinaryMessageHandle = Socket->OnBinaryMessage().AddRaw(this, &FDoubaoWebSocketClient::HandleBinaryMessage);
}

void FDoubaoWebSocketClient::UnbindDelegates()
{
    if (!Socket.IsValid())
    {
        return;
    }

    Socket->OnConnected().Remove(ConnectedHandle);
    Socket->OnConnectionError().Remove(ConnectionErrorHandle);
    Socket->OnClosed().Remove(ClosedHandle);
    Socket->OnMessage().Remove(MessageHandle);
    Socket->OnBinaryMessage().Remove(BinaryMessageHandle);
    ConnectedHandle.Reset();
    ConnectionErrorHandle.Reset();
    ClosedHandle.Reset();
    MessageHandle.Reset();
    BinaryMessageHandle.Reset();
}

void FDoubaoWebSocketClient::HandleConnected()
{
    UE_LOG(LogDoubaoRealtime, Log, TEXT("WebSocket Connected"));
    UE_LOG(LogDoubaoRealtime, Log,
        TEXT("Doubao Connection Trace X-Tt-Logid=<unavailable> LOGID_CAPTURE_SUPPORTED=NO Reason=UE_IWebSocket_has_no_public_response_header_API"));
    if (!bShuttingDown && ConnectedCallback)
    {
        ConnectedCallback();
    }
}

void FDoubaoWebSocketClient::HandleConnectionError(const FString& Error)
{
    UE_LOG(LogDoubaoRealtime, Error,
        TEXT("WEBSOCKET CONNECTION ERROR Timestamp=%.6f LastOutboundSeq=%llu LastInboundFrameSeq=%llu Message=%s"),
        FPlatformTime::Seconds(), LastOutboundSequence, InboundWebSocketFrameSequence, *Error);
    if (!bShuttingDown && ErrorCallback)
    {
        ErrorCallback(Error);
    }
}

void FDoubaoWebSocketClient::HandleClosed(int32 StatusCode, const FString& Reason, bool bWasClean)
{
    UE_LOG(LogDoubaoRealtime, Log, TEXT("WebSocket closed Code=%d Clean=%s Reason=%s"), StatusCode, bWasClean ? TEXT("true") : TEXT("false"), *Reason);
    if (!bShuttingDown && ClosedCallback)
    {
        ClosedCallback(StatusCode, Reason, bWasClean);
    }

    UnbindDelegates();
    Socket.Reset();
    ResetFragmentBuffer();
}

void FDoubaoWebSocketClient::HandleTextMessage(const FString& Message)
{
    UE_LOG(LogDoubaoRealtime, Warning, TEXT("Ignoring unexpected text WebSocket message (%d characters); Doubao protocol requires binary frames"), Message.Len());
}

void FDoubaoWebSocketClient::HandleBinaryMessage(const void* Data, SIZE_T Size, bool bIsLastFragment)
{
    if (bShuttingDown)
    {
        return;
    }

    TArray<uint8> CompletedMessage;
    FString AssemblyError;
    FDoubaoFragmentAssemblyResult AssemblyResult;
    FDoubaoWebSocketLevelZeroFrame FrameTrace;
    FrameTrace.FrameSequence = ++InboundWebSocketFrameSequence;
    FrameTrace.FragmentBytes = Size <= static_cast<SIZE_T>(MAX_int32) ? static_cast<int32>(Size) : MAX_int32;
    FrameTrace.bIsFinalFragment = bIsLastFragment;
    FrameTrace.Timestamp = FPlatformTime::Seconds();
    FrameTrace.ThreadID = FPlatformTLS::GetCurrentThreadId();
    FrameTrace.bGameThread = IsInGameThread();
    FrameTrace.FirstHeaderBytes = Data && Size > 0 ? FormatHeaderBytes(Data, Size) : TEXT("<none>");
    {
        FScopeLock Lock(&FragmentMutex);
        FragmentAssembler.Append(
            Data, Size, bIsLastFragment, CompletedMessage, AssemblyResult, AssemblyError);
    }

    FrameTrace.AssemblyID = AssemblyResult.AssemblyID;
    FrameTrace.FragmentIndex = AssemblyResult.FragmentIndex;
    FrameTrace.AccumulatedBytes = AssemblyResult.AccumulatedBytes;
    if (LevelZeroFrameCallback)
    {
        LevelZeroFrameCallback(FrameTrace);
    }

    if (!AssemblyError.IsEmpty())
    {
        UE_LOG(LogDoubaoRealtime, Warning,
            TEXT("RX WS FRAGMENT ASSEMBLY FAILURE FrameSeq=%llu Bytes=%" SIZE_T_FMT " IsFinalFragment=%s FirstHeaderBytes=%s Error=%s"),
            FrameTrace.FrameSequence, Size, bIsLastFragment ? TEXT("true") : TEXT("false"),
            *FrameTrace.FirstHeaderBytes, *AssemblyError);
        if (ErrorCallback)
        {
            ErrorCallback(AssemblyError);
        }
        return;
    }

    if (!CompletedMessage.IsEmpty() && BinaryMessageCallback)
    {
        FDoubaoCompletedWebSocketMessage Message;
        Message.Bytes = MoveTemp(CompletedMessage);
        Message.LastFrameSequence = FrameTrace.FrameSequence;
        Message.AssemblyID = AssemblyResult.AssemblyID;
        Message.FragmentCount = AssemblyResult.FragmentCount;
        Message.CompletionTimestamp = FrameTrace.Timestamp;
        BinaryMessageCallback(MoveTemp(Message));
    }
}

void FDoubaoWebSocketClient::ResetFragmentBuffer()
{
    FScopeLock Lock(&FragmentMutex);
    FragmentAssembler.Reset();
    InboundWebSocketFrameSequence = 0;
    LastOutboundSequence = 0;
}
