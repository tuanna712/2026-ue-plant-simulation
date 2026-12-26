#include "LeafRegistryLibrary.h"

#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PlantIdentityComponent.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "TomatoPlant.h"

namespace
{
	double Round1(double Value)
	{
		return FMath::RoundToDouble(Value * 10.0) / 10.0;
	}
}

bool ULeafRegistryLibrary::BuildLeafRegistry(const UWorld* World, TArray<FLeafRecord>& OutRecords, FString& OutError)
{
	OutRecords.Reset();
	if (!World)
	{
		OutError = TEXT("no world");
		return false;
	}
	TMap<int32, FString> PlantIds;
	for (TActorIterator<ATomatoPlant> It(World); It; ++It)
	{
		const int32 PlantId = It->GetPlantId();
		if (const FString* Existing = PlantIds.Find(PlantId))
		{
			OutError = FString::Printf(TEXT("PlantId %d is used by %s and %s"), PlantId, **Existing, *It->GetActorNameOrLabel());
			return false;
		}
		PlantIds.Add(PlantId, It->GetActorNameOrLabel());
		It->DescribeLeaflets(OutRecords);
	}
	if (OutRecords.IsEmpty())
	{
		OutError = TEXT("no ATomatoPlant leaflets in the level");
		return false;
	}
	TSet<int32> Seen;
	for (const FLeafRecord& Record : OutRecords)
	{
		if (Record.LeafId < 1 || Record.LeafId > UPlantIdentityComponent::MaxLeafId)
		{
			OutError = FString::Printf(TEXT("LeafId %d (%s) is outside 1..%d: too many leaflets for stencil ids (step B1.6)"),
				Record.LeafId, *Record.Name, UPlantIdentityComponent::MaxLeafId);
			return false;
		}
		bool bDuplicate = false;
		Seen.Add(Record.LeafId, &bDuplicate);
		if (bDuplicate)
		{
			OutError = FString::Printf(TEXT("duplicate LeafId %d (%s)"), Record.LeafId, *Record.Name);
			return false;
		}
	}
	OutRecords.Sort([](const FLeafRecord& A, const FLeafRecord& B) { return A.LeafId < B.LeafId; });
	return true;
}

FString ULeafRegistryLibrary::ToJson(const TArray<FLeafRecord>& Records)
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("description"),
		TEXT("Leaf registry exported from Unreal (ATomatoPlant). leaf_id = value in the stencil image (1..65535); area_mm2 = one side of the leaflet; ")
		TEXT("mm_per_uv = millimeters per UV unit (sqrt of area, UV 0..1 per leaflet); neighbours = leaves of the same plant within the neighbour distance."));
	TArray<TSharedPtr<FJsonValue>> Leaves;
	for (const FLeafRecord& Record : Records)
	{
		TSharedRef<FJsonObject> Leaf = MakeShared<FJsonObject>();
		Leaf->SetNumberField(TEXT("leaf_id"), Record.LeafId);
		Leaf->SetNumberField(TEXT("plant_id"), Record.PlantId);
		Leaf->SetStringField(TEXT("name"), Record.Name);
		Leaf->SetNumberField(TEXT("area_mm2"), Round1(Record.AreaMm2));
		Leaf->SetNumberField(TEXT("mm_per_uv"), Round1(Record.MmPerUv));
		TArray<TSharedPtr<FJsonValue>> Neighbours;
		for (int32 Id : Record.Neighbours)
		{
			Neighbours.Add(MakeShared<FJsonValueNumber>(Id));
		}
		Leaf->SetArrayField(TEXT("neighbours"), Neighbours);
		Leaves.Add(MakeShared<FJsonValueObject>(Leaf));
	}
	Root->SetArrayField(TEXT("leaves"), Leaves);

	FString Out;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
	FJsonSerializer::Serialize(Root, Writer);
	return Out + TEXT("\n");
}

FString ULeafRegistryLibrary::DefaultExportPath()
{
	return FPaths::ConvertRelativePathToFull(
		FPaths::Combine(FPaths::ProjectDir(), TEXT(".."), TEXT("greenhouse-edge"), TEXT("config"), TEXT("leaf_ids.json")));
}

bool ULeafRegistryLibrary::ExportLeafRegistry(const UObject* WorldContextObject, const FString& FilePath, FString& OutError, int32& OutLeafCount)
{
	OutLeafCount = 0;
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	TArray<FLeafRecord> Records;
	if (!BuildLeafRegistry(World, Records, OutError))
	{
		return false;
	}
	const FString Path = FilePath.IsEmpty() ? DefaultExportPath() : FilePath;
	if (!FFileHelper::SaveStringToFile(ToJson(Records), *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutError = FString::Printf(TEXT("could not write %s"), *Path);
		return false;
	}
	OutLeafCount = Records.Num();
	return true;
}
