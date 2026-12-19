#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "SDTravelSubsystem.generated.h"

class ACharacter;
class UWorldPartitionStreamingSourceComponent;

UENUM(BlueprintType)
enum class ESDTravelResult : uint8 { Arrived, Cancelled, TimedOut, Blocked };
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FSDTravelEvent,ACharacter*,Traveller,ESDTravelResult,Result,FVector,Destination);

/** A short lived owner-only source allows the owning client to confirm the same surface before the server moves its pawn. */
UCLASS(NotPlaceable, Transient)
class SDTERRAIN_API ASDTravelAnchor : public AActor
{
    GENERATED_BODY()
public:
    ASDTravelAnchor();
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    virtual void Tick(float DeltaSeconds) override;
    UPROPERTY(Replicated) TObjectPtr<ACharacter> Traveller;
    UPROPERTY(Replicated) int64 MinRevision = 1;
    UPROPERTY(Replicated) FName RequiredZone;
    UPROPERTY() TObjectPtr<UWorldPartitionStreamingSourceComponent> Source;
    UFUNCTION(Server,Reliable) void ConfirmGround(uint32 Signature);
    UFUNCTION(Server,Reliable) void ConfirmArrival();
    UPROPERTY(Replicated) bool bVerifyArrival = false;
    bool bArrived = false;
    bool CanLand(FVector& Landing, uint32& Signature) const;
    double Deadline = 0;
    bool bRemote = false;
    uint32 Confirmed = 0;
private:
    uint32 LastSent = 0;
};

UCLASS(BlueprintType)
class SDTERRAIN_API USDTravelSubsystem final : public UTickableWorldSubsystem
{
    GENERATED_BODY()
public:
    virtual bool DoesSupportWorldType(EWorldType::Type Type) const override;
    virtual void OnWorldBeginPlay(UWorld& World) override;
    virtual void Tick(float DeltaSeconds) override;
    virtual TStatId GetStatId() const override;
    /** Install a following source on a player or vehicle. Call on each participating world. */
    UFUNCTION(BlueprintCallable,Category="Strata|Travel")
    bool PrefetchFor(AActor* Subject, bool bEnable=true);
    /** World-space destination XY. The committed height and capsule determine Z. */
    UFUNCTION(BlueprintCallable,BlueprintAuthorityOnly,Category="Strata|Travel")
    bool RequestTravel(ACharacter* Traveller,FVector Destination,FName RequiredZone,int64 MinRevision=1,float TimeoutSeconds=10);
    UFUNCTION(BlueprintCallable,BlueprintAuthorityOnly,Category="Strata|Travel")
    void CancelTravel(ACharacter* Traveller);
    UFUNCTION(BlueprintPure,Category="Strata|Travel")
    bool IsPreparing(ACharacter* Traveller) const;
    UPROPERTY(BlueprintAssignable) FSDTravelEvent OnTravelFinished;
private:
    UPROPERTY() TArray<TObjectPtr<ASDTravelAnchor>> Pending;
    void Finish(ASDTravelAnchor* Anchor,ESDTravelResult Result);
    void TestRoute();
    UPROPERTY() TObjectPtr<ACharacter> TestCharacter;
    UPROPERTY() TObjectPtr<ASDTravelAnchor> TestArrival;
    int32 TestStep = 0;
    bool bTesting = false;
    double TestStarted = 0;
    ESDTravelResult LastResult = ESDTravelResult::Cancelled;
};
