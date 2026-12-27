#pragma once

#include "CoreMinimal.h"

/**
 * Outline of one leaflet, as written by greenhouse-edge/tools/make_leaflet_textures.py (leaflets.json).
 * UV is Unreal's texture convention: origin top-left, u right, v down. The tip is at the top (small v),
 * the base (where the leaflet stalk joins) at the bottom. The leaflet's bounding box fills
 * [Margin, 1 - Margin] on both axes.
 */
struct GREENHOUSESIM_API FLeafletShape
{
	/** Closed polygon (last point not repeated), positive shoelace area in (u, v). */
	TArray<FVector2D> Outline;
	FVector2D TipUv = FVector2D(0.5, 0.0);
	FVector2D BaseUv = FVector2D(0.5, 1.0);
	double Margin = 1.0 / 64.0;
	/** Real width / length of the leaflet. */
	double WidthToLength = 0.55;
	/** Real length (base to tip), chosen by the plant. */
	double LengthMm = 60.0;

	double MmPerV() const { return LengthMm / (1.0 - 2.0 * Margin); }
	double MmPerU() const { return LengthMm * WidthToLength / (1.0 - 2.0 * Margin); }
	/** Shoelace area of the outline in mm² (one side). */
	double AreaMm2() const;

	/**
	 * A tomato-like outline made here, for plants without outlines from leaflets.json (tests, a fresh checkout):
	 * ovate, long pointed tip, uneven rounded teeth, a little asymmetric; both sides sampled at the same heights,
	 * like make_leaflet_textures.py. Same seed, same outline.
	 */
	static FLeafletShape Generated(int32 Seed, int32 PointsPerSide = 80);

	/** Reads every leaflet of a leaflets.json document. LengthMm keeps its default. */
	static bool ParseJson(const FString& Json, TArray<FLeafletShape>& OutShapes, FString& OutError);
};

/** How a flat leaflet is bent. All zero gives a flat leaflet in the local XY plane. */
struct GREENHOUSESIM_API FLeafletBend
{
	/** Each half rises from the midrib at this angle (a V opening upwards). */
	double MidribFoldDeg = 12.0;
	/** The midrib's middle rises this much above the base-tip line. */
	double ArchMm = 3.0;
	/** The tip sinks this much (on top of the arch). */
	double TipDroopMm = 5.0;
	/** Up-down wave of the edges, growing from 0 at the midrib to this at the edge. Steep waves stretch the
	 * surface (lesion sizes assume a leaflet bends without stretching): keep EdgeWaveMm * EdgeWaves / length small. */
	double EdgeWaveMm = 0.8;
	/** Number of waves along each edge. */
	double EdgeWaves = 3.0;
	/** Rotation of the cross-section about the midrib, from 0 at the base to this at the tip. */
	double TwistDeg = 6.0;

	static FLeafletBend Flat() { return FLeafletBend{0.0, 0.0, 0.0, 0.0, 0.0, 0.0}; }
};

/**
 * One leaflet's mesh in its local frame (cm): origin at the base, +X towards the tip, +Y towards larger u,
 * +Z the upper (front) side. Triangles are front-facing for the engine: for triangle (A, B, C) the face normal
 * is -(B - A) x (C - A), the same winding as ATomatoPlant's placeholder leaflets.
 */
struct GREENHOUSESIM_API FLeafletMeshData
{
	TArray<FVector> Vertices;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<int32> Triangles;
	/** Width (u) and length (v) of the leaflet's bounding box, and mm per UV unit on each axis. */
	FVector2D SizeMm = FVector2D::ZeroVector;
	FVector2D MmPerUv = FVector2D::ZeroVector;
	/** Flat area of the triangles in mm² (one side): the outline's area. */
	double AreaMm2 = 0.0;

	/** Point and unit normal on the bent leaflet at a UV; false if the UV is not on the leaflet. */
	bool PointAtUv(const FVector2D& Uv, FVector& OutPoint, FVector& OutNormal) const;
	/** Area of the bent surface in mm². */
	double SurfaceAreaMm2() const;
};

struct GREENHOUSESIM_API FLeafletMesh
{
	/**
	 * Triangulates the outline in rows (one per outline vertex height, each with a vertex on the midrib),
	 * then bends it. The outline must be monotone in v on each side of the midrib, as generated outlines are;
	 * notches that fold back are filled. Seed sets the phase of the edge waves.
	 */
	static FLeafletMeshData Build(const FLeafletShape& Shape, const FLeafletBend& Bend, int32 Seed, double SpacingMm = InteriorSpacingMm);

	/** Spacing of the extra vertices between the midrib and the edge, in mm. */
	static constexpr double InteriorSpacingMm = 8.0;
};
