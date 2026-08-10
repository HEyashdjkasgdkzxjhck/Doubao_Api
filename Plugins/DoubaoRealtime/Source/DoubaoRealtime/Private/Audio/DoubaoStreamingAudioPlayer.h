#pragma once

#include "CoreMinimal.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundWaveProcedural.h"
#include "UObject/StrongObjectPtr.h"

class FDoubaoStreamingAudioPlayer
{
public:
    FDoubaoStreamingAudioPlayer() = default;
    ~FDoubaoStreamingAudioPlayer();

    bool Initialize(UObject* WorldContextObject, int32 SampleRate, FString& OutError);
    void QueuePcm16(TConstArrayView<uint8> PcmBytes);
    void StopAndClear();
    void Shutdown();

private:
    TStrongObjectPtr<USoundWaveProcedural> SoundWave;
    TStrongObjectPtr<UAudioComponent> AudioComponent;
};
