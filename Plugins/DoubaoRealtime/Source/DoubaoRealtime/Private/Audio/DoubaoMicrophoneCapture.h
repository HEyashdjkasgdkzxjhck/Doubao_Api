#pragma once

#include "CoreMinimal.h"
#include "AudioCaptureCore.h"
#include "Containers/Queue.h"
#include <atomic>

class FDoubaoAudioResampler;

struct FDoubaoMicrophoneStatistics
{
    uint64 CapturedFrames = 0;
    uint64 CapturedSamples = 0;
    uint64 PcmBytesGenerated = 0;
    uint64 PacketsQueued = 0;
    uint64 PacketsDequeued = 0;
    uint64 DiscardedPackets = 0;
    int32 SourceSampleRate = 0;
    int32 NumChannels = 0;
};

class FDoubaoMicrophoneCapture
{
public:
    FDoubaoMicrophoneCapture() = default;
    ~FDoubaoMicrophoneCapture();

    bool Start(FDoubaoAudioResampler& InResampler, FString& OutError);
    bool Restart(FString& OutError);
    void Stop();
    void Shutdown();
    bool DequeuePacket(TArray<uint8>& OutPacket);
    int32 DiscardPendingPackets();
    bool IsCapturing() const;
    bool IsStreamOpen() const;
    void SetAudioUploadEnabled(bool bEnabled);
    bool IsAudioUploadEnabled() const;
    FDoubaoMicrophoneStatistics GetStatistics() const;

private:
    bool OpenAndStart(FString& OutError);
    void HandleCapture(const void* AudioData, int32 NumFrames, int32 NumChannels, int32 SampleRate, bool bOverflow);
    void ClearPackets();

    Audio::FAudioCapture Capture;
    FDoubaoAudioResampler* Resampler = nullptr;
    TArray<int16> PacketSamples;
    TQueue<TArray<uint8>, EQueueMode::Spsc> PacketQueue;
    std::atomic<bool> bAcceptingAudio{false};
    std::atomic<bool> bAudioUploadEnabled{false};
    std::atomic<uint64> CapturedFrames{0};
    std::atomic<uint64> CapturedSamples{0};
    std::atomic<uint64> PcmBytesGenerated{0};
    std::atomic<uint64> PacketsQueued{0};
    std::atomic<uint64> PacketsDequeued{0};
    std::atomic<uint64> DiscardedPackets{0};
    std::atomic<int32> SourceSampleRate{0};
    std::atomic<int32> SourceChannels{0};
};
