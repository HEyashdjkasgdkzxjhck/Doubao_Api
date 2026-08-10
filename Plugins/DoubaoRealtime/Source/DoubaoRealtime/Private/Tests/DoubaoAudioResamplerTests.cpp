#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Audio/DoubaoAudioResampler.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FDoubaoAudioResamplerTest,
    "DoubaoRealtime.Audio.Resampler48kStereoTo16kMono",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDoubaoAudioResamplerTest::RunTest(const FString& Parameters)
{
    TArray<float> Stereo;
    Stereo.SetNumUninitialized(480 * 2);
    for (int32 Frame = 0; Frame < 480; ++Frame)
    {
        Stereo[Frame * 2] = 0.5f;
        Stereo[Frame * 2 + 1] = -0.5f;
    }

    FDoubaoAudioResampler Resampler;
    TArray<int16> Output;
    Resampler.Process(Stereo.GetData(), 480, 2, 48000, Output);

    TestTrue(TEXT("10 ms at 48 kHz produces approximately 160 output samples"), Output.Num() >= 159 && Output.Num() <= 160);
    bool bAllSilent = true;
    for (const int16 Sample : Output)
    {
        bAllSilent &= Sample == 0;
    }
    TestTrue(TEXT("Opposite stereo channels downmix to silence"), bAllSilent);
    return true;
}

#endif
