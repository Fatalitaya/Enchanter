#include "SDRegionHost.h"
#include "CommitCoordinator.h"
#include "HAL/PlatformTime.h"
#include "Components/DynamicMeshComponent.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "Engine/World.h"
#include "SDWorldSubsystem.h"
#include "Stamp.h"

namespace
{
void SetActiveMesh(UDynamicMeshComponent* Mesh, bool bActive)
{
    Mesh->SetVisibility(bActive);
    Mesh->SetCollisionEnabled(bActive ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
}

struct FDynamicMeshBackend final : SD::ISDGeometryBackend
{
    UDynamicMeshComponent* Old;
    UDynamicMeshComponent* Next;
    const SD::FTileStore& Data;
    double CookMs = 0;
    double SwapMs = 0;
    double CenterZ = 0;

    FDynamicMeshBackend(UDynamicMeshComponent* InOld, UDynamicMeshComponent* InNext, const SD::FTileStore& InData)
        : Old(InOld), Next(InNext), Data(InData) {}

    bool Prepare() override
    {
        if (!Next->IsRegistered())
            return false;
        UE::Geometry::FDynamicMesh3 Mesh;
        constexpr int32 Row = SD::Cells + 1;
        for (int32 Y = 0; Y < Row; ++Y)
            for (int32 X = 0; X < Row; ++X)
                Mesh.AppendVertex(FVector3d(X*SD::SpacingCm, Y*SD::SpacingCm, Data.Read({X,Y})*0.1));

        for (int32 Y = 0; Y < SD::Cells; ++Y)
            for (int32 X = 0; X < SD::Cells; ++X)
            {
                const int32 I = Y*Row + X;
                Mesh.AppendTriangle(I, I+Row, I+Row+1);
                Mesh.AppendTriangle(I, I+Row+1, I+1);
            }

        Next->bUseAsyncCooking = false;
        Next->SetDeferredCollisionUpdatesEnabled(true, false);
        Next->SetComplexAsSimpleCollisionEnabled(true, false);
        Next->SetMesh(MoveTemp(Mesh));
        const double Start = FPlatformTime::Seconds();
        Next->UpdateCollision(false);
        CookMs = 1000*(FPlatformTime::Seconds()-Start);
        return true;
    }

    bool ActivateAndProbe() override
    {
        const double Start = FPlatformTime::Seconds();
        if (Old)
            SetActiveMesh(Old, false);
        SetActiveMesh(Next, true);
        SwapMs = 1000*(FPlatformTime::Seconds()-Start);
        if (!Next->IsPhysicsStateCreated() || !Next->IsCollisionEnabled())
            return false;

        const FIntPoint Probes[] = {{32,32}, {46,32}, {8,8}};
        for (FIntPoint P : Probes)
        {
            const FVector XY = Next->GetComponentLocation() + FVector(P.X*SD::SpacingCm, P.Y*SD::SpacingCm, 0);
            const FVector Ray(0,0,500);
            FHitResult Hit;
            if (!Next->GetWorld()->LineTraceSingleByChannel(Hit, XY+Ray, XY-Ray, ECC_Visibility) ||
                Hit.GetComponent() != Next || Hit.ImpactNormal.Z <= 0 ||
                FMath::Abs(Hit.ImpactPoint.Z-XY.Z-Data.Read(P)*0.1) > 1.0)
                return false;
            if (P == Probes[0])
                CenterZ = Hit.ImpactPoint.Z-XY.Z;
        }
        return true;
    }

    void Rollback() override
    {
        SetActiveMesh(Next, false);
        if (Old)
            SetActiveMesh(Old, true);
    }

    void Retire() override {} // Keep the disabled component as the next spare.
};
}

ASDRegionHost::ASDRegionHost()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PrePhysics;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Origin")));
    Active = CreateDefaultSubobject<UDynamicMeshComponent>(TEXT("TileA"));
    Staging = CreateDefaultSubobject<UDynamicMeshComponent>(TEXT("TileB"));
    for (UDynamicMeshComponent* Mesh : {Active.Get(), Staging.Get()})
    {
        Mesh->SetupAttachment(RootComponent);
        Mesh->SetCanEverAffectNavigation(false);
        Mesh->SetCollisionProfileName(TEXT("BlockAll"));
        SetActiveMesh(Mesh, false);
    }
}

void ASDRegionHost::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    SetActorTickEnabled(false);
    const auto* State = GetWorld()->GetSubsystem<USDWorldSubsystem>();
    if (!State || !HasAuthority())
        return;

    SD::FTileStore Candidate = Committed;
    if (Revision == 0)
        Candidate.Tiles.Add(FIntPoint::ZeroValue);
    else
    {
        SD::FStamp Stamp;
        Stamp.CenterCm = {800,800};
        SD::ApplyStamp(Candidate, Stamp);
    }

    const SD::FTicket Ticket{State->GetEpoch(), Generation, FPlatformTime::Seconds()+5};
    FDynamicMeshBackend Backend(Revision ? Active.Get() : nullptr, Staging.Get(), Candidate);
    const bool bSuccess = SD::TryCommit(Ticket, [&]()
    {
        return State->GetEpoch() == Ticket.Epoch && Generation == Ticket.Generation;
    }, Backend);
    if (bSuccess)
    {
        Swap(Active, Staging);
        Committed = MoveTemp(Candidate);
        ++Revision;
        UE_LOG(LogTemp, Display, TEXT("SD M0 rev=%d center=%.2fcm cook=%.3fms swap=%.3fms"),
            Revision, Backend.CenterZ, Backend.CookMs, Backend.SwapMs);
        SetActorTickEnabled(Revision < 2);
    }
    else
    {
        UE_LOG(LogTemp, Error, TEXT("SD M0 rollback at rev=%d"), Revision);
    }
    if ((!bSuccess || Revision == 2) && FParse::Param(FCommandLine::Get(), TEXT("SDExitAfterProbe")))
        FPlatformMisc::RequestExitWithStatus(false, bSuccess ? 0 : 1);
}

void ASDRegionHost::EndPlay(const EEndPlayReason::Type Reason)
{
    ++Generation;
    Super::EndPlay(Reason);
}
