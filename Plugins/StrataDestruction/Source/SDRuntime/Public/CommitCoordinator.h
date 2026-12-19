#pragma once

#include "CoreMinimal.h"

namespace SD
{
struct FTicket
{
    FGuid Epoch;
    uint64 Generation;
    double Deadline;
};

class SDRUNTIME_API ISDGeometryBackend
{
public:
    virtual ~ISDGeometryBackend() = default;
    virtual bool Prepare() = 0;
    virtual bool ActivateAndProbe() = 0;
    virtual void Rollback() = 0;
    virtual void Retire() = 0;
};

// One synchronous staging slot. Publication is allowed only on success.
SDRUNTIME_API bool TryCommit(const FTicket& Ticket, TFunctionRef<bool()> IsCurrent,
    ISDGeometryBackend& Backend);
}
