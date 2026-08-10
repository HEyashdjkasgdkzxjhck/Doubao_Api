#include "Audio/DoubaoStreamingAudioPlayer.h"

#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundWaveProcedural.h"

FDoubaoStreamingAudioPlayer::~FDoubaoStreamingAudioPlayer()
{
    Shutdown();
}

bool FDoubaoStreamingAudioPlayer::Initialize(UObject* WorldContextObject, int32 SampleRate, FString& OutError)
{
    Shutdown();
    OutError.Reset();
    if (!WorldContextObject || SampleRate <= 0)
    {
        OutError = TEXT("A valid world context and output sample rate are required");
        return false;
    }

    USoundWaveProcedural* NewSoundWave = NewObject<USoundWaveProcedural>(WorldContextObject);
    NewSoundWave->SetSampleRate(SampleRate);
    NewSoundWave->NumChannels = 1;
    NewSoundWave->Duration = INDEFINITELY_LOOPING_DURATION;
    NewSoundWave->SoundGroup = SOUNDGROUP_Voice;
    NewSoundWave->bCanProcessAsync = true;
    SoundWave = TStrongObjectPtr<USoundWaveProcedural>(NewSoundWave);

    UAudioComponent* NewAudioComponent = UGameplayStatics::CreateSound2D(
        WorldContextObject, NewSoundWave, 1.0f, 1.0f, 0.0f, nullptr, false, false);
    if (!NewAudioComponent)
    {
        SoundWave.Reset();
        OutError = TEXT("Unable to create the streaming audio component");
        return false;
    }
    AudioComponent = TStrongObjectPtr<UAudioComponent>(NewAudioComponent);
    return true;
}

void FDoubaoStreamingAudioPlayer::QueuePcm16(TConstArrayView<uint8> PcmBytes)
{
    if (!SoundWave.IsValid() || !AudioComponent.IsValid() || PcmBytes.Num() < 2)
    {
        return;
    }

    const int32 EvenByteCount = PcmBytes.Num() & ~1;
    SoundWave->QueueAudio(PcmBytes.GetData(), EvenByteCount);
    if (!AudioComponent->IsPlaying())
    {
        AudioComponent->Play();
    }
}

void FDoubaoStreamingAudioPlayer::StopAndClear()
{
    if (AudioComponent.IsValid())
    {
        AudioComponent->Stop();
    }
    if (SoundWave.IsValid())
    {
        SoundWave->ResetAudio();
    }
}

void FDoubaoStreamingAudioPlayer::Shutdown()
{
    StopAndClear();
    AudioComponent.Reset();
    SoundWave.Reset();
}
