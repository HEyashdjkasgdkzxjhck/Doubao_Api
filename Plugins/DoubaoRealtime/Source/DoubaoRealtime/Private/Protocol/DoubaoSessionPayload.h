#pragma once

#include "CoreMinimal.h"

struct FDoubaoSessionPayloadConfig
{
    FString BotName;
    FString SystemRole;
    FString SpeakingStyle;
    FString InputMode;
    FString Model;
    FString Speaker;
    int32 OutputSampleRate = 24000;
    int32 SpeechRate = 0;
    int32 LoudnessRate = 0;
    bool bEnableLoudnessNormalization = true;
    bool bEnableConversationTruncate = true;
    bool bEnableWebSearch = false;
};

class FDoubaoSessionPayload final
{
public:
    static FString Build(const FDoubaoSessionPayloadConfig& Config);
};
