#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Network/DoubaoReconnectPolicy.h"
#include "Session/DoubaoLocalConversationPause.h"

#define DOUBAO_EXPIRED_TEST(ClassName, TestName) \
    IMPLEMENT_SIMPLE_AUTOMATION_TEST(ClassName, "DoubaoRealtime.ConnectionExpired." TestName, \
        EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

DOUBAO_EXPIRED_TEST(FDoubaoExpiredExactTest, "Clean1000SchedulesReconnect")
bool FDoubaoExpiredExactTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("Remote expiration reconnects"),
        FDoubaoReconnectPolicy::ShouldReconnectAfterClose(
            1000, TEXT("connection expired"), true, false));
    return true;
}

DOUBAO_EXPIRED_TEST(FDoubaoExpiredCaseTest, "ReasonMatchIsCaseInsensitive")
bool FDoubaoExpiredCaseTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("Capitalized reason matches"),
        FDoubaoReconnectPolicy::IsRemoteConnectionExpiration(
            1000, TEXT("Connection Expired"), false));
    return true;
}

DOUBAO_EXPIRED_TEST(FDoubaoExpiredSuffixTest, "ReasonAllowsServerSuffix")
bool FDoubaoExpiredSuffixTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("Reason substring matches"),
        FDoubaoReconnectPolicy::IsRemoteConnectionExpiration(
            1000, TEXT("connection expired by server."), false));
    return true;
}

DOUBAO_EXPIRED_TEST(FDoubaoNormalCleanCloseTest, "OtherClean1000DoesNotReconnect")
bool FDoubaoNormalCleanCloseTest::RunTest(const FString& Parameters)
{
    TestFalse(TEXT("Normal clean closure is unchanged"),
        FDoubaoReconnectPolicy::ShouldReconnectAfterClose(
            1000, TEXT("normal closure"), true, false));
    return true;
}

DOUBAO_EXPIRED_TEST(FDoubaoClientExpiredCloseTest, "ClientRequestedExpirationDoesNotReconnect")
bool FDoubaoClientExpiredCloseTest::RunTest(const FString& Parameters)
{
    TestFalse(TEXT("Client close intent wins over reason"),
        FDoubaoReconnectPolicy::ShouldReconnectAfterClose(
            1000, TEXT("connection expired"), true, true));
    return true;
}

DOUBAO_EXPIRED_TEST(FDoubaoUnexpected1006Test, "Existing1006BehaviorRemains")
bool FDoubaoUnexpected1006Test::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("Unclean 1006 still reconnects"),
        FDoubaoReconnectPolicy::ShouldReconnectAfterClose(
            1006, TEXT("abnormal closure"), false, false));
    return true;
}

DOUBAO_EXPIRED_TEST(FDoubaoDisconnect1006Test, "UserDisconnectNeverReconnects")
bool FDoubaoDisconnect1006Test::RunTest(const FString& Parameters)
{
    TestFalse(TEXT("User close never reconnects, even if unclean"),
        FDoubaoReconnectPolicy::ShouldReconnectAfterClose(
            1006, TEXT("abnormal closure"), false, true));
    return true;
}

DOUBAO_EXPIRED_TEST(FDoubaoTeardownCloseTest, "TeardownDoesNotReconnect")
bool FDoubaoTeardownCloseTest::RunTest(const FString& Parameters)
{
    TestFalse(TEXT("Teardown client-close flag blocks reconnect"),
        FDoubaoReconnectPolicy::CanSchedule(true, false));
    return true;
}

DOUBAO_EXPIRED_TEST(FDoubaoDuplicateScheduleTest, "DuplicateReconnectTimerIsBlocked")
bool FDoubaoDuplicateScheduleTest::RunTest(const FString& Parameters)
{
    TestFalse(TEXT("Existing reconnect handle blocks another timer"),
        FDoubaoReconnectPolicy::CanSchedule(false, true));
    return true;
}

DOUBAO_EXPIRED_TEST(FDoubaoFirstScheduleTest, "FirstReconnectTimerIsAllowed")
bool FDoubaoFirstScheduleTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("First remote reconnect can schedule"),
        FDoubaoReconnectPolicy::CanSchedule(false, false));
    return true;
}

DOUBAO_EXPIRED_TEST(FDoubaoOtherStatusTest, "ExpiredTextRequiresStatus1000")
bool FDoubaoOtherStatusTest::RunTest(const FString& Parameters)
{
    TestFalse(TEXT("Clean non-1000 close is not reclassified"),
        FDoubaoReconnectPolicy::ShouldReconnectAfterClose(
            1001, TEXT("connection expired"), true, false));
    return true;
}

DOUBAO_EXPIRED_TEST(FDoubaoClean1006Test, "CleanCloseDoesNotUse1006CodeAlone")
bool FDoubaoClean1006Test::RunTest(const FString& Parameters)
{
    TestFalse(TEXT("Existing policy is based on unclean close"),
        FDoubaoReconnectPolicy::ShouldReconnectAfterClose(
            1006, TEXT("normal closure"), true, false));
    return true;
}

DOUBAO_EXPIRED_TEST(FDoubaoExpiredPausedRecoveryTest, "PauseStateSurvivesReconnectSession")
bool FDoubaoExpiredPausedRecoveryTest::RunTest(const FString& Parameters)
{
    FDoubaoLocalConversationPause Pause;
    Pause.Pause(false);
    Pause.BeginRecoverySession();
    TestTrue(TEXT("Reconnect-restored Session stays paused"), Pause.IsPaused());
    return true;
}

DOUBAO_EXPIRED_TEST(FDoubaoExpiredUnpausedRecoveryTest, "UnpausedStateSurvivesReconnectSession")
bool FDoubaoExpiredUnpausedRecoveryTest::RunTest(const FString& Parameters)
{
    FDoubaoLocalConversationPause Pause;
    Pause.BeginRecoverySession();
    TestFalse(TEXT("Reconnect does not invent pause state"), Pause.IsPaused());
    return true;
}

#undef DOUBAO_EXPIRED_TEST

#endif
