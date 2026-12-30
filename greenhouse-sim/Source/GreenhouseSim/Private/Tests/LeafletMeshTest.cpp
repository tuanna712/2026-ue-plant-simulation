#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/Reverse.h"
#include "LeafletMesh.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "SimTestWorld.h"

using namespace GreenhouseSimTests;

namespace LeafletMeshTests
{
	/** Toothed ovate outline built like make_leaflet_textures.py: both sides sampled at the same heights. */
	FLeafletShape ToothedShape(int32 PointsPerSide = 80, double LengthMm = 60.0)
	{
		const double Margin = 1.0 / 64.0;
		TArray<FVector2D> Right, Left; // (x across in lengths, t along: 0 base, 1 tip)
		for (int32 I = 0; I <= PointsPerSide; ++I)
		{
			const double T = double(I) / PointsPerSide;
			// UE_DOUBLE_PI: the float PI is a little above pi, so sin(PI) < 0 and the power below is NaN.
			double Env = FMath::Pow(FMath::Max(0.0, FMath::Sin(UE_DOUBLE_PI * FMath::Pow(T, 0.75))), 0.8) * (1.0 - 0.2 * T);
			Env *= 1.0 - 0.6 * FMath::Max(0.0, T - 0.7) / 0.3;
			const double Tooth = 0.03 * FMath::Pow(FMath::Max(0.0, FMath::Sin(UE_DOUBLE_PI * FMath::Fmod(11.0 * T, 1.0))), 0.8);
			Right.Add(FVector2D(0.29 * (Env + Tooth * FMath::Sin(UE_DOUBLE_PI * T)), T));
			Left.Add(FVector2D(-0.28 * (Env + Tooth * FMath::Sin(UE_DOUBLE_PI * T)), T));
		}
		TArray<FVector2D> Pts = Right;
		for (int32 I = PointsPerSide - 1; I >= 1; --I)
		{
			Pts.Add(Left[I]);
		}
		double X0 = TNumericLimits<double>::Max(), X1 = -X0;
		for (const FVector2D& P : Pts)
		{
			X0 = FMath::Min(X0, P.X);
			X1 = FMath::Max(X1, P.X);
		}
		FLeafletShape Shape;
		Shape.Margin = Margin;
		Shape.WidthToLength = X1 - X0;
		Shape.LengthMm = LengthMm;
		const double Span = 1.0 - 2.0 * Margin;
		for (const FVector2D& P : Pts)
		{
			Shape.Outline.Add(FVector2D(Margin + (P.X - X0) / (X1 - X0) * Span, Margin + (1.0 - P.Y) * Span));
		}
		// (u, v) with v down: right side first from base to tip is clockwise on screen; make the shoelace positive.
		double Signed = 0.0;
		for (int32 I = 0; I < Shape.Outline.Num(); ++I)
		{
			const FVector2D& A = Shape.Outline[I];
			const FVector2D& B = Shape.Outline[(I + 1) % Shape.Outline.Num()];
			Signed += A.X * B.Y - B.X * A.Y;
		}
		if (Signed < 0.0)
		{
			Algo::Reverse(Shape.Outline);
		}
		const double MidU = Margin + (0.0 - X0) / (X1 - X0) * Span;
		Shape.TipUv = FVector2D(MidU, Margin);
		Shape.BaseUv = FVector2D(MidU, 1.0 - Margin);
		return Shape;
	}

	FVector FaceNormal(const FLeafletMeshData& M, int32 T)
	{
		const FVector& A = M.Vertices[M.Triangles[3 * T]];
		const FVector& B = M.Vertices[M.Triangles[3 * T + 1]];
		const FVector& C = M.Vertices[M.Triangles[3 * T + 2]];
		return -FVector::CrossProduct(B - A, C - A);
	}
}

using namespace LeafletMeshTests;

#define AddInfoLogged(Message) do { const FString InfoText = (Message); AddInfo(InfoText); UE_LOG(LogTemp, Display, TEXT("LeafletMesh: %s"), *InfoText); } while (0)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLeafletMeshFlatTest, "GreenhouseSim.Plants.LeafletMesh.Flat", TestFlags)
bool FLeafletMeshFlatTest::RunTest(const FString& Parameters)
{
	const FLeafletShape Shape = ToothedShape();
	const FLeafletMeshData M = FLeafletMesh::Build(Shape, FLeafletBend::Flat(), 0);
	const int32 NumTris = M.Triangles.Num() / 3;
	AddInfoLogged(FString::Printf(TEXT("%d vertices, %d triangles, area %.1f mm2 (outline %.1f)"), M.Vertices.Num(), NumTris, M.AreaMm2, Shape.AreaMm2()));
	TestTrue(TEXT("triangle budget 150..700"), NumTris >= 150 && NumTris <= 700);
	TestEqual(TEXT("one normal and UV per vertex"), M.Normals.Num() + M.UVs.Num(), 2 * M.Vertices.Num());
	TestTrue(TEXT("flat area within 1 % of the outline"), FMath::Abs(M.AreaMm2 / Shape.AreaMm2() - 1.0) < 0.01);
	TestTrue(TEXT("surface area = flat area when flat"), FMath::IsNearlyEqual(M.SurfaceAreaMm2(), M.AreaMm2, 1e-6 * M.AreaMm2));
	TestTrue(TEXT("size: length"), FMath::IsNearlyEqual(M.SizeMm.Y, 60.0, 1e-6));
	TestTrue(TEXT("size: width"), FMath::IsNearlyEqual(M.SizeMm.X, 60.0 * Shape.WidthToLength, 1e-6));

	bool bUvIn = true, bFlat = true;
	for (int32 I = 0; I < M.Vertices.Num(); ++I)
	{
		bUvIn &= M.UVs[I].X >= 0.0 && M.UVs[I].X <= 1.0 && M.UVs[I].Y >= 0.0 && M.UVs[I].Y <= 1.0;
		bFlat &= FMath::Abs(M.Vertices[I].Z) < 1e-9 && M.Normals[I].Equals(FVector::UpVector, 1e-9);
	}
	TestTrue(TEXT("UVs in 0..1"), bUvIn);
	TestTrue(TEXT("flat: z = 0, normals up"), bFlat);

	int32 Missing = 0;
	for (const FVector2D& P : Shape.Outline)
	{
		Missing += M.UVs.ContainsByPredicate([&P](const FVector2D& Uv) { return Uv.Equals(P, 1e-9); }) ? 0 : 1;
	}
	TestEqual(TEXT("every outline point is a mesh vertex"), Missing, 0);

	// Base at the origin, tip on +X at the leaflet's length.
	FVector Point, Normal;
	TestTrue(TEXT("base on the leaflet"), M.PointAtUv(Shape.BaseUv, Point, Normal));
	TestTrue(TEXT("base at the origin"), Point.Equals(FVector::ZeroVector, 1e-6));
	TestTrue(TEXT("tip on the leaflet"), M.PointAtUv(Shape.TipUv, Point, Normal));
	TestTrue(TEXT("tip at +X, 6 cm"), Point.Equals(FVector(6.0, 0.0, 0.0), 1e-6));
	TestTrue(TEXT("larger u is +Y"), M.PointAtUv(FVector2D(Shape.BaseUv.X + 0.2, 0.5), Point, Normal) && Point.Y > 0.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLeafletMeshWindingTest, "GreenhouseSim.Plants.LeafletMesh.Winding", TestFlags)
bool FLeafletMeshWindingTest::RunTest(const FString& Parameters)
{
	const FLeafletShape Shape = ToothedShape();
	for (const FLeafletBend& Bend : {FLeafletBend::Flat(), FLeafletBend()})
	{
		const FLeafletMeshData M = FLeafletMesh::Build(Shape, Bend, 3);
		int32 Flipped = 0, Degenerate = 0, Down = 0;
		for (int32 T = 0; T < M.Triangles.Num() / 3; ++T)
		{
			const FVector N = FaceNormal(M, T);
			Degenerate += N.Size() < 1e-6 ? 1 : 0; // 2 x area < 1e-6 cm²
			for (int32 K = 0; K < 3; ++K)
			{
				Flipped += FVector::DotProduct(N, M.Normals[M.Triangles[3 * T + K]]) <= 0.0 ? 1 : 0;
			}
			Down += N.Z <= 0.0 ? 1 : 0;
		}
		TestEqual(TEXT("no triangle against its vertex normals"), Flipped, 0);
		TestEqual(TEXT("no degenerate triangle"), Degenerate, 0);
		TestEqual(TEXT("every face points up (+Z)"), Down, 0);
		bool bUnit = true;
		for (const FVector& N : M.Normals)
		{
			bUnit &= FMath::IsNearlyEqual(N.Size(), 1.0, 1e-6);
		}
		TestTrue(TEXT("unit normals"), bUnit);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLeafletMeshBendTest, "GreenhouseSim.Plants.LeafletMesh.Bend", TestFlags)
bool FLeafletMeshBendTest::RunTest(const FString& Parameters)
{
	const FLeafletShape Shape = ToothedShape();
	const FLeafletMeshData Flat = FLeafletMesh::Build(Shape, FLeafletBend::Flat(), 0);

	FLeafletBend Fold = FLeafletBend::Flat();
	Fold.MidribFoldDeg = 20.0;
	const FLeafletMeshData Folded = FLeafletMesh::Build(Shape, Fold, 0);
	FVector L, R, Mid, N;
	const double V = 0.6, Du = 0.12;
	TestTrue(TEXT("points on the leaflet"), Folded.PointAtUv(FVector2D(Shape.BaseUv.X - Du, V), L, N)
		&& Folded.PointAtUv(FVector2D(Shape.BaseUv.X + Du, V), R, N) && Folded.PointAtUv(FVector2D(Shape.BaseUv.X, V), Mid, N));
	TestTrue(TEXT("midrib stays down"), FMath::Abs(Mid.Z) < 1e-9);
	const double Expected = Du * Shape.MmPerU() / 10.0 * FMath::Tan(FMath::DegreesToRadians(20.0));
	TestTrue(TEXT("left half rises by the fold"), FMath::IsNearlyEqual(L.Z, Expected, 1e-3));
	TestTrue(TEXT("right half rises by the fold"), FMath::IsNearlyEqual(R.Z, Expected, 1e-3));

	FLeafletBend Droop = FLeafletBend::Flat();
	Droop.TipDroopMm = 8.0;
	FVector Tip;
	TestTrue(TEXT("tip"), FLeafletMesh::Build(Shape, Droop, 0).PointAtUv(Shape.TipUv, Tip, N));
	TestTrue(TEXT("tip sinks 0.8 cm"), FMath::IsNearlyEqual(Tip.Z, -0.8, 1e-6));

	FLeafletBend Arch = FLeafletBend::Flat();
	Arch.ArchMm = 4.0;
	FVector Middle;
	TestTrue(TEXT("middle"), FLeafletMesh::Build(Shape, Arch, 0).PointAtUv(FVector2D(Shape.BaseUv.X, 0.5), Middle, N));
	TestTrue(TEXT("midrib middle rises 0.4 cm"), FMath::IsNearlyEqual(Middle.Z, 0.4, 1e-3));

	const FLeafletMeshData Bent = FLeafletMesh::Build(Shape, FLeafletBend(), 0);
	const double Stretch = Bent.SurfaceAreaMm2() / Flat.AreaMm2;
	AddInfoLogged(FString::Printf(TEXT("default bend: surface / flat area = %.4f"), Stretch));
	TestTrue(TEXT("default bend nearly keeps the area (1.0..1.06)"), Stretch >= 1.0 && Stretch <= 1.06);
	TestTrue(TEXT("flat area does not depend on the bend"), FMath::IsNearlyEqual(Bent.AreaMm2, Flat.AreaMm2, 1e-9));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLeafletMeshSeedTest, "GreenhouseSim.Plants.LeafletMesh.Seed", TestFlags)
bool FLeafletMeshSeedTest::RunTest(const FString& Parameters)
{
	const FLeafletShape Shape = ToothedShape();
	const FLeafletMeshData A = FLeafletMesh::Build(Shape, FLeafletBend(), 7);
	const FLeafletMeshData B = FLeafletMesh::Build(Shape, FLeafletBend(), 7);
	const FLeafletMeshData C = FLeafletMesh::Build(Shape, FLeafletBend(), 8);
	TestTrue(TEXT("same seed, same vertices"), A.Vertices == B.Vertices && A.Normals == B.Normals);
	TestTrue(TEXT("same seed, same triangles"), A.Triangles == B.Triangles && A.UVs == B.UVs);
	TestTrue(TEXT("other seed, other edge waves"), A.Vertices != C.Vertices);
	TestTrue(TEXT("other seed, same triangulation"), A.Triangles == C.Triangles && A.UVs == C.UVs);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLeafletMeshPointAtUvTest, "GreenhouseSim.Plants.LeafletMesh.PointAtUv", TestFlags)
bool FLeafletMeshPointAtUvTest::RunTest(const FString& Parameters)
{
	const FLeafletShape Shape = ToothedShape();
	const FLeafletMeshData M = FLeafletMesh::Build(Shape, FLeafletBend(), 1);
	double Worst = 0.0;
	int32 Misses = 0;
	for (int32 I = 0; I < M.Vertices.Num(); ++I)
	{
		FVector P, N;
		if (!M.PointAtUv(M.UVs[I], P, N))
		{
			++Misses;
			continue;
		}
		Worst = FMath::Max(Worst, FVector::Dist(P, M.Vertices[I]) * 10.0);
	}
	AddInfoLogged(FString::Printf(TEXT("vertex round trip: worst %.6f mm"), Worst));
	TestEqual(TEXT("every vertex UV is on the leaflet"), Misses, 0);
	TestTrue(TEXT("vertex round trip within 0.1 mm"), Worst < 0.1);

	// Centroids interpolate their triangle.
	double WorstCentroid = 0.0;
	for (int32 T = 0; T < M.Triangles.Num() / 3; T += 7)
	{
		const int32 I0 = M.Triangles[3 * T], I1 = M.Triangles[3 * T + 1], I2 = M.Triangles[3 * T + 2];
		FVector P, N;
		if (!M.PointAtUv((M.UVs[I0] + M.UVs[I1] + M.UVs[I2]) / 3.0, P, N))
		{
			++Misses;
			continue;
		}
		WorstCentroid = FMath::Max(WorstCentroid, FVector::Dist(P, (M.Vertices[I0] + M.Vertices[I1] + M.Vertices[I2]) / 3.0) * 10.0);
		TestTrue(TEXT("unit normal"), FMath::IsNearlyEqual(N.Size(), 1.0, 1e-6));
	}
	TestEqual(TEXT("centroids on the leaflet"), Misses, 0);
	TestTrue(TEXT("centroid within 0.1 mm"), WorstCentroid < 0.1);

	FVector P, N;
	TestFalse(TEXT("corner of the UV square is not leaf"), M.PointAtUv(FVector2D(0.02, 0.02), P, N));
	TestFalse(TEXT("outside 0..1 is not leaf"), M.PointAtUv(FVector2D(1.5, 0.5), P, N));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLeafletMeshJsonTest, "GreenhouseSim.Plants.LeafletMesh.Json", TestFlags)
bool FLeafletMeshJsonTest::RunTest(const FString& Parameters)
{
	const FString Json = TEXT(R"({"source": "generated", "seed": 0, "size": [8, 16], "leaflets": [
		{"index": 1, "outline": [[0.5, 0.1], [0.6, 0.9], [0.4, 0.9]], "tip_uv": [0.5, 0.1], "base_uv": [0.5, 0.9],
		 "margin": 0.1, "width_to_length": 0.25, "area_uv": 0.08},
		{"index": 2, "outline": [[0.5, 0.1], [0.7, 0.9], [0.3, 0.9]], "tip_uv": [0.5, 0.1], "base_uv": [0.5, 0.9],
		 "margin": 0.1, "width_to_length": 0.5, "area_uv": 0.16}]})");
	TArray<FLeafletShape> Shapes;
	FString Error;
	TestTrue(TEXT("parses"), FLeafletShape::ParseJson(Json, Shapes, Error));
	TestEqual(TEXT("two leaflets"), Shapes.Num(), 2);
	if (Shapes.Num() == 2)
	{
		TestEqual(TEXT("outline points"), Shapes[1].Outline.Num(), 3);
		TestTrue(TEXT("outline value"), Shapes[1].Outline[2].Equals(FVector2D(0.3, 0.9), 1e-12));
		TestTrue(TEXT("width_to_length"), FMath::IsNearlyEqual(Shapes[1].WidthToLength, 0.5));
		TestTrue(TEXT("margin"), FMath::IsNearlyEqual(Shapes[0].Margin, 0.1));
		TestTrue(TEXT("tip"), Shapes[0].TipUv.Equals(FVector2D(0.5, 0.1)));
		Shapes[0].LengthMm = 80.0;
		TestTrue(TEXT("mm per v"), FMath::IsNearlyEqual(Shapes[0].MmPerV(), 100.0, 1e-9));
		TestTrue(TEXT("mm per u"), FMath::IsNearlyEqual(Shapes[0].MmPerU(), 25.0, 1e-9));
	}
	TestFalse(TEXT("missing field is an error"), FLeafletShape::ParseJson(TEXT(R"({"leaflets": [{"outline": [[0, 0]]}]})"), Shapes, Error));
	TestTrue(TEXT("error names the field"), Error.Contains(TEXT("tip_uv")));
	TestFalse(TEXT("not JSON is an error"), FLeafletShape::ParseJson(TEXT("nope"), Shapes, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLeafletMeshGeneratedFileTest, "GreenhouseSim.Plants.LeafletMesh.GeneratedFile", TestFlags)
bool FLeafletMeshGeneratedFileTest::RunTest(const FString& Parameters)
{
	// Outlines from tools/make_leaflet_textures.py (git-ignored output). Skipped when they have not been generated.
	const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("../greenhouse-edge/data/leaflets/leaflets.json"));
	FString Json;
	if (!FFileHelper::LoadFileToString(Json, *Path))
	{
		AddInfoLogged(FString::Printf(TEXT("skipped: %s not found (run make_leaflet_textures.py --generate N)"), *Path));
		return true;
	}
	TArray<FLeafletShape> Shapes;
	FString Error;
	if (!TestTrue(TEXT("parses"), FLeafletShape::ParseJson(Json, Shapes, Error)))
	{
		AddError(Error);
		return false;
	}
	const FString OutDir = FPaths::ProjectSavedDir() / TEXT("LeafletMeshCheck");
	IFileManager::Get().MakeDirectory(*OutDir, true);
	double WorstArea = 0.0, WorstStretch = 0.0;
	int32 MinTris = MAX_int32, MaxTris = 0, Missing = 0, Flipped = 0;
	for (int32 I = 0; I < Shapes.Num(); ++I)
	{
		Shapes[I].LengthMm = 60.0;
		const FLeafletMeshData M = FLeafletMesh::Build(Shapes[I], FLeafletBend(), I + 1);
		const int32 NumTris = M.Triangles.Num() / 3;
		MinTris = FMath::Min(MinTris, NumTris);
		MaxTris = FMath::Max(MaxTris, NumTris);
		WorstArea = FMath::Max(WorstArea, FMath::Abs(M.AreaMm2 / Shapes[I].AreaMm2() - 1.0));
		WorstStretch = FMath::Max(WorstStretch, M.SurfaceAreaMm2() / M.AreaMm2);
		for (const FVector2D& P : Shapes[I].Outline)
		{
			Missing += M.UVs.ContainsByPredicate([&P](const FVector2D& Uv) { return Uv.Equals(P, 1e-9); }) ? 0 : 1;
		}
		for (int32 T = 0; T < NumTris; ++T)
		{
			const FVector N = FaceNormal(M, T);
			for (int32 K = 0; K < 3; ++K)
			{
				Flipped += FVector::DotProduct(N, M.Normals[M.Triangles[3 * T + K]]) <= 0.0 ? 1 : 0;
			}
		}
		if (I < 3) // for a look: OBJ with UVs, cm
		{
			FString Obj;
			for (const FVector& V : M.Vertices) { Obj += FString::Printf(TEXT("v %.5f %.5f %.5f\n"), V.X, V.Y, V.Z); }
			for (const FVector2D& Uv : M.UVs) { Obj += FString::Printf(TEXT("vt %.6f %.6f\n"), Uv.X, 1.0 - Uv.Y); }
			for (int32 T = 0; T < NumTris; ++T)
			{
				const int32 A = M.Triangles[3 * T] + 1, B = M.Triangles[3 * T + 1] + 1, C = M.Triangles[3 * T + 2] + 1;
				Obj += FString::Printf(TEXT("f %d/%d %d/%d %d/%d\n"), A, A, C, C, B, B); // OBJ is counter-clockwise
			}
			FFileHelper::SaveStringToFile(Obj, *(OutDir / FString::Printf(TEXT("leaflet_%02d.obj"), I + 1)));
		}
	}
	AddInfoLogged(FString::Printf(TEXT("%d generated leaflets: %d..%d triangles, area error worst %.4f %%, stretch worst %.4f"),
		Shapes.Num(), MinTris, MaxTris, 100.0 * WorstArea, WorstStretch));
	TestTrue(TEXT("leaflets in the file"), Shapes.Num() > 0);
	TestTrue(TEXT("triangle budget 150..700"), MinTris >= 150 && MaxTris <= 700);
	TestTrue(TEXT("flat area within 1 % of the outline"), WorstArea < 0.01);
	// Surface area of the bent leaflet over its flat area. Lobed, serrated outlines (B1b.9) are wider and bend more at
	// the edges: about 1.064 measured, i.e. about 3 % in length, the most a lesion's mm size can be off by.
	TestTrue(TEXT("stretch at most 7 %"), WorstStretch <= 1.07);
	TestEqual(TEXT("every outline point is a mesh vertex"), Missing, 0);
	TestEqual(TEXT("no flipped triangle"), Flipped, 0);
	return true;
}

#endif
