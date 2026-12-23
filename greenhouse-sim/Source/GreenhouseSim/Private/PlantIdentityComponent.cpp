#include "PlantIdentityComponent.h"

#include "Components/PrimitiveComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogPlantIdentity, Log, All);

UPlantIdentityComponent::UPlantIdentityComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UPlantIdentityComponent::AssignLeafIds(const TArray<UPrimitiveComponent*>& InLeaflets, const TArray<FString>& Names, int32 LeafletsPerPlant)
{
	Leaflets.Reset(InLeaflets.Num());
	for (int32 Index = 0; Index < InLeaflets.Num(); ++Index)
	{
		UPrimitiveComponent* Leaflet = InLeaflets[Index];
		if (!Leaflet)
		{
			continue;
		}
		const int32 LeafId = LeafIdFor(PlantId, Index, LeafletsPerPlant);
		const bool bValid = LeafId >= 1 && LeafId <= MaxLeafId;
		if (!bValid)
		{
			UE_LOG(LogPlantIdentity, Error, TEXT("Plant %d leaflet %d: LeafId %d is outside 1..%d (too many leaflets for stencil ids, see checklist step B1.6)"),
				PlantId, Index, LeafId, MaxLeafId);
		}
		Leaflet->SetRenderCustomDepth(true);
		Leaflet->SetCustomDepthStencilValue(bValid ? LeafId : 0);

		FLeafletInfo& Info = Leaflets.AddDefaulted_GetRef();
		Info.LeafId = LeafId;
		Info.Name = Names.IsValidIndex(Index) ? Names[Index] : Leaflet->GetName();
		Info.Component = Leaflet;
	}
}

int32 UPlantIdentityComponent::FindLeafId(const UPrimitiveComponent* Component) const
{
	for (const FLeafletInfo& Info : Leaflets)
	{
		if (Info.Component == Component)
		{
			return Info.LeafId;
		}
	}
	return 0;
}
