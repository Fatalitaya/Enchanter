#include "CommitCoordinator.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDCommitTest, "StrataDestruction.Runtime.Commit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDCommitTest::RunTest(const FString&)
{
    struct FMock final : SD::ISDGeometryBackend
    {
        bool bReady = true;
        bool bProbe = true;
        bool bSwapped = false;
        int32 Rollbacks = 0;
        int32 Retired = 0;
        bool Prepare() override { return bReady; }
        bool ActivateAndProbe() override { bSwapped = true; return bProbe; }
        void Rollback() override { bSwapped = false; ++Rollbacks; }
        void Retire() override { ++Retired; }
    } Mock;
    SD::FTicket Ticket{FGuid::NewGuid(), 1, 0};
    auto Current = [](){ return true; };
    TestFalse(TEXT("Expired"), SD::TryCommit(Ticket, Current, Mock));
    Ticket.Deadline = FPlatformTime::Seconds() + 10;
    Mock.bReady = false;
    TestFalse(TEXT("Cook failed"), SD::TryCommit(Ticket, Current, Mock));
    Mock.bReady = true;
    Mock.bProbe = false;
    TestFalse(TEXT("Probe failed"), SD::TryCommit(Ticket, Current, Mock));
    Mock.bProbe = true;
    TestFalse(TEXT("Generation changed"), SD::TryCommit(Ticket, [&](){ return !Mock.bSwapped; }, Mock));
    TestFalse(TEXT("Old proxy restored"), Mock.bSwapped);
    TestEqual(TEXT("Rollback count"), Mock.Rollbacks, 3);
    TestTrue(TEXT("Ready"), SD::TryCommit(Ticket, Current, Mock));
    TestEqual(TEXT("Retire count"), Mock.Retired, 1);
    return true;
}
#endif
