#include "DoubaoRealtimeBlueprintLibrary.h"

#include "DoubaoRealtimeSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

UDoubaoRealtimeSubsystem* UDoubaoRealtimeBlueprintLibrary::GetDoubaoRealtimeSubsystem(const UObject* WorldContextObject)
{
    if (!WorldContextObject)
    {
        return nullptr;
    }

    const UWorld* World = WorldContextObject->GetWorld();
    UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
    return GameInstance ? GameInstance->GetSubsystem<UDoubaoRealtimeSubsystem>() : nullptr;
}
