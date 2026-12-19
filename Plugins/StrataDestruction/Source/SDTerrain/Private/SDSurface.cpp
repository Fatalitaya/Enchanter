#include "SDRegionHost.h"
#include "Components/DynamicMeshComponent.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "RHI.h"

void ASDRegionHost::UpdateSurface(int32 TileIndex)
{
    constexpr int32 Row=SD::Cells+2;
    if (SurfacePages.IsEmpty())
    {
        SurfacePages.SetNum(Side*Side);
        PageData.SetNum(Side*Side);
    }
    bool NewPage=!SurfacePages[TileIndex];
    if (NewPage)
    {
        bool Enabled=false;
        for (auto* Material:Active[TileIndex]->GetMaterials())
        {
            UTexture* Texture=nullptr;
            if (Material && Material->GetTextureParameterValue(FMaterialParameterInfo(TEXT("SDState")),Texture))
                Enabled=true;
        }
        if (!Enabled) return;
        UTexture2D* Page=UTexture2D::CreateTransient(Row,Row,PF_B8G8R8A8);
        if (!Page) return;
        SurfacePages[TileIndex]=Page;
        Page->SRGB=false;
        Page->NeverStream=true;
        Page->UpdateResource();
        for (auto* Mesh:{Active[TileIndex].Get(),Staging[TileIndex].Get()})
            for (int32 Slot=0;Slot<Mesh->GetNumMaterials();++Slot)
                if (auto* MID=Mesh->CreateDynamicMaterialInstance(Slot))
                    MID->SetTextureParameterValue(TEXT("SDState"),Page);
        PageData[TileIndex].SetNumZeroed(Row*Row);
    }
    auto& CPU=PageData[TileIndex];
    FIntPoint Min(Row,Row), Max(-1,-1);
    const FIntPoint Offset=FIntPoint(TileIndex%Side,TileIndex/Side)*SD::Cells;
    for (int32 Y=0;Y<Row;++Y)
        for (int32 X=0;X<Row;++X)
        {
            FIntPoint P=Offset+FIntPoint(X-1,Y-1);
            P.X=FMath::Clamp(P.X,0,Side*SD::Cells-1);
            P.Y=FMath::Clamp(P.Y,0,Side*SD::Cells-1);
            const int32 Z=Committed.Read(P);
            const FColor Pixel(FMath::Clamp(-Z,0,255),FMath::Clamp(Z,0,255),MaterialAt(Committed,P),FMath::Abs(Z)>25?255:0);
            if (!NewPage && CPU[Y*Row+X]==Pixel) continue;
            CPU[Y*Row+X]=Pixel;
            Min.X=FMath::Min(Min.X,X); Min.Y=FMath::Min(Min.Y,Y);
            Max.X=FMath::Max(Max.X,X); Max.Y=FMath::Max(Max.Y,Y);
        }
    if (Max.X<0) return;
    // The render thread owns these copies until its completion callback.
    auto* Data=new uint8[Row*Row*4];
    FMemory::Memcpy(Data,CPU.GetData(),Row*Row*4);
    auto* Region=new FUpdateTextureRegion2D(Min.X,Min.Y,Min.X,Min.Y,Max.X-Min.X+1,Max.Y-Min.Y+1);
    SurfacePages[TileIndex]->UpdateTextureRegions(0,1,Region,Row*4,4,Data,
        [](uint8* Pixels,const FUpdateTextureRegion2D* Rect){delete[] Pixels; delete Rect;});
}