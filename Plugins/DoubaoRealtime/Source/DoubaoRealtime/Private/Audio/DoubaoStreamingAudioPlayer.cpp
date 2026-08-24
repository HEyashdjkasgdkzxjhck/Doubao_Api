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
    NewSoundWave->OnSoundWaveProceduralUnderflow.BindRaw(
        this, &FDoubaoStreamingAudioPlayer::HandleProceduralUnderflow);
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
    bLocalAudioPlaying = false;
    bServerTTSActive.store(false, std::memory_order_release);
    bDrainObserved.store(false, std::memory_order_release);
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
    bLocalAudioPlaying = true;
    bDrainObserved.store(false, std::memory_order_release);
    if (!AudioComponent->IsPlaying())
    {
        AudioComponent->Play();
    }
}

bool FDoubaoStreamingAudioPlayer::RefreshPlaybackState(bool bInServerTTSActive)
{
    bServerTTSActive.store(bInServerTTSActive, std::memory_order_release);
    if (bInServerTTSActive)
    {
        bDrainObserved.store(false, std::memory_order_release);
    }

    if (!SoundWave.IsValid() || !AudioComponent.IsValid())
    {
        const bool bWasPlaying = bLocalAudioPlaying;
        bLocalAudioPlaying = false;
        return bWasPlaying;
    }

    const bool bAudioThreadObservedDrain =
        bDrainObserved.exchange(false, std::memory_order_acq_rel);
    if (!bInServerTTSActive && bLocalAudioPlaying &&
        (bAudioThreadObservedDrain ||
            (!AudioComponent->IsPlaying() && SoundWave->GetAvailableAudioByteCount() <= 0)))
    {
        AudioComponent->Stop();
        bLocalAudioPlaying = false;
        return true;
    }
    return false;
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
    bLocalAudioPlaying = false;
    bServerTTSActive.store(false, std::memory_order_release);
    bDrainObserved.store(false, std::memory_order_release);
}

void FDoubaoStreamingAudioPlayer::Shutdown()
{
    if (SoundWave.IsValid())
    {
        SoundWave->OnSoundWaveProceduralUnderflow.Unbind();
    }
    StopAndClear();
    AudioComponent.Reset();
    SoundWave.Reset();
    bLocalAudioPlaying = false;
}

bool FDoubaoStreamingAudioPlayer::IsLocalAudioPlaying() const
{
    return bLocalAudioPlaying;
}

int32 FDoubaoStreamingAudioPlayer::GetBufferedPCMBytes() const
{
    return bLocalAudioPlaying && SoundWave.IsValid() ? SoundWave->GetAvailableAudioByteCount() : 0;
}

void FDoubaoStreamingAudioPlayer::HandleProceduralUnderflow(
    USoundWaveProcedural* InSoundWave,
    int32 SamplesRequired)
{
    if (!bServerTTSActive.load(std::memory_order_acquire) &&
        InSoundWave && InSoundWave->GetAvailableAudioByteCount() <= 0)
    {
        bDrainObserved.store(true, std::memory_order_release);
    }
}
