#pragma once

#include "Subsystems/WorldSubsystem.h"
#include "SDWorldSubsystem.generated.h"

UCLASS()
class SDRUNTIME_API USDWorldSubsystem final : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    virtual bool DoesSupportWorldType(EWorldType::Type Type) const override;
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    FGuid GetEpoch() const { return Epoch; }

private:
    FGuid Epoch;
};
