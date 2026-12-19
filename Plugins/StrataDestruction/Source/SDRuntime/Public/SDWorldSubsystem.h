#pragma once
#include "Subsystems/WorldSubsystem.h"
#include "GameFramework/Actor.h"
#include "SDWorldSubsystem.generated.h"

UENUM(BlueprintType)
enum class ESDResult : uint8 { Queued, Committed, NoChange, Invalid, Outside, Duplicate, Busy, Unloaded, BackendFailed, Unauthorized };
UENUM(BlueprintType)
enum class ESDGroundState : uint8 { Outside, Pending, Ready };
UENUM(BlueprintType)
enum class ESDBrush : uint8 { Crater, Trench, Rut, Grade, Fill };
UENUM(BlueprintType)
enum class ESDProtection : uint8 { Normal, UpOnly, NoDig };

USTRUCT(BlueprintType)
struct SDRUNTIME_API FSDImpactRequest
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FGuid Source;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int64 Sequence = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FVector Position = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FVector Direction = FVector::DownVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName ProfileId = TEXT("Default");
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Strength = 100;
};

USTRUCT(BlueprintType)
struct SDRUNTIME_API FSDStampRequest : public FSDImpactRequest
{
    GENERATED_BODY()
    bool bUseImpactDefaults = false;
    UPROPERTY(BlueprintReadOnly) float ImpulseNs = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) ESDBrush Tool = ESDBrush::Crater;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FVector> Path;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 TargetHeightMm = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 RadiusCm = 400;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 DepthMm = 900;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 RimMm = 160;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) ESDProtection Protection = ESDProtection::Normal;
};

USTRUCT(BlueprintType)
struct SDRUNTIME_API FSDTicket
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly) int64 Id = 0;
    UPROPERTY(BlueprintReadOnly) ESDResult Result = ESDResult::Invalid;
};

USTRUCT(BlueprintType)
struct SDRUNTIME_API FSDGroundHit
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly) ESDGroundState State = ESDGroundState::Outside;
    UPROPERTY(BlueprintReadOnly) int64 Revision = 0;
    UPROPERTY(BlueprintReadOnly) int64 TileRevision = 0;
    UPROPERTY(BlueprintReadOnly) int64 ProxyRevision = 0;
    UPROPERTY(BlueprintReadOnly) FIntPoint TileKey = FIntPoint::ZeroValue;
    UPROPERTY(BlueprintReadOnly) double HeightCm = 0;
    UPROPERTY(BlueprintReadOnly) FVector Normal = FVector::UpVector;
    UPROPERTY(BlueprintReadOnly) int32 MaterialId = 0;
    UPROPERTY(BlueprintReadOnly) FName Zone;
};

USTRUCT(BlueprintType)
struct SDRUNTIME_API FSDPresentationEvent
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly) FGuid Epoch;
    UPROPERTY(BlueprintReadOnly) int64 TxnId = 0;
    UPROPERTY(BlueprintReadOnly) FName Phase = TEXT("Impact");
    UPROPERTY(BlueprintReadOnly) int32 Ordinal = 0;
    UPROPERTY(BlueprintReadOnly) FVector WorldPosition = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly) FVector Normal = FVector::UpVector;
    UPROPERTY(BlueprintReadOnly) int32 MaterialId = 0;
    UPROPERTY(BlueprintReadOnly) float Intensity = 0;
    UPROPERTY(BlueprintReadOnly) FVector Velocity = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly) int32 Seed = 0;
    UPROPERTY(BlueprintReadOnly) int64 ServerTick = 0;
};
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSDFeedback,FSDPresentationEvent,Event);

UCLASS(Abstract, BlueprintType, Blueprintable)
class SDRUNTIME_API ASDRegionBase : public AActor
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata") FName ZoneId = TEXT("Ground");
    UFUNCTION(BlueprintPure,Category="Strata|Terrain")
    virtual FSDGroundHit SampleGround(FVector Point) const { return {}; }
    UFUNCTION(NetMulticast,Unreliable) void PlayFeedback(FSDPresentationEvent Event);
    virtual bool CanWrite() const { return true; }
    virtual void KickPlan(const FSDStampRequest& Resolved) {}
    virtual bool ResolveBrush(FSDStampRequest& R) const { return R.ProfileId == TEXT("Default"); }
    virtual FBox2D BoundsXY() const { return FBox2D(ForceInit); }
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FSDNotification, FSDTicket, Ticket, FSDStampRequest, Request, int64, Revision);
struct FSDCommand
{
    double SubmittedAt = 0;
    FSDTicket Ticket;
    FSDStampRequest Request;
    TWeakObjectPtr<ASDRegionBase> Region;
};

UCLASS(BlueprintType)
class SDRUNTIME_API USDWorldSubsystem final : public UWorldSubsystem
{
    GENERATED_BODY()
public:
    virtual bool DoesSupportWorldType(EWorldType::Type Type) const override;
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    FGuid GetEpoch() const { return Epoch; }

    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Strata") FSDTicket SubmitImpact(const FSDImpactRequest& Request);
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Strata") FSDTicket SubmitStamp(const FSDStampRequest& Request);
    UFUNCTION(BlueprintPure, Category="Strata") FSDGroundHit QueryCommittedGround(FVector Point) const;
    UFUNCTION(BlueprintPure, Category="Strata") ESDGroundState GetRegionStatus(FName Zone) const;
    UPROPERTY(BlueprintAssignable) FSDFeedback OnPresentation;
    UPROPERTY(BlueprintAssignable) FSDNotification OnCommitted;
    UPROPERTY(BlueprintAssignable) FSDNotification OnRejected;

    bool RegisterRegion(ASDRegionBase* Region);
    void UnregisterRegion(ASDRegionBase* Region);
    bool Take(ASDRegionBase* Region, FSDCommand& Command);
    void Finish(FSDCommand Command, ESDResult Result, int64 Revision);
    TMap<FName, TArray<uint8>> Snapshots;
private:
    FGuid Epoch;
    int64 Serial = 0;
    TArray<TWeakObjectPtr<ASDRegionBase>> Regions;
    TArray<FSDCommand> Queue;
    TSet<TPair<FGuid,int64>> Seen;
    TArray<TPair<FGuid,int64>> Recent;
    int32 Oldest = 0;
    bool bBroadcasting = false;
};