#include "LeafletMesh.h"

#include "Algo/Unique.h"
#include "Dom/JsonObject.h"
#include "Math/RandomStream.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	double ShoelaceUv(const TArray<FVector2D>& Poly)
	{
		double Sum = 0.0;
		for (int32 I = 0; I < Poly.Num(); ++I)
		{
			const FVector2D& A = Poly[I];
			const FVector2D& B = Poly[(I + 1) % Poly.Num()];
			Sum += A.X * B.Y - B.X * A.Y;
		}
		return 0.5 * Sum;
	}

	bool ReadVec2(const TArray<TSharedPtr<FJsonValue>>& Values, FVector2D& Out)
	{
		if (Values.Num() != 2)
		{
			return false;
		}
		double U = 0.0, V = 0.0;
		if (!Values[0]->TryGetNumber(U) || !Values[1]->TryGetNumber(V))
		{
			return false;
		}
		Out = FVector2D(U, V);
		return true;
	}

	/** u values where the horizontal line at V meets the polygon (vertices exactly on the line included). */
	void RowCrossings(const TArray<FVector2D>& Poly, double V, double& OutMin, double& OutMax)
	{
		OutMin = TNumericLimits<double>::Max();
		OutMax = -OutMin;
		auto Take = [&](double U) { OutMin = FMath::Min(OutMin, U); OutMax = FMath::Max(OutMax, U); };
		for (int32 I = 0; I < Poly.Num(); ++I)
		{
			const FVector2D& A = Poly[I];
			const FVector2D& B = Poly[(I + 1) % Poly.Num()];
			if (A.Y == V)
			{
				Take(A.X);
			}
			if ((A.Y < V && B.Y > V) || (A.Y > V && B.Y < V))
			{
				Take(A.X + (V - A.Y) / (B.Y - A.Y) * (B.X - A.X));
			}
		}
	}

	struct FHalfRow
	{
		TArray<int32> Vertices; // from the midrib outwards
		TArray<double> S;       // 0 at the midrib, 1 at the edge
	};
}

double FLeafletShape::AreaMm2() const
{
	return ShoelaceUv(Outline) * MmPerU() * MmPerV();
}

bool FLeafletShape::ParseJson(const FString& Json, TArray<FLeafletShape>& OutShapes, FString& OutError)
{
	OutShapes.Reset();
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		OutError = TEXT("leaflets.json is not a JSON object");
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Leaflets = nullptr;
	if (!Root->TryGetArrayField(TEXT("leaflets"), Leaflets))
	{
		OutError = TEXT("leaflets.json has no 'leaflets' list");
		return false;
	}
	for (int32 I = 0; I < Leaflets->Num(); ++I)
	{
		const TSharedPtr<FJsonObject>* Entry = nullptr;
		if (!(*Leaflets)[I]->TryGetObject(Entry))
		{
			OutError = FString::Printf(TEXT("leaflet %d is not an object"), I + 1);
			return false;
		}
		FLeafletShape Shape;
		const TArray<TSharedPtr<FJsonValue>>* Outline = nullptr;
		if (!(*Entry)->TryGetArrayField(TEXT("outline"), Outline))
		{
			OutError = FString::Printf(TEXT("leaflet %d: missing 'outline'"), I + 1);
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Point : *Outline)
		{
			const TArray<TSharedPtr<FJsonValue>>* Pair = nullptr;
			FVector2D Uv;
			if (!Point->TryGetArray(Pair) || !ReadVec2(*Pair, Uv))
			{
				OutError = FString::Printf(TEXT("leaflet %d: 'outline' needs [u, v] pairs"), I + 1);
				return false;
			}
			Shape.Outline.Add(Uv);
		}
		for (const TCHAR* Field : {TEXT("tip_uv"), TEXT("base_uv")})
		{
			const TArray<TSharedPtr<FJsonValue>>* Pair = nullptr;
			FVector2D Uv;
			if (!(*Entry)->TryGetArrayField(Field, Pair) || !ReadVec2(*Pair, Uv))
			{
				OutError = FString::Printf(TEXT("leaflet %d: missing or bad '%s'"), I + 1, Field);
				return false;
			}
			(FCString::Strcmp(Field, TEXT("tip_uv")) == 0 ? Shape.TipUv : Shape.BaseUv) = Uv;
		}
		if (!(*Entry)->TryGetNumberField(TEXT("margin"), Shape.Margin) || !(*Entry)->TryGetNumberField(TEXT("width_to_length"), Shape.WidthToLength))
		{
			OutError = FString::Printf(TEXT("leaflet %d: missing 'margin' or 'width_to_length'"), I + 1);
			return false;
		}
		if (Shape.Outline.Num() < 3 || ShoelaceUv(Shape.Outline) <= 0.0)
		{
			OutError = FString::Printf(TEXT("leaflet %d: outline needs 3+ points with positive area in (u, v)"), I + 1);
			return false;
		}
		OutShapes.Add(MoveTemp(Shape));
	}
	return true;
}

FLeafletMeshData FLeafletMesh::Build(const FLeafletShape& Shape, const FLeafletBend& Bend, int32 Seed)
{
	FLeafletMeshData M;
	const double MmPerU = Shape.MmPerU();
	const double MmPerV = Shape.MmPerV();
	M.MmPerUv = FVector2D(MmPerU, MmPerV);
	M.SizeMm = FVector2D(Shape.LengthMm * Shape.WidthToLength, Shape.LengthMm);
	if (Shape.Outline.Num() < 3)
	{
		return M;
	}

	// Rows: one at the height of every outline vertex.
	TArray<double> RowV;
	for (const FVector2D& P : Shape.Outline)
	{
		RowV.Add(P.Y);
	}
	RowV.Sort();
	RowV.SetNum(Algo::Unique(RowV));

	const double MidSpanV = Shape.BaseUv.Y - Shape.TipUv.Y;
	auto MidU = [&](double V)
	{
		const double A = MidSpanV != 0.0 ? (Shape.BaseUv.Y - V) / MidSpanV : 0.0;
		return FMath::Lerp(Shape.BaseUv.X, Shape.TipUv.X, A);
	};

	// Vertices in UV with their side (-1 left, +1 right, 0 midrib) and the half-row width in mm.
	TArray<int8> Side;
	TArray<double> HalfWidthMm;
	TArray<FHalfRow> Halves[2]; // [0] left, [1] right, one per row
	for (int32 R = 0; R < RowV.Num(); ++R)
	{
		const double V = RowV[R];
		double U0, U1;
		RowCrossings(Shape.Outline, V, U0, U1);
		const double Um = FMath::Clamp(MidU(V), U0, U1);
		const int32 Mid = M.UVs.Add(FVector2D(Um, V));
		Side.Add(0);
		HalfWidthMm.Add(0.0);
		for (int32 H = 0; H < 2; ++H)
		{
			const double Edge = H == 0 ? U0 : U1;
			const double Width = FMath::Abs(Edge - Um) * MmPerU;
			FHalfRow& Half = Halves[H].AddDefaulted_GetRef();
			Half.Vertices.Add(Mid);
			Half.S.Add(0.0);
			if (Width <= 1e-9)
			{
				continue;
			}
			const int32 Interior = (R % 2 == 0) ? FMath::Max(0, FMath::RoundToInt(Width / InteriorSpacingMm) - 1) : 0;
			for (int32 K = 1; K <= Interior + 1; ++K)
			{
				const double S = double(K) / (Interior + 1);
				Half.Vertices.Add(M.UVs.Add(FVector2D(K == Interior + 1 ? Edge : FMath::Lerp(Um, Edge, S), V)));
				Half.S.Add(S);
				Side.Add(H == 0 ? -1 : 1);
				HalfWidthMm.Add(Width);
			}
		}
	}

	// Flat positions in mm: x from base to tip, y across (+ towards larger u).
	TArray<FVector2D> Flat;
	for (const FVector2D& Uv : M.UVs)
	{
		Flat.Add(FVector2D((Shape.BaseUv.Y - Uv.Y) * MmPerV, (Uv.X - Shape.BaseUv.X) * MmPerU));
	}

	// Zip neighbouring rows, each half on its own, front face (+Z) wound as -(B - A) x (C - A).
	auto AddTriangle = [&](int32 A, int32 B, int32 C)
	{
		const FVector2D AB = Flat[B] - Flat[A], AC = Flat[C] - Flat[A];
		const double Cross = AB.X * AC.Y - AB.Y * AC.X;
		if (FMath::Abs(Cross) < 1e-10)
		{
			return; // degenerate (collinear) triangle
		}
		if (Cross > 0.0)
		{
			Swap(B, C);
		}
		M.Triangles.Append({A, B, C});
	};
	for (int32 H = 0; H < 2; ++H)
	{
		for (int32 R = 0; R + 1 < RowV.Num(); ++R)
		{
			const FHalfRow& Lo = Halves[H][R];
			const FHalfRow& Hi = Halves[H][R + 1];
			int32 I = 0, J = 0;
			while (I + 1 < Lo.Vertices.Num() || J + 1 < Hi.Vertices.Num())
			{
				const bool bAdvanceLo = J + 1 >= Hi.Vertices.Num() || (I + 1 < Lo.Vertices.Num() && Lo.S[I + 1] <= Hi.S[J + 1]);
				if (bAdvanceLo)
				{
					AddTriangle(Lo.Vertices[I], Lo.Vertices[I + 1], Hi.Vertices[J]);
					++I;
				}
				else
				{
					AddTriangle(Lo.Vertices[I], Hi.Vertices[J + 1], Hi.Vertices[J]);
					++J;
				}
			}
		}
	}

	// Bend.
	const double TipX = MidSpanV * MmPerV;
	FRandomStream Random(Seed);
	const double Phase[2] = {Random.FRandRange(0.0, 2.0 * PI), Random.FRandRange(0.0, 2.0 * PI)};
	const double FoldTan = FMath::Tan(FMath::DegreesToRadians(Bend.MidribFoldDeg));
	M.Vertices.SetNum(M.UVs.Num());
	for (int32 I = 0; I < M.UVs.Num(); ++I)
	{
		const double X = Flat[I].X;
		const double S = TipX > 0.0 ? FMath::Clamp(X / TipX, 0.0, 1.0) : 0.0;
		const double YMid = (MidU(M.UVs[I].Y) - Shape.BaseUv.X) * MmPerU;
		const double D = Flat[I].Y - YMid;
		double Cross = FMath::Abs(D) * FoldTan;
		if (Side[I] != 0 && HalfWidthMm[I] > 0.0)
		{
			const double Out = FMath::Abs(D) / HalfWidthMm[I];
			Cross += Bend.EdgeWaveMm * Out * Out * FMath::Sin(2.0 * PI * Bend.EdgeWaves * S + Phase[Side[I] < 0 ? 0 : 1]);
		}
		const double Height = Bend.ArchMm * 4.0 * S * (1.0 - S) - Bend.TipDroopMm * S * S;
		const double Theta = FMath::DegreesToRadians(Bend.TwistDeg) * S;
		const double Cos = FMath::Cos(Theta), Sin = FMath::Sin(Theta);
		M.Vertices[I] = FVector(X, YMid + D * Cos - Cross * Sin, Height + D * Sin + Cross * Cos) / 10.0; // mm -> cm
	}

	// Area-weighted vertex normals; flat area.
	M.Normals.Init(FVector::ZeroVector, M.Vertices.Num());
	for (int32 T = 0; T < M.Triangles.Num(); T += 3)
	{
		const int32 A = M.Triangles[T], B = M.Triangles[T + 1], C = M.Triangles[T + 2];
		const FVector N = -FVector::CrossProduct(M.Vertices[B] - M.Vertices[A], M.Vertices[C] - M.Vertices[A]);
		M.Normals[A] += N;
		M.Normals[B] += N;
		M.Normals[C] += N;
		const FVector2D AB = Flat[B] - Flat[A], AC = Flat[C] - Flat[A];
		M.AreaMm2 += 0.5 * FMath::Abs(AB.X * AC.Y - AB.Y * AC.X);
	}
	for (FVector& N : M.Normals)
	{
		N = N.GetSafeNormal(UE_DOUBLE_SMALL_NUMBER, FVector::UpVector);
	}
	return M;
}

bool FLeafletMeshData::PointAtUv(const FVector2D& Uv, FVector& OutPoint, FVector& OutNormal) const
{
	if (Uv.X < 0.0 || Uv.X > 1.0 || Uv.Y < 0.0 || Uv.Y > 1.0)
	{
		return false;
	}
	for (int32 T = 0; T < Triangles.Num(); T += 3)
	{
		const int32 A = Triangles[T], B = Triangles[T + 1], C = Triangles[T + 2];
		const FVector2D E0 = UVs[B] - UVs[A], E1 = UVs[C] - UVs[A], P = Uv - UVs[A];
		const double Det = E0.X * E1.Y - E0.Y * E1.X;
		if (FMath::Abs(Det) < 1e-18)
		{
			continue;
		}
		const double W1 = (P.X * E1.Y - P.Y * E1.X) / Det;
		const double W2 = (E0.X * P.Y - E0.Y * P.X) / Det;
		const double W0 = 1.0 - W1 - W2;
		constexpr double Eps = -1e-9;
		if (W0 >= Eps && W1 >= Eps && W2 >= Eps)
		{
			OutPoint = Vertices[A] * W0 + Vertices[B] * W1 + Vertices[C] * W2;
			OutNormal = (Normals[A] * W0 + Normals[B] * W1 + Normals[C] * W2).GetSafeNormal(UE_DOUBLE_SMALL_NUMBER, FVector::UpVector);
			return true;
		}
	}
	return false;
}

double FLeafletMeshData::SurfaceAreaMm2() const
{
	double Area = 0.0;
	for (int32 T = 0; T < Triangles.Num(); T += 3)
	{
		const FVector& A = Vertices[Triangles[T]];
		Area += 0.5 * FVector::CrossProduct(Vertices[Triangles[T + 1]] - A, Vertices[Triangles[T + 2]] - A).Size();
	}
	return Area * 100.0; // cm² -> mm²
}
