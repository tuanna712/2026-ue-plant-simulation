#include "PlantIdentityComponent.h"

#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "UObject/UObjectIterator.h"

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
			UE_LOG(LogPlantIdentity, Error, TEXT("Plant %d leaflet %d: LeafId %d is outside 1..%d (too many plants or leaflets for 16-bit ids)"),
				PlantId, Index, LeafId, MaxLeafId);
		}
		Leaflet->SetRenderCustomDepth(true);
		Leaflet->SetCustomDepthStencilValue(StencilByte(LeafId, 0));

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

void UPlantIdentityComponent::SetStencilByte(int32 Byte)
{
	for (const FLeafletInfo& Info : Leaflets)
	{
		if (Info.Component)
		{
			Info.Component->SetCustomDepthStencilValue(StencilByte(Info.LeafId, Byte));
		}
	}
}

int32 UPlantIdentityComponent::SetStencilByteInWorld(const UWorld* World, int32 Byte)
{
	int32 MaxId = 0;
	for (TObjectIterator<UPlantIdentityComponent> It; It; ++It)
	{
		if (It->GetWorld() == World && IsValid(*It))
		{
			It->SetStencilByte(Byte);
			for (const FLeafletInfo& Info : It->Leaflets)
			{
				MaxId = FMath::Max(MaxId, Info.LeafId);
			}
		}
	}
	return MaxId;
}

int32 UPlantIdentityComponent::MaxLeafIdInWorld(const UWorld* World)
{
	int32 MaxId = 0;
	for (TObjectIterator<UPlantIdentityComponent> It; It; ++It)
	{
		if (It->GetWorld() == World && IsValid(*It))
		{
			for (const FLeafletInfo& Info : It->Leaflets)
			{
				MaxId = FMath::Max(MaxId, Info.LeafId);
			}
		}
	}
	return MaxId;
}
