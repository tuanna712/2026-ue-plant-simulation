#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/FileManager.h"
#include "LeafRegistryLibrary.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PlantIdentityComponent.h"
#include "PointCloudExporter.h"
#include "SimFrame.h"
#include "SimTestWorld.h"

using namespace GreenhouseSimTests;

namespace
{
	constexpr int32 NumPoints = 20000;
	constexpr int32 LesionTestPoints = 400000; // enough for tens of points in a 4-6 mm lesion

	FString TestDir()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/PointCloud"));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPointCloudSampleTest, "GreenhouseSim.PointCloud.SamplePlant", TestFlags)
bool FPointCloudSampleTest::RunTest(const FString& Parameters)
{
	FTestWorld TestWorld;
	ATomatoPlant* Plant = TestWorld.SpawnPlant(2, FVector(40, 0, 0));
	TArray<FLeafRecord> Records;
	Plant->DescribeLeaflets(Records);
	if (!TestTrue(TEXT("plant has leaflets"), Records.Num() > 20))
	{
		return false;
	}

	const TArray<FCloudPoint> Points = FPointCloudExporter::SamplePlant(*Plant, NumPoints, 7);
	TestEqual(TEXT("point count"), Points.Num(), NumPoints);

	// Counts per leaflet follow the leaflets' flat areas (the registry's area_mm2): the bend adds a little surface.
	TMap<int32, int32> Counts;
	for (const FCloudPoint& P : Points)
	{
		Counts.FindOrAdd(P.LeafId)++;
	}
	double TotalArea = 0.0;
	for (const FLeafRecord& R : Records)
	{
		TotalArea += R.AreaMm2;
	}
	double WorstRelative = 0.0;
	int32 Checked = 0;
	for (const FLeafRecord& R : Records)
	{
		const double Expected = NumPoints * R.AreaMm2 / TotalArea;
		const int32 Count = Counts.FindRef(R.LeafId);
		if (Expected >= 20.0)
		{
			WorstRelative = FMath::Max(WorstRelative, FMath::Abs(Count - Expected) / Expected);
			++Checked;
		}
		TestTrue(FString::Printf(TEXT("leaf %d count %d near %.1f"), R.LeafId, Count, Expected), FMath::Abs(Count - Expected) <= FMath::Max(2.0, 0.1 * Expected));
	}
	Note(*this, FString::Printf(TEXT("%d leaflets, worst count error %.1f %% over the %d with >= 20 expected points"), Records.Num(), 100.0 * WorstRelative, Checked));
	TestTrue(TEXT("counts within 10 %"), WorstRelative <= 0.10);

	// Each point lies on its leaflet at its UV, with the front normal there; labels are the plant's.
	int32 OffSurface = 0, BadNormal = 0, BadLabel = 0;
	for (int32 I = 0; I < Points.Num(); I += 97)
	{
		const FCloudPoint& P = Points[I];
		FVector World, Normal;
		if (!Plant->LeafletWorldPoint(P.LeafId, FVector2D(P.Uv), World, &Normal))
		{
			++OffSurface;
			continue;
		}
		OffSurface += (SimFrame::UnrealToRosPosition(World) - FVector(P.Position)).Size() > 2e-4; // 0.2 mm
		BadNormal += FVector::DotProduct(SimFrame::UnrealToRosDirection(Normal), FVector(P.Normal)) < 0.99;
		BadLabel += P.PlantId != 2 || P.LesionId != 0 || (P.LeafId - 1) / UPlantIdentityComponent::MaxLeafletsPerPlant != 2;
	}
	TestEqual(TEXT("points off their leaflet"), OffSurface, 0);
	TestEqual(TEXT("normals away from the leaflet's front"), BadNormal, 0);
	TestEqual(TEXT("wrong plant or lesion labels"), BadLabel, 0);

	const TArray<FCloudPoint> Again = FPointCloudExporter::SamplePlant(*Plant, NumPoints, 7);
	const TArray<FCloudPoint> Other = FPointCloudExporter::SamplePlant(*Plant, NumPoints, 8);
	TestTrue(TEXT("same seed, same points"), Again.Num() == Points.Num() && Again[123].Position == Points[123].Position && Again.Last().Uv == Points.Last().Uv);
	TestTrue(TEXT("other seed, other points"), Other[123].Position != Points[123].Position);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPointCloudLesionTest, "GreenhouseSim.PointCloud.LesionLabels", TestFlags)
bool FPointCloudLesionTest::RunTest(const FString& Parameters)
{
	FTestWorld TestWorld;
	ATomatoPlant* Plant = TestWorld.SpawnPlant(0);
	TArray<FLeafRecord> Records;
	Plant->DescribeLeaflets(Records);
	Records.Sort([](const FLeafRecord& A, const FLeafRecord& B) { return A.AreaMm2 > B.AreaMm2; });
	const FLeafRecord& Leaf = Records[0]; // largest leaflet: most points inside the lesion

	FDayStateMsg Day;
	Day.SimDay = 3;
	FLesionState& Active = Day.Lesions.AddDefaulted_GetRef();
	Active.LesionId = 7; Active.PlantId = 0; Active.LeafId = Leaf.LeafId; Active.Uv = FVector2D(0.5, 0.5); Active.RadiusMm = 6.f; Active.Stage = ELesionStage::Active;
	FLesionState& Controlled = Day.Lesions.AddDefaulted_GetRef();
	Controlled = Active; Controlled.LesionId = 8; Controlled.Uv = FVector2D(0.5, 0.75); Controlled.RadiusMm = 4.f; Controlled.Stage = ELesionStage::Controlled;
	FLesionState& Latent = Day.Lesions.AddDefaulted_GetRef();
	Latent = Active; Latent.LesionId = 9; Latent.Uv = FVector2D(0.5, 0.3); Latent.Stage = ELesionStage::Latent;

	const TArray<FCloudPoint> Points = FPointCloudExporter::SamplePlant(*Plant, LesionTestPoints, 1, &Day);
	TMap<int32, int32> PerLesion;
	int32 Outside = 0;
	for (const FCloudPoint& P : Points)
	{
		if (P.LesionId == 0)
		{
			continue;
		}
		PerLesion.FindOrAdd(P.LesionId)++;
		const FLesionState& L = P.LesionId == 7 ? Active : Controlled;
		const FVector2D Mm((P.Uv.X - L.Uv.X) * Leaf.MmPerU, (P.Uv.Y - L.Uv.Y) * Leaf.MmPerV);
		Outside += P.LeafId != Leaf.LeafId || Mm.Size() > L.RadiusMm + 1e-3;
	}
	TestEqual(TEXT("labelled points outside their lesion"), Outside, 0);
	TestFalse(TEXT("latent lesions are not labelled"), PerLesion.Contains(9));

	// Expected count: the disc's share of the plant's leaf area.
	double TotalArea = 0.0;
	for (const FLeafRecord& R : Records)
	{
		TotalArea += R.AreaMm2;
	}
	for (const FLesionState* L : {&Active, &Controlled})
	{
		const double Expected = LesionTestPoints * UE_DOUBLE_PI * FMath::Square(L->RadiusMm) / TotalArea;
		const int32 Count = PerLesion.FindRef(L->LesionId);
		Note(*this, FString::Printf(TEXT("lesion %d: %d points, %.1f expected"), L->LesionId, Count, Expected));
		TestTrue(FString::Printf(TEXT("lesion %d has points"), L->LesionId), Count > 0);
		TestTrue(FString::Printf(TEXT("lesion %d count plausible"), L->LesionId), Count >= 0.6 * Expected && Count <= 1.5 * Expected);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPointCloudExportTest, "GreenhouseSim.PointCloud.ExportDay", TestFlags)
bool FPointCloudExportTest::RunTest(const FString& Parameters)
{
	FTestWorld TestWorld;
	TestWorld.SpawnPlant(0);
	TestWorld.SpawnPlant(1, FVector(80, 0, 0));
	ATomatoPlant* Background = TestWorld.SpawnPlant(3, FVector(160, 0, 0));
	Background->Identity->Leaflets.Reset(); // like the level's background plants: no leaf ids
	const FString Dir = TestDir();
	IFileManager::Get().DeleteDirectory(*Dir, false, true);

	FDayStateMsg Day;
	Day.SimDay = 4;
	FString Error;
	TestEqual(TEXT("files written"), FPointCloudExporter::ExportDay(TestWorld.World, Dir, Day, 1000, Error), 2);
	TestTrue(TEXT("no error"), Error.IsEmpty());

	for (int32 PlantId : {0, 1})
	{
		const FString Path = Dir / FPointCloudExporter::FileName(4, PlantId);
		TArray<uint8> Bytes;
		if (!TestTrue(TEXT("file exists: ") + Path, FFileHelper::LoadFileToArray(Bytes, *Path)))
		{
			continue;
		}
		const FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(Bytes.GetData()), FMath::Min(Bytes.Num(), 2000));
		const FString Text(Converted.Length(), Converted.Get()); // header is ASCII: one byte a character
		const int32 End = Text.Find(TEXT("end_header\n"));
		TestTrue(TEXT("binary little-endian PLY"), Text.StartsWith(TEXT("ply\nformat binary_little_endian 1.0\n")));
		TestTrue(TEXT("vertex count"), Text.Contains(TEXT("element vertex 1000\n")));
		TestTrue(TEXT("day comment"), Text.Contains(TEXT("comment sim_day 4\n")));
		TestTrue(TEXT("labels"), Text.Contains(TEXT("property int plant_id\nproperty int leaf_id\nproperty int lesion_id\n")));
		if (TestTrue(TEXT("header ends"), End > 0))
		{
			const int32 HeaderBytes = FTCHARToUTF8(*Text.Left(End + 11)).Length();
			TestEqual(TEXT("44 bytes a point"), Bytes.Num() - HeaderBytes, 1000 * 44);
			int32 FirstPlant = -1;
			FMemory::Memcpy(&FirstPlant, Bytes.GetData() + HeaderBytes + 32, 4);
			TestEqual(TEXT("first point's plant_id"), FirstPlant, PlantId);
		}
	}
	TestFalse(TEXT("no file for a plant without leaf ids"), IFileManager::Get().FileExists(*(Dir / FPointCloudExporter::FileName(4, 3))));
	TestEqual(TEXT("file name"), FPointCloudExporter::FileName(4, 1), FString(TEXT("day_04_plant_1.ply")));
	return true;
}

#endif
