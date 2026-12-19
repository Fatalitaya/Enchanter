#include "Modules/ModuleManager.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "SDWorldSubsystem.h"
#include "SDWall.h"
#include "SDAuthoringVolume.h"
#include "ScopedTransaction.h"
#include "SupportGraph.h"

namespace
{
int32 AuditStrata()
{
    if (!GEditor) return -1;
    UWorld* World = GEditor->GetEditorWorldContext().World();
    if (!World) return -1;
    int32 Errors = 0;
    auto Check = [&](bool Ok, const AActor* Actor, const TCHAR* Issue)
    {
        if (Ok) return;
        ++Errors;
        UE_LOG(LogTemp,Error,TEXT("Strata %s - %s"),*Actor->GetActorLabel(),Issue);
    };
    TArray<ASDRegionBase*> Regions;
    for (TActorIterator<ASDAuthoringVolume> It(World); It; ++It)
    {
        const FString Result=It->ValidateZone();
        Check(Result.StartsWith(TEXT("OK")), *It, *Result);
        if (!It->Output || !It->Output->Samples.Num() || !Result.Contains(TEXT("变更块无")))
            Check(false,*It,TEXT("请先烘焙最新地图清单"));
    }
    for (TActorIterator<ASDRegionBase> It(World); It; ++It)
    {
        const auto A = It->BoundsXY();
        Check(It->GetActorQuat().IsIdentity() &&
            It->GetActorScale3D().Equals(FVector::OneVector),*It,TEXT("Invalid zone or transform"));
        for (auto* R : Regions)
        {
            const auto B = R->BoundsXY();
            Check((It->ZoneId.IsNone() ? It->GetFName() : It->ZoneId) != (R->ZoneId.IsNone() ? R->GetFName() : R->ZoneId),*It,TEXT("Duplicate zone"));
            Check(A.Min.X >= B.Max.X || B.Min.X >= A.Max.X || A.Min.Y >= B.Max.Y || B.Min.Y >= A.Max.Y,
                *It,TEXT("Overlapping ground"));
        }
        Regions.Add(*It);
    }
    TArray<ASDWall*> Walls;
    TMap<FName,int32> ById;
    for (TActorIterator<ASDWall> It(World); It; ++It)
    {
        const FName Id = It->PartId.IsNone() ? It->GetFName() : It->PartId;
        Check(!ById.Contains(Id),*It,TEXT("Missing or duplicate PartId"));
        ById.Add(Id,Walls.Add(*It));
    }
    TArray<SD::FSupportPart> Parts;
    Parts.SetNum(Walls.Num());
    for (int32 I=0; I<Walls.Num(); ++I)
    {
        auto* W = Walls[I];
        const auto* Part = W->StructureDefinition ? W->StructureDefinition->Parts.FindByPredicate(
            [W](const FSDPartDefinition& P){return W->PartId==P.PartId;}) : nullptr;
        Check(!W->StructureDefinition || Part, W, TEXT("结构定义缺少对应构件"));
        Parts[I].Anchored = Part ? Part->bFoundation : W->bFoundation;
        Parts[I].Required = Part ? Part->RequiredWeight : W->RequiredWeight;
        TArray<FSDLink> Links;
        if (Part)
        {
            for (const auto& Entry:Part->Supports)
            {
                FSDLink& Link=Links.AddDefaulted_GetRef();
                Link.From=Entry.Key;
                Link.Weight=Entry.Value;
            }
        }
        else Links=W->Links;
        TSet<FName> Sources;
        for (const auto& E : Links)
        {
            auto* Source = ById.Find(E.From);
            Check(Source && *Source != I && !Sources.Contains(E.From) && E.Weight > 0 &&
                E.Strength > 0 && E.Strength <= 1000,W,TEXT("Invalid support link"));
            Sources.Add(E.From);
            if (Source) Parts[I].Inputs.Add({*Source,E.Weight,E.Strength});
        }
    }
    const auto Live = SD::ResolveSupports(Parts);
    for (int32 I=0; I<Walls.Num(); ++I) Check(Live[I],Walls[I],TEXT("Initially unsupported"));
    UE_LOG(LogTemp,Display,TEXT("Strata audit regions=%d parts=%d errors=%d"),Regions.Num(),Walls.Num(),Errors);
    return Errors;
}
FAutoConsoleCommand Audit(TEXT("SD.Audit"),TEXT("Validate loaded Strata actors"),
    FConsoleCommandDelegate::CreateLambda([]{AuditStrata();}));

FString BakeStrata(TWeakObjectPtr<ASDAuthoringVolume>& Problem)
{
    if (!GEditor || GEditor->PlayWorld) return TEXT("ERROR 请先结束播放");
    UWorld* World=GEditor->GetEditorWorldContext().World();
    if (!World) return TEXT("ERROR 未打开关卡");
    TArray<ASDAuthoringVolume*> Zones;
    for (TActorIterator<ASDAuthoringVolume> It(World); It; ++It)
    {
        if (!It->Output || !It->ValidateZone().StartsWith(TEXT("OK")))
        {
            Problem=*It;
            return It->Output ? It->Report : FString::Printf(TEXT("ERROR %s 缺少输出清单"),*It->GetActorLabel());
        }
        Zones.Add(*It);
    }
    if (Zones.IsEmpty()) return TEXT("ERROR 当前关卡没有已加载的制作区");
    const FScopedTransaction Tx(NSLOCTEXT("Strata","Batch","批量烘焙破坏区域"));
    for (auto* Zone : Zones)
        if (!Zone->BakeZone().StartsWith(TEXT("OK")))
        {
            Problem=Zone;
            return FString::Printf(TEXT("ERROR 请撤销本次批处理并检查 %s。%s"),*Zone->GetActorLabel(),*Zone->Report);
        }
    return FString::Printf(TEXT("OK 已烘焙 %d 个区域。请检查后保存。"),Zones.Num());
}
FAutoConsoleCommand BakeAll(TEXT("SD.BakeAll"),TEXT("Validate then bake loaded Strata volumes"),
    FConsoleCommandDelegate::CreateLambda([]{
        TWeakObjectPtr<ASDAuthoringVolume> Problem;
        const FString Result=BakeStrata(Problem);
        if (Result.StartsWith(TEXT("OK"))) { UE_LOG(LogTemp,Display,TEXT("SD.BakeAll %s"),*Result); }
        else { UE_LOG(LogTemp,Error,TEXT("SD.BakeAll %s"),*Result); }
    }));
}

#include "Framework/Docking/TabManager.h"
#include "Framework/Application/SlateApplication.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "PropertyEditorModule.h"
#include "IDetailsView.h"

namespace StrataPanel
{
static const FName TabId(TEXT("StrataDestructionAuthoring"));

static UWorld* CurrentWorld()
{
    return GEditor && !GEditor->PlayWorld ? GEditor->GetEditorWorldContext().World() : nullptr;
}

class SAuthoringPanel final : public SCompoundWidget
{
    TWeakObjectPtr<ASDAuthoringVolume> Selected;
    TSharedPtr<IDetailsView> Details;
    FString Message;

    ASDAuthoringVolume* Current() const
    {
        auto* Actor=Selected.Get();
        return Actor && !Actor->IsActorBeingDestroyed() && Actor->GetWorld()==CurrentWorld() ? Actor : nullptr;
    }

    void Select(ASDAuthoringVolume* Zone)
    {
        Selected=Zone;
        Details->SetObject(Zone);
        Message.Reset();
        if (Current())
        {
            GEditor->SelectNone(false,true);
            GEditor->SelectActor(Zone,true,true);
        }
    }

    static FText Label(const ASDAuthoringVolume& Zone)
    {
        return FText::FromString(FString::Printf(TEXT("%s   ·   %s   ·   %d m"),*Zone.ZoneId.ToString(),
            *Zone.GetActorLabel(),Zone.Side*16));
    }

    TSharedRef<SWidget> ZoneList()
    {
        TSharedRef<SScrollBox> List=SNew(SScrollBox);
        TArray<ASDAuthoringVolume*> Zones;
        if (UWorld* World=CurrentWorld())
            for (TActorIterator<ASDAuthoringVolume> It(World);It;++It) Zones.Add(*It);
        Zones.Sort([](const ASDAuthoringVolume& A,const ASDAuthoringVolume& B){return A.ZoneId.LexicalLess(B.ZoneId);});
        if (Zones.IsEmpty())
            List->AddSlot().Padding(8)[SNew(STextBlock).Text(INVTEXT("请先放置或加载「Strata 破坏区域制作」"))];
        for (auto* Zone:Zones)
        {
            TWeakObjectPtr<ASDAuthoringVolume> Weak=Zone;
            List->AddSlot().Padding(2)
            [
                SNew(SButton).Text(Label(*Zone)).OnClicked_Lambda([this,Weak]{
                    if (Weak.IsValid() && Weak->GetWorld()==CurrentWorld()) Select(Weak.Get());
                    FSlateApplication::Get().DismissAllMenus();
                    return FReply::Handled();
                })
            ];
        }
        return SNew(SBox).MaxDesiredHeight(310)[List];
    }

    void Focus()
    {
        if (auto* Zone=Current()) GEditor->MoveViewportCamerasToActor(*Zone,true);
    }

    void Preview(ESDPreviewMode Mode)
    {
        if (auto* Zone=Current())
        {
            const auto Old=Zone->PreviewMode;
            Zone->PreviewMode=Mode;
            Zone->PreviewZone();
            Zone->PreviewMode=Old;
            Message=Zone->Report;
            GEditor->RedrawLevelEditingViewports();
        }
    }

    void OnMapChange(uint32)
    {
        Select(nullptr);
    }

public:
    SLATE_BEGIN_ARGS(SAuthoringPanel) {}
    SLATE_END_ARGS()

    void Construct(const FArguments&)
    {
        FDetailsViewArgs Args;
        Args.bHideSelectionTip=true;
        Args.bUpdatesFromSelection=false;
        Args.NameAreaSettings=FDetailsViewArgs::HideNameArea;
        Details=FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor").CreateDetailView(Args);
        TSharedRef<SWrapBox> Actions=SNew(SWrapBox).UseAllottedSize(true);
        TSharedRef<SWrapBox> Modes=SNew(SWrapBox).UseAllottedSize(true);
        auto Button=[this](TSharedRef<SWrapBox> Row, FText Caption, TFunction<void()> Action, bool NeedsZone=true)
        {
            Row->AddSlot().Padding(2)
            [
                SNew(SButton).Text(Caption)
                .IsEnabled_Lambda([this,NeedsZone]{ return CurrentWorld() && (!NeedsZone || Current()); })
                .OnClicked_Lambda([this,Action,NeedsZone]{
                    if (CurrentWorld() && (!NeedsZone || Current())) Action();
                    return FReply::Handled();
                })
            ];
        };
        Button(Actions,INVTEXT("定位"),[this]{Focus();});
        Button(Actions,INVTEXT("吸附网格"),[this]{Current()->SnapToGrid(); Message=TEXT("已吸附。请核对运行时地面的位置与朝向。");});
        Button(Actions,INVTEXT("校验"),[this]{Message=Current()->ValidateZone();});
        Button(Actions,INVTEXT("烘焙当前区"),[this]{Message=Current()->BakeZone();});
        Button(Actions,INVTEXT("批量烘焙"),[this]{
            TWeakObjectPtr<ASDAuthoringVolume> Problem;
            const auto Result=BakeStrata(Problem);
            if (Problem.IsValid()) { Select(Problem.Get()); Focus(); }
            Message=Result;
        },false);
        Button(Actions,INVTEXT("审查关卡"),[this]{
            const int32 Errors=AuditStrata();
            Message=Errors==0 ? TEXT("OK 已加载区域和构件通过审查") :
                FString::Printf(TEXT("ERROR 发现 %d 项问题。请在输出日志搜索 Strata。"),Errors);
        },false);
        Button(Modes,INVTEXT("材质"),[this]{Preview(ESDPreviewMode::Material);});
        Button(Modes,INVTEXT("最大深度"),[this]{Preview(ESDPreviewMode::Depth);});
        Button(Modes,INVTEXT("可支撑点"),[this]{Preview(ESDPreviewMode::Supports);});
        Button(Modes,INVTEXT("碰撞归属"),[this]{Preview(ESDPreviewMode::Collision);});
        Button(Modes,INVTEXT("弹坑预测"),[this]{Preview(ESDPreviewMode::Crater);});
        ChildSlot
        [
            SNew(SVerticalBox).IsEnabled_Lambda([]{return CurrentWorld()!=nullptr;})
            +SVerticalBox::Slot().AutoHeight().Padding(6)
            [
                SNew(SComboButton).OnGetMenuContent(this,&SAuthoringPanel::ZoneList)
                .ButtonContent()[SNew(STextBlock).Text_Lambda([this]{
                    return Current() ? Label(*Current()) : INVTEXT("选择已加载的制作区");
                })]
            ]
            +SVerticalBox::Slot().AutoHeight().Padding(4,0)[Actions]
            +SVerticalBox::Slot().AutoHeight().Padding(6)
            [
                SNew(STextBlock).AutoWrapText(true).Text(INVTEXT("预览持续 15 秒。批量烘焙只处理已加载的制作区，检查结果后再保存地图与清单。"))
            ]
            +SVerticalBox::Slot().AutoHeight().Padding(4,0)[Modes]
            +SVerticalBox::Slot().AutoHeight().Padding(6)
            [
                SNew(STextBlock).AutoWrapText(true).Text_Lambda([this]{return FText::FromString(Message);})
                .ColorAndOpacity_Lambda([this]{return FSlateColor(Message.StartsWith(TEXT("ERROR")) ?
                    FLinearColor(1,.32f,.14f) : FLinearColor(.45f,.85f,.72f));})
            ]
            +SVerticalBox::Slot().FillHeight(1)[Details.ToSharedRef()]
        ];
        FEditorDelegates::MapChange.AddSP(this,&SAuthoringPanel::OnMapChange);
    }
};

static TSharedRef<SDockTab> Spawn(const FSpawnTabArgs&)
{
    return SNew(SDockTab).TabRole(ETabRole::NomadTab)[SNew(SAuthoringPanel)];
}
}

class FStrataEditorModule final : public IModuleInterface
{
public:
    virtual void StartupModule() override
    {
        if (IsRunningCommandlet() || !FSlateApplication::IsInitialized()) return;
        FGlobalTabmanager::Get()->RegisterNomadTabSpawner(StrataPanel::TabId,
            FOnSpawnTab::CreateStatic(&StrataPanel::Spawn))
            .SetDisplayName(INVTEXT("Strata 地形与结构破坏"))
            .SetGroup(WorkspaceMenu::GetMenuStructure().GetLevelEditorCategory());
    }
    virtual void ShutdownModule() override
    {
        if (!IsRunningCommandlet() && FSlateApplication::IsInitialized())
            FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(StrataPanel::TabId);
    }
};
IMPLEMENT_MODULE(FStrataEditorModule, SDEditor)
