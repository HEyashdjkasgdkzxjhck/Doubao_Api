#include "Protocol/DoubaoSessionPayload.h"

#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"

FString FDoubaoSessionPayload::Build(const FDoubaoSessionPayloadConfig& Config)
{
    const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    const TSharedRef<FJsonObject> Asr = MakeShared<FJsonObject>();
    const TSharedRef<FJsonObject> AsrAudio = MakeShared<FJsonObject>();
    AsrAudio->SetStringField(TEXT("format"), TEXT("pcm"));
    AsrAudio->SetNumberField(TEXT("sample_rate"), 16000);
    AsrAudio->SetNumberField(TEXT("channel"), 1);
    Asr->SetObjectField(TEXT("extra"), MakeShared<FJsonObject>());
    Asr->SetObjectField(TEXT("audio_info"), AsrAudio);

    const TSharedRef<FJsonObject> Dialog = MakeShared<FJsonObject>();
    const TSharedRef<FJsonObject> DialogExtra = MakeShared<FJsonObject>();
    Dialog->SetStringField(TEXT("bot_name"), Config.BotName);
    Dialog->SetStringField(TEXT("system_role"), Config.SystemRole);
    Dialog->SetStringField(TEXT("speaking_style"), Config.SpeakingStyle);
    DialogExtra->SetStringField(TEXT("input_mod"), Config.InputMode);
    DialogExtra->SetBoolField(TEXT("enable_loudness_norm"), Config.bEnableLoudnessNormalization);
    DialogExtra->SetBoolField(TEXT("enable_conversation_truncate"), Config.bEnableConversationTruncate);
    DialogExtra->SetBoolField(TEXT("enable_web_search"), Config.bEnableWebSearch);
    DialogExtra->SetStringField(TEXT("model"), Config.Model);
    Dialog->SetObjectField(TEXT("extra"), DialogExtra);

    const TSharedRef<FJsonObject> Tts = MakeShared<FJsonObject>();
    const TSharedRef<FJsonObject> AudioConfig = MakeShared<FJsonObject>();
    Tts->SetStringField(TEXT("speaker"), Config.Speaker);
    Tts->SetObjectField(TEXT("extra"), MakeShared<FJsonObject>());
    AudioConfig->SetNumberField(TEXT("channel"), 1);
    AudioConfig->SetStringField(TEXT("format"), TEXT("pcm_s16le"));
    AudioConfig->SetNumberField(TEXT("sample_rate"), Config.OutputSampleRate);
    AudioConfig->SetNumberField(TEXT("speech_rate"), Config.SpeechRate);
    AudioConfig->SetNumberField(TEXT("loudness_rate"), Config.LoudnessRate);
    Tts->SetObjectField(TEXT("audio_config"), AudioConfig);

    Root->SetObjectField(TEXT("asr"), Asr);
    Root->SetObjectField(TEXT("dialog"), Dialog);
    Root->SetObjectField(TEXT("tts"), Tts);

    FString Result;
    const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Result);
    FJsonSerializer::Serialize(Root, Writer);
    return Result;
}
