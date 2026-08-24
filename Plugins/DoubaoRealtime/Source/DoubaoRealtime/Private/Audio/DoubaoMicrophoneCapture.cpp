#include "Audio/DoubaoMicrophoneCapture.h"

#include "Audio/DoubaoAudioResampler.h"
#include "DoubaoRealtimeLog.h"

FDoubaoMicrophoneCapture::~FDoubaoMicrophoneCapture()
{
    Shutdown();
}

bool FDoubaoMicrophoneCapture::Start(FDoubaoAudioResampler& InResampler, FString& OutError)
{
    OutError.Reset();
    if (Capture.IsCapturing())
    {
        return true;
    }

    Resampler = &InResampler;
    bAudioUploadEnabled.store(false, std::memory_order_release);
    Resampler->Reset();
    PacketSamples.Reset();
    PacketSamples.Reserve(640);
    ClearPackets();
    CapturedFrames.store(0, std::memory_order_relaxed);
    CapturedSamples.store(0, std::memory_order_relaxed);
    PcmBytesGenerated.store(0, std::memory_order_relaxed);
    PacketsQueued.store(0, std::memory_order_relaxed);
    PacketsDequeued.store(0, std::memory_order_relaxed);
    DiscardedPackets.store(0, std::memory_order_relaxed);
    SourceSampleRate.store(0, std::memory_order_relaxed);
    SourceChannels.store(0, std::memory_order_relaxed);

    return OpenAndStart(OutError);
}

bool FDoubaoMicrophoneCapture::Restart(FString& OutError)
{
    OutError.Reset();
    FDoubaoAudioResampler* ActiveResampler = Resampler;
    if (!ActiveResampler)
    {
        OutError = TEXT("Cannot restart audio capture without an active resampler");
        return false;
    }

    Shutdown();
    return Start(*ActiveResampler, OutError);
}

bool FDoubaoMicrophoneCapture::OpenAndStart(FString& OutError)
{
    int32 CaptureDeviceIndex = Audio::DefaultDeviceIndex;
    Audio::FCaptureDeviceInfo DeviceInfo;
    if (Capture.GetCaptureDeviceInfo(DeviceInfo))
    {
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("AudioCapture Device Name=%s DeviceId=%s PreferredSampleRate=%d NumChannels=%d"),
            *DeviceInfo.DeviceName, *DeviceInfo.DeviceId, DeviceInfo.PreferredSampleRate, DeviceInfo.InputChannels);
    }
    else
    {
        UE_LOG(LogDoubaoRealtime, Warning, TEXT("AudioCapture default device information is unavailable"));

        TArray<Audio::FCaptureDeviceInfo> ActiveDevices;
        const int32 NumActiveDevices = Capture.GetCaptureDevicesAvailable(ActiveDevices);
        if (NumActiveDevices > 0 && !ActiveDevices.IsEmpty())
        {
            CaptureDeviceIndex = 0;
            DeviceInfo = ActiveDevices[0];
            UE_LOG(LogDoubaoRealtime, Warning,
                TEXT("AudioCapture falling back to active input DeviceIndex=%d Name=%s PreferredSampleRate=%d NumChannels=%d"),
                CaptureDeviceIndex, *DeviceInfo.DeviceName, DeviceInfo.PreferredSampleRate, DeviceInfo.InputChannels);
        }
        else
        {
            UE_LOG(LogDoubaoRealtime, Error, TEXT("AudioCapture found no active input devices"));
        }
    }

    if (!Capture.IsStreamOpen())
    {
        Audio::FAudioCaptureDeviceParams Params;
        Params.DeviceIndex = CaptureDeviceIndex;
        Params.PCMAudioEncoding = Audio::EPCMAudioEncoding::FLOATING_POINT_32;
        const Audio::FOnAudioCaptureFunction Callback =
            [this](const void* AudioData, int32 NumFrames, int32 NumChannels, int32 SampleRate, double, bool bOverflow)
            {
                HandleCapture(AudioData, NumFrames, NumChannels, SampleRate, bOverflow);
            };

        constexpr uint32 DesiredFramesPerBuffer = 320;
        if (!Capture.OpenAudioCaptureStream(Params, Callback, DesiredFramesPerBuffer))
        {
            OutError = CaptureDeviceIndex == Audio::DefaultDeviceIndex
                ? TEXT("Unable to open the default audio capture stream")
                : FString::Printf(TEXT("Unable to open active audio capture device index %d"), CaptureDeviceIndex);
            Resampler = nullptr;
            return false;
        }
    }

    bAcceptingAudio.store(true, std::memory_order_release);
    if (!Capture.StartStream())
    {
        bAcceptingAudio.store(false, std::memory_order_release);
        OutError = TEXT("Unable to start the audio capture stream");
        return false;
    }
    return true;
}

void FDoubaoMicrophoneCapture::Stop()
{
    bAudioUploadEnabled.store(false, std::memory_order_release);
    bAcceptingAudio.store(false, std::memory_order_release);
    if (Capture.IsCapturing())
    {
        Capture.StopStream();
    }
    PacketSamples.Reset();
    if (Resampler)
    {
        Resampler->Reset();
    }
}

void FDoubaoMicrophoneCapture::Shutdown()
{
    Stop();
    if (Capture.IsStreamOpen())
    {
        Capture.CloseStream();
    }
    ClearPackets();
    Resampler = nullptr;
}

bool FDoubaoMicrophoneCapture::DequeuePacket(TArray<uint8>& OutPacket)
{
    if (!PacketQueue.Dequeue(OutPacket))
    {
        return false;
    }
    PacketsDequeued.fetch_add(1, std::memory_order_relaxed);
    return true;
}

int32 FDoubaoMicrophoneCapture::DiscardPendingPackets()
{
    int32 Discarded = 0;
    TArray<uint8> Packet;
    while (PacketQueue.Dequeue(Packet))
    {
        ++Discarded;
        Packet.Reset();
    }
    DiscardedPackets.fetch_add(static_cast<uint64>(Discarded), std::memory_order_relaxed);
    return Discarded;
}

bool FDoubaoMicrophoneCapture::IsCapturing() const
{
    return Capture.IsCapturing();
}

bool FDoubaoMicrophoneCapture::IsStreamOpen() const
{
    return Capture.IsStreamOpen();
}

bool FDoubaoMicrophoneCapture::IsAudioUploadEnabled() const
{
    return bAudioUploadEnabled.load(std::memory_order_acquire);
}

void FDoubaoMicrophoneCapture::SetAudioUploadEnabled(bool bEnabled)
{
    bAudioUploadEnabled.store(bEnabled, std::memory_order_release);
}

FDoubaoMicrophoneStatistics FDoubaoMicrophoneCapture::GetStatistics() const
{
    FDoubaoMicrophoneStatistics Result;
    Result.CapturedFrames = CapturedFrames.load(std::memory_order_relaxed);
    Result.CapturedSamples = CapturedSamples.load(std::memory_order_relaxed);
    Result.PcmBytesGenerated = PcmBytesGenerated.load(std::memory_order_relaxed);
    Result.PacketsQueued = PacketsQueued.load(std::memory_order_relaxed);
    Result.PacketsDequeued = PacketsDequeued.load(std::memory_order_relaxed);
    Result.DiscardedPackets = DiscardedPackets.load(std::memory_order_relaxed);
    Result.SourceSampleRate = SourceSampleRate.load(std::memory_order_relaxed);
    Result.NumChannels = SourceChannels.load(std::memory_order_relaxed);
    return Result;
}

void FDoubaoMicrophoneCapture::HandleCapture(
    const void* AudioData,
    int32 NumFrames,
    int32 NumChannels,
    int32 SampleRate,
    bool bOverflow)
{
    if (!bAcceptingAudio.load(std::memory_order_acquire) || !Resampler || !AudioData)
    {
        return;
    }

    CapturedFrames.fetch_add(static_cast<uint64>(NumFrames), std::memory_order_relaxed);
    CapturedSamples.fetch_add(static_cast<uint64>(NumFrames) * static_cast<uint64>(NumChannels), std::memory_order_relaxed);
    SourceSampleRate.store(SampleRate, std::memory_order_relaxed);
    SourceChannels.store(NumChannels, std::memory_order_relaxed);

    if (bOverflow)
    {
        PacketSamples.Reset();
        Resampler->Reset();
    }

    TArray<int16> Converted;
    Resampler->Process(static_cast<const float*>(AudioData), NumFrames, NumChannels, SampleRate, Converted);
    PcmBytesGenerated.fetch_add(static_cast<uint64>(Converted.Num()) * sizeof(int16), std::memory_order_relaxed);

    PacketSamples.Append(Converted);

    constexpr int32 SamplesPerPacket = 320;
    constexpr int32 BytesPerPacket = SamplesPerPacket * sizeof(int16);
    while (PacketSamples.Num() >= SamplesPerPacket)
    {
        TArray<uint8> Packet;
        Packet.SetNumUninitialized(BytesPerPacket);
        for (int32 Index = 0; Index < SamplesPerPacket; ++Index)
        {
            const uint16 Sample = static_cast<uint16>(PacketSamples[Index]);
            Packet[Index * 2] = static_cast<uint8>(Sample & 0xFF);
            Packet[Index * 2 + 1] = static_cast<uint8>((Sample >> 8) & 0xFF);
        }
        PacketSamples.RemoveAt(0, SamplesPerPacket, EAllowShrinking::No);
        PacketQueue.Enqueue(MoveTemp(Packet));
        PacketsQueued.fetch_add(1, std::memory_order_relaxed);
    }
}

void FDoubaoMicrophoneCapture::ClearPackets()
{
    TArray<uint8> Discarded;
    while (PacketQueue.Dequeue(Discarded))
    {
        Discarded.Reset();
    }
}
