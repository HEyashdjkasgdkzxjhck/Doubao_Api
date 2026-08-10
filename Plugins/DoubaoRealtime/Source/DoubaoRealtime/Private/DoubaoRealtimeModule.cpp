#include "Modules/ModuleManager.h"

#include "DoubaoRealtimeLog.h"

DEFINE_LOG_CATEGORY(LogDoubaoRealtime);

class FDoubaoRealtimeModule final : public IModuleInterface
{
public:
    virtual void StartupModule() override
    {
        UE_LOG(LogDoubaoRealtime, Log, TEXT("Doubao Realtime module started"));
    }

    virtual void ShutdownModule() override
    {
        UE_LOG(LogDoubaoRealtime, Log, TEXT("Doubao Realtime module shut down"));
    }
};

IMPLEMENT_MODULE(FDoubaoRealtimeModule, DoubaoRealtime)
