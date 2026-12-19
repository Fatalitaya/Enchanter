#pragma once
#include "Engine/StaticMeshActor.h"
#include "SDWorldSubsystem.h"
#include "SDWall.generated.h"

USTRUCT()
struct SDSTRUCTURE_API FSDGroundVersion
{
    GENERATED_BODY()
    UPROPERTY() FName Zone;
    UPROPERTY() FVector Probe = FVector::ZeroVector;
    UPROPERTY() int64 Revision = 0;
};

USTRUCT(BlueprintType)
struct SDSTRUCTURE_API FSDLink
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata") FName From;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata", meta=(ClampMin=0,ClampMax=1000)) int32 Strength = 1000;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata") int32 Weight = 600;
};

UCLASS(BlueprintType, Blueprintable)
class SDSTRUCTURE_API ASDWall : public AStaticMeshActor
{
    GENERATED_BODY()
public:
    ASDWall();
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata") FName PartId = TEXT("Wall");
    /** Select a matching PartId to use baked anchors, support edges and proxy meshes. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata|Support") TObjectPtr<class USDStructureAsset> StructureDefinition;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata|Support") TArray<FVector> LocalProbes;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata|Fracture", meta=(ClampMin=0)) float FractureStrain = 500000;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated, Category="Strata") TArray<FSDLink> Links;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata") bool bFoundation = true;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata") int32 RequiredWeight = 500;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata") float DelaySeconds = 0.25f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata") float MassKg = 1000;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata|Support", meta=(ClampMin=0,Units="cm")) float MaxGapCm = 10;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata|Support", meta=(ClampMin=1,ClampMax=4)) int32 RequiredContacts = 2;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata|Rubble", meta=(ClampMin=0.1,Units="s")) float RestSeconds = 1;
    /** Optional simplified collision mesh at the same pivot and scale. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata|Rubble") TObjectPtr<class UStaticMesh> RubbleMesh;
    UPROPERTY(ReplicatedUsing=OnRep_Fallen, BlueprintReadOnly, Category="Strata|Rubble") bool bSettled = false;
    UPROPERTY(ReplicatedUsing=OnRep_Fallen, BlueprintReadOnly, Category="Strata|Rubble") FTransform RestPose = FTransform::Identity;
    UPROPERTY(Replicated, BlueprintReadOnly, Category="Strata") int64 StructureRevision = 0;
    UPROPERTY(Replicated, BlueprintReadOnly, Category="Strata") bool bPendingCollapse = false;
    UPROPERTY(ReplicatedUsing=OnRep_Fallen, BlueprintReadOnly, Category="Strata") bool bFallen = false;
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Strata|Structure")
    bool Collapse();

    UFUNCTION(BlueprintPure, Category="Strata|Structure")
    bool IsCollapsePending() const { return !bFallen && bPendingCollapse; }

    /** Applies a single mass-sensitive impulse to an already detached body. */
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Strata|Structure")
    bool ApplyDetachedImpulse(FVector ImpulseNs, FVector PointCm, FGuid DamageWindow);
    void Checkpoint();

    UFUNCTION(BlueprintNativeEvent, Category="Strata|Structure")
    void OnSupportLost(float SecondsUntilCollapse);
    virtual void OnSupportLost_Implementation(float SecondsUntilCollapse) {}

    UFUNCTION(BlueprintNativeEvent, Category="Strata|Structure")
    void OnSupportRestored();
    virtual void OnSupportRestored_Implementation() {}

    UFUNCTION(BlueprintNativeEvent, Category="Strata|Structure")
    void OnCollapseStarted();
    virtual void OnCollapseStarted_Implementation() {}

    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void OnRep_ReplicatedMovement() override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Strata")
    bool DamageLink(FName From, int32 Amount, FGuid DamageWindow);
private:
    UFUNCTION() void OnRep_Fallen();
    UPROPERTY(ReplicatedUsing=OnRep_Fallen) TArray<FSDGroundVersion> RequiredGround;
    void CaptureGround();
    bool GroundReady() const;
    bool bAwaitingGround = false;
    bool bDeferredMotion = false;
    UFUNCTION() void OnGround(FSDTicket Ticket, FSDStampRequest Request, int64 Revision);
    bool Evaluate();
    bool Restore();
    bool BindDefinition();
    void StartFractureVisual();
    UPROPERTY(Transient) TObjectPtr<class UGeometryCollectionComponent> FractureVisual;
    UPROPERTY(Transient) TObjectPtr<class UGeometryCollection> FractureCollection;
    int32 ClusterIndex = INDEX_NONE;
    uint32 Topology = 0;
    bool bSaveEnabled = false;
    bool bSimStarted = false;
    double StillSince = -1;
    double LastSave = -1;
    TSet<FGuid> Impulses;
    FVector PendingPush=FVector::ZeroVector;
    FVector PushPoint=FVector::ZeroVector;
    FGuid PushWindow;
    bool bWasPending = false;
    bool bDirty = true;
    double Due = -1;
    TSet<FGuid> Consumed;
};
