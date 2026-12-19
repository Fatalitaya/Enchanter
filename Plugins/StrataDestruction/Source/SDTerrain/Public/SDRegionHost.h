#pragma once
#include "SDWorldSubsystem.h"
#include "SDSnapshot.h"
#include "Stamp.h"
#include "Async/Future.h"
#include "SDRegionHost.generated.h"

class UDynamicMeshComponent;

USTRUCT(BlueprintType)
struct SDTERRAIN_API FSDGroundZone
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata") FVector2D MinCm = FVector2D::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata") FVector2D MaxCm = FVector2D(100,100);
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata") ESDProtection Protection = ESDProtection::NoDig;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata") int32 Weight = 10000;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata") int32 DownMm = 1500;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata") int32 UpMm = 350;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata") int32 MaterialId = 1;
};

UCLASS(BlueprintType, Blueprintable)
class SDTERRAIN_API ASDRegionHost : public ASDRegionBase
{
    GENERATED_BODY()
public:
    ASDRegionHost();
    UPROPERTY(EditAnywhere,BlueprintReadOnly,Category="Strata|Feedback") TSoftClassPtr<AActor> FeedbackClass;
    UPROPERTY(EditAnywhere,BlueprintReadOnly,Category="Strata|Performance") bool bAsyncCooking = false;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata") TObjectPtr<class USDMapManifest> MapManifest;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata") TArray<TObjectPtr<class USDImpactProfile>> ImpactProfiles;
    virtual void KickPlan(const FSDStampRequest& Resolved) override;
    double ConsumeTerrainMs() { const double Ms=TerrainSeconds*1000; TerrainSeconds=0; return Ms; }
    virtual bool CanWrite() const override { return Revision>0 && !Planning.IsValid() && CookingTiles.IsEmpty(); }
    virtual bool ResolveBrush(FSDStampRequest& R) const override;
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Strata|Terrain")
    FSDTicket PaintPath(ESDBrush Tool, const TArray<FVector>& Points, int32 WidthCm, int32 DepthMm, int32 TargetHeightMm);
    int32 MaterialAt(const SD::FTileStore& Data,FIntPoint P) const;
    TSharedPtr<const TArray<int32>, ESPMode::ThreadSafe> BaseHeights;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata", meta=(ClampMin=1,ClampMax=2)) int32 Side = 1;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata") TArray<FSDGroundZone> Zones;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata") bool bInteractiveDemo = false;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata") TObjectPtr<UMaterialInterface> SurfaceMaterial;
    // Positions are world centimetres. The terrain owns the source GUID and sequence.
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Strata|Terrain")
    FSDTicket CreateCrater(FVector WorldPosition, int32 RadiusCm = 400, int32 DepthMm = 900,
        int32 RimMm = 160, ESDProtection Protection = ESDProtection::Normal, int32 Strength = 100);

    UFUNCTION(BlueprintPure, Category="Strata|Terrain")
    FVector GetTerrainCenter() const;

    UFUNCTION(BlueprintPure, Category="Strata|Terrain")
    int64 GetTerrainRevision() const { return Revision; }

    UFUNCTION(BlueprintNativeEvent, Category="Strata|Terrain")
    void OnTerrainReady(int64 NewRevision);
    virtual void OnTerrainReady_Implementation(int64 NewRevision) {}

    UFUNCTION(BlueprintNativeEvent, Category="Strata|Terrain")
    void OnTerrainDeformed(int64 NewRevision);
    virtual void OnTerrainDeformed_Implementation(int64 NewRevision) {}

    UFUNCTION(BlueprintNativeEvent, Category="Strata|Terrain")
    void OnImpactResolved(FSDTicket Ticket, FSDStampRequest Request);
    virtual void OnImpactResolved_Implementation(FSDTicket Ticket, FSDStampRequest Request) {}

    virtual void OnConstruction(const FTransform& Transform) override;
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual FSDGroundHit SampleGround(FVector Point) const override;
    virtual FBox2D BoundsXY() const override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out) const override;
private:
    UPROPERTY(Transient) TArray<TObjectPtr<UDynamicMeshComponent>> Active;
    UPROPERTY(Transient) TArray<TObjectPtr<UDynamicMeshComponent>> Staging;
    UPROPERTY(Transient) TArray<TObjectPtr<class UTexture2D>> SurfacePages;
    TArray<TArray<FColor>> PageData;
    void UpdateSurface(int32 TileIndex);
    UPROPERTY(Replicated) FSDDirectory Directory;
    FSDSnapshot Snapshot;
    FGuid ServerEpoch;
    double RecoveryAt = 0;
    bool bRecoveryProbe = false;
    bool Install(SD::FTileStore&& Candidate, int64 NewRevision, struct FSDPreparedMeshes* Prepared=nullptr);
    void Publish(SD::FTileStore&& Candidate,int64 NewRevision,const TArray<int32>& Dirty,double Cook,double Switch,bool Notify);
    int32 PlanStamp(const FSDStampRequest& Request, SD::FTileStore& Out, int32 Scale) const;
    ESDResult Apply(const FSDStampRequest& Request);
    void RunDemo(USDWorldSubsystem* State);
    SD::FTileStore Committed;
    struct FPlanned
    {
        TSharedPtr<FSDPreparedMeshes> Meshes;
        SD::FTileStore Data;
        ESDResult Result=ESDResult::NoChange;
    };
    TFuture<FPlanned> Planning;
    double TerrainSeconds=0;
    bool CanPlan(const FSDStampRequest& R) const;
    void StartPlan(FSDCommand&& C);
    SD::FStamp MakeStamp(const FSDStampRequest& Request) const;
    SD::FTileStore Cooking;
    FSDCommand InFlight;
    TArray<int32> CookingTiles;
    double CookDeadline = 0;
    int64 BaseRevision = 0;
    FGuid CookEpoch;
    uint64 CookGeneration = 0;
    bool bUsePrepared = false;
    uint64 Generation = 1;
    TArray<int64> TileRevisions;
    TArray<int64> ProxyRevisions;
    int64 Revision = 0;
    uint32 Manifest = 0;
    bool bRegistered = false;
    bool bReceived = false;
    bool bM0 = false;
#if WITH_EDITORONLY_DATA
    UPROPERTY() TObjectPtr<class UStaticMeshComponent> Preview;
#endif
    FGuid BrushSource;
    int64 BrushSequence = 0;
    FGuid DemoSource;
    double JoinedAt = -1;
    int64 DemoSequence = 0;
};
