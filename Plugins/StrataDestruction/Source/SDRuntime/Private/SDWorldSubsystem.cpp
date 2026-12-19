#include "SDWorldSubsystem.h"
#include "Engine/World.h"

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
    while (!Queue.IsEmpty()) Finish(Queue.Pop(), ESDResult::Unloaded, 0);
    Regions.Reset();
    Snapshots.Reset();
    Seen.Reset();
    Super::Deinitialize();
}

bool USDWorldSubsystem::RegisterRegion(ASDRegionBase* Region)
{
    if (Region->ZoneId.IsNone()) return false;
    const auto Box = Region->BoundsXY();
    for (auto Weak : Regions)
        if (auto* Other = Weak.Get())
        {
            const auto B = Other->BoundsXY();
            if (Other->ZoneId == Region->ZoneId ||
                (Box.Min.X < B.Max.X && Box.Max.X > B.Min.X && Box.Min.Y < B.Max.Y && Box.Max.Y > B.Min.Y))
                return false;
        }
    Regions.Add(Region);
    return true;
}

void USDWorldSubsystem::UnregisterRegion(ASDRegionBase* Region)
{
    Regions.Remove(Region);
    TArray<FSDCommand> Canceled;
    for (int32 I = Queue.Num()-1; I >= 0; --I)
        if (Queue[I].Region == Region || !Queue[I].Region.IsValid())
        {
            Canceled.Add(Queue[I]);
            Queue.RemoveAt(I);
        }
    for (const auto& C : Canceled) Finish(C, ESDResult::Unloaded, 0);
}

FSDGroundHit USDWorldSubsystem::QueryCommittedGround(FVector Point) const
{
    if (!Point.ContainsNaN())
        for (auto Weak : Regions)
            if (auto* R = Weak.Get())
            {
                auto Hit = R->SampleGround(Point);
                if (Hit.State != ESDGroundState::Outside) return Hit;
            }
    return {};
}

ESDGroundState USDWorldSubsystem::GetRegionStatus(FName Zone) const
{
    for (auto Weak : Regions)
        if (auto* R = Weak.Get(); R && R->ZoneId == Zone)
            return R->SampleGround(R->GetActorLocation()).State;
    return ESDGroundState::Outside;
}

FSDTicket USDWorldSubsystem::SubmitImpact(const FSDImpactRequest& Request)
{
    FSDStampRequest Stamp;
    static_cast<FSDImpactRequest&>(Stamp) = Request;
    Stamp.bUseImpactDefaults=true;
    return SubmitStamp(Stamp);
}

FSDTicket USDWorldSubsystem::SubmitStamp(const FSDStampRequest& R)
{
    check(IsInGameThread());
    FSDCommand C;
    C.SubmittedAt = FPlatformTime::Seconds();
    C.Request = R;
    C.Ticket.Id = ++Serial;
    auto Reject = [&](ESDResult Result)
    {
        C.Ticket.Result = Result;
        if (!bBroadcasting) Finish(C, Result, 0);
        return C.Ticket;
    };
    if (!Epoch.IsValid() || GetWorld()->GetNetMode() == NM_Client) return Reject(ESDResult::Unauthorized);
    if (!R.Source.IsValid() || R.Sequence < 0 || R.Position.ContainsNaN() || R.Direction.ContainsNaN() ||
        !R.Direction.IsUnit() || R.ProfileId.IsNone() || R.Tool > ESDBrush::Fill || R.Path.Num()>64 || FMath::Abs(int64(R.TargetHeightMm))>10000000 || R.Strength < 1 || R.Strength > 100 ||
        R.RadiusCm < 1 || R.RadiusCm > 3200 || R.DepthMm < 0 || R.DepthMm > 3000 ||
        R.RimMm < 0 || R.RimMm > 500 || R.Protection > ESDProtection::NoDig)
        return Reject(ESDResult::Invalid);
    FVector Last = R.Position;
    for (const FVector& P : R.Path)
    {
        if (P.ContainsNaN() || FVector::Dist2D(P,Last)>12799 || FVector::Dist2D(P,R.Position)>12800)
            return Reject(ESDResult::Invalid);
        Last=P;
    }
    const TPair<FGuid,int64> Key(R.Source, R.Sequence);
    if (Seen.Contains(Key)) return Reject(ESDResult::Duplicate);
    if (Queue.Num() >= 128) return Reject(ESDResult::Busy);
    for (auto Weak : Regions)
        if (auto* Region = Weak.Get(); Region && Region->SampleGround(R.Position).State != ESDGroundState::Outside)
        {
            auto Preview=R;
            if (!Region->ResolveBrush(Preview)) return Reject(ESDResult::Invalid);
            C.Region = Region;
            C.Ticket.Result = ESDResult::Queued;
            if (Recent.Num() == 65536)
            {
                Seen.Remove(Recent[Oldest]);
                Recent[Oldest]=Key;
                Oldest=(Oldest+1)%65536;
            }
            else Recent.Add(Key);
            Seen.Add(Key);
            Queue.Add(C);
            if (Queue.Num()==1 && Region->CanWrite()) Region->KickPlan(Preview);
            return C.Ticket;
        }
    return Reject(ESDResult::Outside);
}

bool USDWorldSubsystem::Take(ASDRegionBase* Region, FSDCommand& Command)
{
    if (Queue.IsEmpty() || Queue[0].Region != Region) return false;
    // An accepted brush waits for every overlapping region to finish installing.
    FBox2D Bounds(ForceInit);
    Bounds+=FVector2D(Queue[0].Request.Position);
    for (auto P:Queue[0].Request.Path) Bounds+=FVector2D(P);
    // Resolve against the installed stratum, even if an earlier queued stamp exposed it.
    auto Resolved=Queue[0].Request;
    if (!Region->ResolveBrush(Resolved))
    {
        const auto Rejected=Queue[0];
        Queue.RemoveAt(0);
        Finish(Rejected,ESDResult::Invalid,0);
        return false;
    }
    Bounds=Bounds.ExpandBy(Resolved.RadiusCm);
    for (auto Weak:Regions)
        if (auto* Other=Weak.Get(); Other && Other->BoundsXY().Intersect(Bounds) && !Other->CanWrite()) return false;
    Command = Queue[0];
    Command.Request=MoveTemp(Resolved);
    Queue.RemoveAt(0);
    return true;
}

void USDWorldSubsystem::Finish(FSDCommand C, ESDResult Result, int64 Revision)
{
    TGuardValue<bool> Guard(bBroadcasting, true);
    C.Ticket.Result = Result;
    if (Result == ESDResult::Committed)
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(SD_Publish);
        const auto Ground=QueryCommittedGround(C.Request.Position);
        if (auto* Region=C.Region.Get(); Region && Ground.State==ESDGroundState::Ready)
        {
            FSDPresentationEvent Event;
            Event.Epoch=Epoch;
            Event.TxnId=C.Ticket.Id;
            Event.Normal=Ground.Normal;
            Event.WorldPosition=C.Request.Position;
            Event.WorldPosition.Z=Ground.HeightCm;
            Event.MaterialId=Ground.MaterialId;
            Event.Seed=GetTypeHash(C.Ticket.Id);
            Event.Intensity=C.Request.Strength*0.01f;
            Event.ServerTick=GFrameCounter;
            Region->PlayFeedback(Event);
        }
        UE_LOG(LogTemp,Display,TEXT("SD txn=%lld rev=%lld latencyMs=%.3f"),C.Ticket.Id,Revision,
            1000*(FPlatformTime::Seconds()-C.SubmittedAt));
        OnCommitted.Broadcast(C.Ticket, C.Request, Revision);
    }
    else OnRejected.Broadcast(C.Ticket, C.Request, Revision);
}
void ASDRegionBase::PlayFeedback_Implementation(FSDPresentationEvent Event)
{
    if (GetNetMode()==NM_DedicatedServer || GetWorld()->IsPlayingReplay()) return;
    if (auto* State=GetWorld()->GetSubsystem<USDWorldSubsystem>()) State->OnPresentation.Broadcast(Event);
}
