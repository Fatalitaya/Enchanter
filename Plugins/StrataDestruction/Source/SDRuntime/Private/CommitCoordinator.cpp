#include "CommitCoordinator.h"
#include "HAL/PlatformTime.h"

namespace SD
{
bool TryCommit(const FTicket& Ticket, TFunctionRef<bool()> IsCurrent, ISDGeometryBackend& Backend)
{
    check(IsInGameThread());
    auto Valid = [&]() { return Ticket.Epoch.IsValid() && IsCurrent() && FPlatformTime::Seconds() < Ticket.Deadline; };
    if (!Valid())
        return false;

    if (!Backend.Prepare() || !Valid() || !Backend.ActivateAndProbe() || !Valid())
    {
        Backend.Rollback();
        return false;
    }
    Backend.Retire();
    return true;
}
}
