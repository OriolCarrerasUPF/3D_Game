#pragma once

// Outdoor terrain around the colony (theory 10, "Outdoors": height maps).
//
// The terrain is a square grid of vertices raised by a grey height map image (white =
// high). The playable map stays exactly flat at y = 0: the height is multiplied by a
// mask that is 0 inside the map (plus a small margin) and rises smoothly outside it, so
// navigation, buildings and picking never see the relief. Only the mountains, craters
// and dunes around the colony do.
//
// Headless (no OpenGL): terrain.json is read here and the heights are built from plain
// float samples, so the tests can check them. TerrainRenderer turns this into a Mesh.

#include "data_load_error.h"
#include "framework/framework.h"   // Vector3

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

struct TerrainDefinition
{
	std::filesystem::path heightmap_path;
	float size_metres = 0.0f;          // side of the square terrain, centred on the map
	float max_height = 0.0f;           // metres for a white height map pixel
	float flat_margin = 0.0f;          // metres of flat ground kept around the map
	float ramp_width = 0.0f;           // metres over which the relief reaches full height
	int smoothing_passes = 0;          // 3x3 blurs of the 8-bit samples (no terracing)

	// Flat colours mixed in the shader by slope and height (no photo textures).
	Vector3 plain_color;
	Vector3 slope_color;
	Vector3 peak_color;

	std::filesystem::path noise_texture_path;  // tileable grey detail, multiplies the colour
	float noise_tiles_per_metre = 0.0f;
	float noise_strength = 0.0f;

	std::array<std::filesystem::path, 6> sky_faces;  // +X, -X, +Y, -Y, +Z, -Z
	Vector3 zenith_color;
	Vector3 sun_direction;

	Vector3 fog_color;                 // also the sky horizon colour
	float fog_start = 0.0f;            // metres from the camera
	float fog_end = 0.0f;
};

struct TerrainLoadResult
{
	TerrainDefinition definition;
	std::optional<DataLoadError> error;
	explicit operator bool() const { return !error.has_value(); }
};

// Reads and validates terrain.json; image paths are resolved next to it and must exist.
TerrainLoadResult loadTerrainDefinition(const std::filesystem::path& path);

// Rectangle of the playable map on the ground (world XZ).
struct PlayArea
{
	float min_x = 0.0f;
	float min_z = 0.0f;
	float max_x = 0.0f;
	float max_z = 0.0f;
};

class TerrainHeightfield
{
public:
	// `samples` holds resolution x resolution values in [0, 1], row by row: row 0 is the
	// smallest z, column 0 the smallest x (the top row of the height map image is the
	// smallest z). The terrain is centred on the play area. Returns false (with a message)
	// on bad input; the previous terrain is then cleared.
	bool build(const std::vector<float>& samples, int resolution, const TerrainDefinition& definition,
		const PlayArea& play_area, std::string& error);

	bool isBuilt() const { return resolution > 1; }
	int getResolution() const { return resolution; }
	float getSpacing() const { return spacing; }

	// World position and normal of grid vertex (ix, iz), ix/iz in [0, resolution).
	Vector3 getVertex(int ix, int iz) const;
	Vector3 getNormal(int ix, int iz) const;
	// Height at any point, bilinear between vertices (the triangles may differ by a few
	// centimetres on slopes). Outside the terrain the nearest edge is used.
	float heightAt(float x, float z) const;

	// 0 inside the flat zone, rising with a smoothstep to 1 at flat_margin + ramp_width
	// metres outside the play area.
	static float flatteningMask(float distance_outside, float flat_margin, float ramp_width);
	// Distance (metres) from (x, z) to the play area rectangle; 0 inside it.
	static float distanceOutside(const PlayArea& area, float x, float z);

private:
	float heightOfVertex(int ix, int iz) const { return heights[static_cast<std::size_t>(iz) * resolution + ix]; }

	int resolution = 0;
	float spacing = 0.0f;
	float min_x = 0.0f;
	float min_z = 0.0f;
	std::vector<float> heights;   // final heights in metres, mask already applied
};
