#include "SDImpactComponent.h"
#include "Engine/World.h"

FSDTicket USDImpactComponent::ImpactAt(FVector WorldPosition, int32 Strength)
{
    FSDTicket Failure;
    auto* State = GetWorld() ? GetWorld()->GetSubsystem<USDWorldSubsystem>() : nullptr;
    if (!State || !GetOwner()) { Failure.Result = ESDResult::Unloaded; return Failure; }
    if (!Source.IsValid()) Source = FGuid::NewGuid();
    FSDStampRequest Request;
    Request.Source = Source;
    Request.Sequence = ++Sequence;
    Request.Position = WorldPosition;
    Request.Strength = Strength;
    Request.Protection = Protection;
    Request.RadiusCm = RadiusCm;
    Request.DepthMm = DepthMm;
    Request.RimMm = RimMm;
    return State->SubmitStamp(Request);
}