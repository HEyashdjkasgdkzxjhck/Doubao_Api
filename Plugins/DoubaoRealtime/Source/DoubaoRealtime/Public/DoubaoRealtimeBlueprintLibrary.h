#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "DoubaoRealtimeBlueprintLibrary.generated.h"

class UDoubaoRealtimeSubsystem;

UCLASS()
class DOUBAOREALTIME_API UDoubaoRealtimeBlueprintLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintPure, Category="Doubao Realtime", meta=(WorldContext="WorldContextObject", DisplayName="Get Doubao Realtime Subsystem"))
    static UDoubaoRealtimeSubsystem* GetDoubaoRealtimeSubsystem(const UObject* WorldContextObject);
};
