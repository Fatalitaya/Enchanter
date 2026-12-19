#include "SDWorldSubsystem.h"

bool USDWorldSubsystem::DoesSupportWorldType(EWorldType::Type Type) const
{
    return Type == EWorldType::Game || Type == EWorldType::PIE;
}

void USDWorldSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    Epoch = FGuid::NewGuid();
}

void USDWorldSubsystem::Deinitialize()
{
    Epoch.Invalidate();
    Super::Deinitialize();
}
