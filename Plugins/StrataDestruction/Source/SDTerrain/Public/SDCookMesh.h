#pragma once
#include "Components/DynamicMeshComponent.h"
#include "SDCookMesh.generated.h"

// A spare never has more than one outstanding cook. A timeout quarantines the spare.
UCLASS()
class SDTERRAIN_API USDCookMesh final : public UDynamicMeshComponent
{
    GENERATED_BODY()
public:
    bool Waiting = false;
    bool Ready = false;
    double Started = 0;
    double ElapsedMs = 0;
    virtual void FinishPhysicsAsyncCook(bool bSuccess,UBodySetup* Setup) override
    {
        Super::FinishPhysicsAsyncCook(bSuccess,Setup);
        Ready = Waiting && bSuccess && Setup && GetBodySetup()==Setup;
        ElapsedMs = 1000*(FPlatformTime::Seconds()-Started);
        Waiting = false;
    }
};