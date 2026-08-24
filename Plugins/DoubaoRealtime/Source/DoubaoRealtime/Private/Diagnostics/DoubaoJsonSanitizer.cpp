#include "Diagnostics/DoubaoJsonSanitizer.h"

#include "Dom/JsonObject.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
    void SanitizeValue(const TSharedPtr<FJsonValue>& Value);

    bool IsSensitiveField(const FString& Key)
    {
        FString Lower = Key.ToLower();
        Lower.ReplaceInline(TEXT("-"), TEXT(""));
        Lower.ReplaceInline(TEXT("_"), TEXT(""));
        return Lower.Contains(TEXT("token")) || Lower.Contains(TEXT("credential")) ||
            Lower.Contains(TEXT("accesskey")) || Lower.Contains(TEXT("secret")) ||
            Lower.Contains(TEXT("authorization")) || Lower.Contains(TEXT("bearer")) ||
            Lower.Contains(TEXT("cookie")) || Lower.Contains(TEXT("password"));
    }

    void SanitizeObject(const TSharedPtr<FJsonObject>& Object)
    {
        if (!Object.IsValid())
        {
            return;
        }
        for (TPair<FString, TSharedPtr<FJsonValue>>& Pair : Object->Values)
        {
            if (IsSensitiveField(Pair.Key))
            {
                Pair.Value = MakeShared<FJsonValueString>(TEXT("<redacted>"));
                continue;
            }
            SanitizeValue(Pair.Value);
        }
    }

    void SanitizeValue(const TSharedPtr<FJsonValue>& Value)
    {
        if (!Value.IsValid())
        {
            return;
        }
        if (Value->Type == EJson::Object)
        {
            SanitizeObject(Value->AsObject());
        }
        else if (Value->Type == EJson::Array)
        {
            for (const TSharedPtr<FJsonValue>& Item : Value->AsArray())
            {
                SanitizeValue(Item);
            }
        }
    }
}

FString FDoubaoJsonSanitizer::Sanitize(const FString& Json)
{
    TSharedPtr<FJsonObject> Root;
    const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
    if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
    {
        return TEXT("<invalid-json>");
    }

    SanitizeObject(Root);
    FString Result;
    const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
        TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Result);
    FJsonSerializer::Serialize(Root.ToSharedRef(), Writer);
    return Result;
}
