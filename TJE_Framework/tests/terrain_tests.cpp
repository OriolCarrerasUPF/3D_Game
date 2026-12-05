// Height-map terrain around the map (theory 10, "Outdoors"): the shipped terrain.json
// loads, the playable map stays exactly flat and the relief rises outside it.

#include "test_harness.h"

#include "game/terrain_heightfield.h"

#include <cmath>
#include <vector>

namespace
{
	TerrainDefinition makeDefinition()
	{
		TerrainDefinition definition;
		definition.size_metres = 256.0f;
		definition.max_height = 50.0f;
		definition.flat_margin = 4.0f;
		definition.ramp_width = 40.0f;
		definition.smoothing_passes = 1;
		return definition;
	}

	PlayArea makeMap()
	{
		return PlayArea{ -32.0f, -32.0f, 32.0f, 32.0f };
	}
}

TEST_CASE("terrain: the shipped terrain.json loads")
{
	const TerrainLoadResult result = loadTerrainDefinition("data/arkfall/terrain.json");
	CHECK(result);
	if (!result)
		return;
	const TerrainDefinition& definition = result.definition;
	CHECK(definition.size_metres > 64.0f);   // reaches beyond the 64 m map
	CHECK(definition.fog_end > definition.fog_start);
	CHECK(definition.heightmap_path.filename() == "heightmap.png");
	CHECK(definition.sky_faces[0].filename() == "sky_px.png");
	CHECK(definition.sky_faces[5].filename() == "sky_nz.png");
}

TEST_CASE("terrain: the mask is 0 on the map and rises smoothly outside it")
{
	const PlayArea map = makeMap();
	CHECK(TerrainHeightfield::distanceOutside(map, 0.0f, 0.0f) == 0.0f);
	CHECK(TerrainHeightfield::distanceOutside(map, 32.0f, -32.0f) == 0.0f);
	CHECK(std::fabs(TerrainHeightfield::distanceOutside(map, 40.0f, 0.0f) - 8.0f) < 1e-5f);
	CHECK(std::fabs(TerrainHeightfield::distanceOutside(map, 35.0f, 36.0f) - 5.0f) < 1e-5f);

	CHECK(TerrainHeightfield::flatteningMask(0.0f, 4.0f, 40.0f) == 0.0f);
	CHECK(TerrainHeightfield::flatteningMask(4.0f, 4.0f, 40.0f) == 0.0f);
	CHECK(std::fabs(TerrainHeightfield::flatteningMask(24.0f, 4.0f, 40.0f) - 0.5f) < 1e-5f);
	CHECK(TerrainHeightfield::flatteningMask(44.0f, 4.0f, 40.0f) == 1.0f);
	CHECK(TerrainHeightfield::flatteningMask(500.0f, 4.0f, 40.0f) == 1.0f);
}

TEST_CASE("terrain: the playable map is exactly flat even under a white height map")
{
	const int resolution = 129;   // 2 m between vertices on 256 m
	const std::vector<float> white(static_cast<std::size_t>(resolution) * resolution, 1.0f);
	TerrainHeightfield field;
	std::string error;
	CHECK(field.build(white, resolution, makeDefinition(), makeMap(), error));
	CHECK(field.isBuilt());
	CHECK(std::fabs(field.getSpacing() - 2.0f) < 1e-5f);

	// Every vertex on the map (and in the flat margin) is at 0, with an upward normal.
	for (int z = 0; z < resolution; ++z)
		for (int x = 0; x < resolution; ++x)
		{
			const Vector3 p = field.getVertex(x, z);
			if (TerrainHeightfield::distanceOutside(makeMap(), p.x, p.z) <= 4.0f)
				CHECK(p.y == 0.0f);
		}
	CHECK(field.heightAt(0.0f, 0.0f) == 0.0f);
	CHECK(field.heightAt(-31.5f, 31.5f) == 0.0f);
	const Vector3 centre_normal = field.getNormal(resolution / 2, resolution / 2);
	CHECK(std::fabs(centre_normal.y - 1.0f) < 1e-5f);

	// Far outside the map the full height is reached; in between it grows.
	CHECK(std::fabs(field.heightAt(120.0f, 0.0f) - 50.0f) < 1e-3f);
	const float ramp = field.heightAt(56.0f, 0.0f);
	CHECK(ramp > 0.0f && ramp < 50.0f);
	CHECK(field.heightAt(48.0f, 0.0f) < field.heightAt(60.0f, 0.0f));
	// Outside the terrain the nearest edge is used.
	CHECK(std::fabs(field.heightAt(10000.0f, 0.0f) - 50.0f) < 1e-3f);
}

TEST_CASE("terrain: the grid is centred on the map and follows the image")
{
	// A ramp image: 0 on the first column, 1 on the last.
	const int resolution = 129;
	std::vector<float> ramp(static_cast<std::size_t>(resolution) * resolution);
	for (int z = 0; z < resolution; ++z)
		for (int x = 0; x < resolution; ++x)
			ramp[static_cast<std::size_t>(z) * resolution + x] = x / float(resolution - 1);
	TerrainDefinition definition = makeDefinition();
	definition.smoothing_passes = 0;
	TerrainHeightfield field;
	std::string error;
	CHECK(field.build(ramp, resolution, definition, makeMap(), error));

	const Vector3 first = field.getVertex(0, 0);
	const Vector3 last = field.getVertex(resolution - 1, resolution - 1);
	CHECK(std::fabs(first.x + 128.0f) < 1e-4f && std::fabs(first.z + 128.0f) < 1e-4f);
	CHECK(std::fabs(last.x - 128.0f) < 1e-4f && std::fabs(last.z - 128.0f) < 1e-4f);
	// Higher x -> brighter pixel -> higher ground (both far from the map, mask = 1).
	CHECK(field.heightAt(110.0f, 110.0f) > field.heightAt(-110.0f, 110.0f));
	// A slope that rises toward +x has a normal leaning toward -x.
	CHECK(field.getNormal(120, 120).x < 0.0f);
}

TEST_CASE("terrain: bad height maps are refused")
{
	TerrainHeightfield field;
	std::string error;
	CHECK(!field.build({}, 0, makeDefinition(), makeMap(), error));
	CHECK(!field.build(std::vector<float>(10, 0.5f), 3, makeDefinition(), makeMap(), error));
	CHECK(!field.isBuilt());
	CHECK(field.heightAt(0.0f, 0.0f) == 0.0f);
}
