#pragma once

#include "CoreMinimal.h"

struct FDoubaoFragmentAssemblyResult
{
    uint64 AssemblyID = 0;
    int32 FragmentIndex = 0;
    int32 FragmentCount = 0;
    int32 AccumulatedBytes = 0;
    bool bMessageComplete = false;
};

class FDoubaoWebSocketFragmentAssembler
{
public:
    static constexpr int32 MaxAssembledMessageBytes = 32 * 1024 * 1024;

    bool Append(
        const void* Data,
        SIZE_T Size,
        bool bIsLastFragment,
        TArray<uint8>& OutCompletedMessage,
        FDoubaoFragmentAssemblyResult& OutResult,
        FString& OutError)
    {
        OutCompletedMessage.Reset();
        OutResult = FDoubaoFragmentAssemblyResult();
        OutError.Reset();

        if (!Data || Size == 0)
        {
            OutError = TEXT("Incoming binary WebSocket fragment is empty");
            return false;
        }
        if (Size > static_cast<SIZE_T>(MAX_int32) ||
            Buffer.Num() > MaxAssembledMessageBytes - static_cast<int32>(Size))
        {
            Reset();
            OutError = TEXT("Incoming binary WebSocket message exceeded the 32 MiB safety limit");
            return false;
        }

        if (Buffer.IsEmpty())
        {
            ++AssemblySequence;
            FragmentCount = 0;
        }
        ++FragmentCount;
        Buffer.Append(static_cast<const uint8*>(Data), static_cast<int32>(Size));

        OutResult.AssemblyID = AssemblySequence;
        OutResult.FragmentIndex = FragmentCount;
        OutResult.FragmentCount = FragmentCount;
        OutResult.AccumulatedBytes = Buffer.Num();
        OutResult.bMessageComplete = bIsLastFragment;
        if (bIsLastFragment)
        {
            OutCompletedMessage = MoveTemp(Buffer);
            Buffer.Reset();
            Buffer.Reserve(64 * 1024);
            FragmentCount = 0;
        }
        return true;
    }

    void Reset()
    {
        Buffer.Reset();
        Buffer.Reserve(64 * 1024);
        FragmentCount = 0;
    }

private:
    TArray<uint8> Buffer;
    uint64 AssemblySequence = 0;
    int32 FragmentCount = 0;
};

