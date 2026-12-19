#include "SDChannelTools.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "NiagaraDataChannelAsset.h"
#include "NiagaraDataChannel_Global.h"
#include "PackageTools.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

namespace SDChannel
{
static TArray<FNiagaraDataChannelVariable> Fields()
{
    TArray<FNiagaraDataChannelVariable> Result;
    auto Add=[&](FName Name,const FNiagaraTypeDefinition& Type)
    {
        FNiagaraDataChannelVariable& Field=Result.AddDefaulted_GetRef();
        Field.SetName(Name);
        Field.SetType(FNiagaraDataChannelVariable::ToDataChannelType(Type));
    };
    Add(TEXT("Position"),FNiagaraTypeDefinition::GetPositionDef());
    Add(TEXT("Normal"),FNiagaraTypeDefinition::GetVec3Def());
    Add(TEXT("MaterialId"),FNiagaraTypeDefinition::GetIntDef());
    Add(TEXT("Seed"),FNiagaraTypeDefinition::GetIntDef());
    Add(TEXT("Intensity"),FNiagaraTypeDefinition::GetFloatDef());
    return Result;
}

static FString Check(const UNiagaraDataChannelAsset* Asset)
{
    const auto* Channel=Asset ? Asset->Get() : nullptr;
    if (!Channel || !Channel->IsA<UNiagaraDataChannel_Global>() || !Channel->IsValid())
        return TEXT("ERROR Invalid global Niagara CPU/GPU data channel layout");
    const auto Vars=Channel->GetVariables();
    for (const auto& Required:Fields())
    {
        const auto* Actual=Vars.FindByPredicate([&](const auto& V){return V.GetName()==Required.GetName();});
        if (!Actual || Actual->GetType()!=Required.GetType())
            return TEXT("ERROR Missing or incompatible channel field ")+Required.GetName().ToString();
    }
    return TEXT("OK Position Normal MaterialId Seed Intensity");
}
}

FString USDChannelTools::SetupImpactChannel(UObject* Asset)
{
    auto* Target=Cast<UNiagaraDataChannelAsset>(Asset);
    if (!GEditor || GEditor->PlayWorld || !Target) return TEXT("ERROR Select a Niagara Data Channel Asset outside PIE");
    if (Target->Get()) return SDChannel::Check(Target);
    // Both fields are private EditAnywhere properties. Trigger the same edit hooks as Details,
    // so Niagara regenerates the layout and refreshes the world managers.
    auto* Inner=FindFProperty<FObjectProperty>(Target->GetClass(),TEXT("DataChannel"));
    auto* Array=FindFProperty<FArrayProperty>(UNiagaraDataChannel::StaticClass(),TEXT("ChannelVariables"));
    if (!Inner || !Array) return TEXT("ERROR Unsupported Niagara channel schema");
    Target->Modify();
    Target->PreEditChange(Inner);
    auto* Channel=NewObject<UNiagaraDataChannel_Global>(Target,NAME_None,RF_Transactional);
    Inner->SetObjectPropertyValue_InContainer(Target,Channel);
    FPropertyChangedEvent ClassChange(Inner,EPropertyChangeType::ValueSet);
    Target->PostEditChangeProperty(ClassChange);
    Channel->PreEditChange(Array);
    *Array->ContainerPtrToValuePtr<TArray<FNiagaraDataChannelVariable>>(Channel)=SDChannel::Fields();
    FPropertyChangedEvent LayoutChange(Array,EPropertyChangeType::ValueSet);
    Channel->PostEditChangeProperty(LayoutChange);
    Target->MarkPackageDirty();
    return SDChannel::Check(Target);
}

FString USDChannelTools::ReloadImpactSample()
{
    if (!GEditor || GEditor->PlayWorld) return TEXT("ERROR Exit PIE before reloading the example assets");
    const TCHAR* Path=TEXT("/Game/StrataDestruction/Presets/NDC_SD_Impact.NDC_SD_Impact");
    const TCHAR* BPPath=TEXT("/Game/StrataDestruction/BP_SD_Feedback.BP_SD_Feedback");
    auto* Asset=LoadObject<UNiagaraDataChannelAsset>(nullptr,Path);
    auto* BP=LoadObject<UBlueprint>(nullptr,BPPath);
    if (!Asset || !BP) return TEXT("ERROR Missing sample assets");
    TArray<UPackage*> Packages{Asset->GetPackage(),BP->GetPackage()};
    for (auto* Package:Packages)
        if (Package->IsDirty()) return TEXT("ERROR Unsaved changes in ")+Package->GetName();
    FText Error;
    if (!UPackageTools::ReloadPackages(Packages,Error,EReloadPackagesInteractionMode::AssumeNegative))
        return TEXT("ERROR Reload failed ")+Error.ToString();
    Asset=LoadObject<UNiagaraDataChannelAsset>(nullptr,Path);
    BP=LoadObject<UBlueprint>(nullptr,BPPath);
    UClass* Class=BP ? BP->GeneratedClass.Get() : nullptr;
    auto* Property=Class ? FindFProperty<FObjectProperty>(Class,TEXT("EventChannel")) : nullptr;
    if (!Property || Property->GetObjectPropertyValue_InContainer(Class->GetDefaultObject())!=Asset)
        return TEXT("ERROR Blueprint channel binding missing after reload");
    return SDChannel::Check(Asset);
}
