#include "DoubaoRealtimeSettings.h"

#define LOCTEXT_NAMESPACE "DoubaoRealtimeSettings"

UDoubaoRealtimeSettings::UDoubaoRealtimeSettings()
{
    Endpoint = TEXT("wss://openspeech.bytedance.com/api/v3/realtime/dialogue");
    ResourceID = TEXT("volc.speech.dialog");
    AppKey = TEXT("PlgvMymc7f3tQnJ6");
    Model = TEXT("1.2.1.1");
    Speaker = TEXT("zh_female_vv_jupiter_bigtts");
    BotName = TEXT("数字孪生助手");
}

FName UDoubaoRealtimeSettings::GetCategoryName() const
{
    return TEXT("Plugins");
}

#if WITH_EDITOR
FText UDoubaoRealtimeSettings::GetSectionText() const
{
    return LOCTEXT("SectionText", "Doubao Realtime");
}
#endif

#undef LOCTEXT_NAMESPACE
