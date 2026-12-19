#pragma once
#include "SDAssets.h"
#include "SDAuthoringVolume.generated.h"

UENUM(BlueprintType)
enum class ESDPreviewMode : uint8
{
    Material UMETA(DisplayName="材质"),
    Depth UMETA(DisplayName="最大深度"),
    Supports UMETA(DisplayName="可支撑点"),
    Collision UMETA(DisplayName="碰撞归属"),
    Crater UMETA(DisplayName="弹坑预测")
};

USTRUCT(BlueprintType)
struct SDEDITOR_API FSDBrushArea
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(MakeEditWidget,DisplayName="起点（局部厘米）")) FVector Start = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(MakeEditWidget,DisplayName="终点（局部厘米）")) FVector End = FVector(500,3200,0);
    UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="限制模式")) ESDProtection Protection = ESDProtection::NoDig;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="最大下挖 mm",ClampMin="0",ClampMax="1500")) int32 DownMm = 1500;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="最大抬高 mm",ClampMin="0",ClampMax="350")) int32 UpMm = 350;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="形变权重",ClampMin="0",ClampMax="10000")) int32 Weight = 10000;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="禁区外过渡宽度 cm",ClampMin="0")) int32 FeatherCm = 0;
};

UCLASS(BlueprintType, meta=(DisplayName="Strata 破坏区域制作"))
class SDEDITOR_API ASDAuthoringVolume : public AActor
{
    GENERATED_BODY()
public:
    ASDAuthoringVolume();
    virtual void OnConstruction(const FTransform& Transform) override;
    virtual bool IsEditorOnly() const override { return true; }

    UPROPERTY(VisibleAnywhere, Category="Strata") TObjectPtr<class UBoxComponent> Outline;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata|1 区域",meta=(DisplayName="区域 ID（对应运行时地面）")) FName ZoneId = TEXT("Ground");
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata|1 区域",meta=(DisplayName="每边块数",ClampMin="1",ClampMax="2")) int32 Side = 2;
    UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category="Strata|1 区域",meta=(DisplayName="源 Landscape（留空生成平地）")) TObjectPtr<class ALandscapeProxy> LandscapeSource;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata|1 区域",meta=(DisplayName="图层版本",ClampMin="1")) int32 LayerVersion = 1;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata|2 材质与笔刷",meta=(DisplayName="地表（首项为默认）")) TArray<TObjectPtr<USDGroundProfile>> Grounds;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata|2 材质与笔刷",meta=(DisplayName="命中预设")) TObjectPtr<USDImpactProfile> Impact;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata|2 材质与笔刷",meta=(DisplayName="保护区域（拖动端点）")) TArray<FSDBrushArea> Brushes;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata|2 材质与笔刷",meta=(DisplayName="结构定义")) TArray<TObjectPtr<USDStructureAsset>> Structures;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata|2 材质与笔刷",meta=(DisplayName="阶段序列")) TArray<TObjectPtr<USDSequenceAsset>> Sequences;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata|3 预览与输出",meta=(DisplayName="输出地图清单")) TObjectPtr<USDMapManifest> Output;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata|3 预览与输出",meta=(DisplayName="预览模式")) ESDPreviewMode PreviewMode = ESDPreviewMode::Material;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata|3 预览与输出",meta=(MakeEditWidget,DisplayName="预览命中点")) FVector Target = FVector(1600,1600,0);
    UPROPERTY(VisibleInstanceOnly,Transient, BlueprintReadOnly, Category="Strata",meta=(DisplayName="检查报告")) FString Report;

    UFUNCTION(BlueprintCallable,CallInEditor,Category="Strata",meta=(DisplayName="1 吸附到地形网格")) void SnapToGrid();
    UFUNCTION(CallInEditor,Category="Strata",meta=(DisplayName="2 校验区域与资产")) void CheckInputs();
    UFUNCTION(CallInEditor,Category="Strata",meta=(DisplayName="3 预览 15 秒")) void PreviewZone();
    UFUNCTION(CallInEditor,Category="Strata",meta=(DisplayName="4 烘焙并绑定地面")) void ApplyBake();
    UFUNCTION(BlueprintCallable,Category="Strata") FString ValidateZone();
    UFUNCTION(BlueprintCallable,Category="Strata") FString BakeZone();
private:
    FString Build(bool bBake, bool bPreview);
};
