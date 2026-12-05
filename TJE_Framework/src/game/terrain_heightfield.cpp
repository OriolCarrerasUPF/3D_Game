#include "terrain_heightfield.h"

#include "json_data.h"

#include <algorithm>
#include <cmath>

namespace
{
	bool readColor3(const json_data::Json& value, Vector3& output, const std::filesystem::path& file,
		const std::string& pointer, DataLoadError& error)
	{
		if (!json_data::readVector3(value, output, file, pointer, error))
			return false;
		if (output.x < 0.0f || output.x > 1.0f || output.y < 0.0f || output.y > 1.0f || output.z < 0.0f || output.z > 1.0f)
		{
			error = json_data::makeError(file, pointer, "colour components must be in [0, 1]");
			return false;
		}
		return true;
	}
}

TerrainLoadResult loadTerrainDefinition(const std::filesystem::path& path)
{
	using json_data::Json;
	using json_data::childPointer;

	TerrainLoadResult result;
	TerrainDefinition& out = result.definition;
	DataLoadError error;
	Json document;
	const std::filesystem::path base = path.parent_path();
	auto fail = [&]() { result.error = error; return result; };

	if (!json_data::loadJson(path, document, error) ||
		!json_data::validateKeys(document, { "schemaVersion", "heightmap", "sizeMetres", "maxHeightMetres",
			"flatMarginMetres", "rampWidthMetres", "smoothingPasses", "colors", "noise", "sky", "fog" }, {}, path, "", error) ||
		!json_data::checkSchemaVersion(document, 1, path, error) ||
		!json_data::resolveDataPath(base, base, document["heightmap"], out.heightmap_path, path, "/heightmap", error) ||
		!json_data::readFloatInRange(document["sizeMetres"], 64.0f, 8192.0f, out.size_metres, path, "/sizeMetres", error) ||
		!json_data::readFloatInRange(document["maxHeightMetres"], 0.0f, 1000.0f, out.max_height, path, "/maxHeightMetres", error) ||
		!json_data::readFloatInRange(document["flatMarginMetres"], 0.0f, 1000.0f, out.flat_margin, path, "/flatMarginMetres", error) ||
		!json_data::readFloatInRange(document["rampWidthMetres"], 1.0f, 4000.0f, out.ramp_width, path, "/rampWidthMetres", error) ||
		!json_data::readInt(document["smoothingPasses"], out.smoothing_passes, 0, 16, path, "/smoothingPasses", error))
		return fail();

	const Json& colors = document["colors"];
	if (!json_data::validateKeys(colors, { "plain", "slope", "peak" }, {}, path, "/colors", error) ||
		!readColor3(colors["plain"], out.plain_color, path, "/colors/plain", error) ||
		!readColor3(colors["slope"], out.slope_color, path, "/colors/slope", error) ||
		!readColor3(colors["peak"], out.peak_color, path, "/colors/peak", error))
		return fail();

	const Json& noise = document["noise"];
	if (!json_data::validateKeys(noise, { "texture", "tilesPerMetre", "strength" }, {}, path, "/noise", error) ||
		!json_data::resolveDataPath(base, base, noise["texture"], out.noise_texture_path, path, "/noise/texture", error) ||
		!json_data::readFloatInRange(noise["tilesPerMetre"], 0.0001f, 10.0f, out.noise_tiles_per_metre, path, "/noise/tilesPerMetre", error) ||
		!json_data::readFloatInRange(noise["strength"], 0.0f, 1.0f, out.noise_strength, path, "/noise/strength", error))
		return fail();

	const Json& sky = document["sky"];
	if (!json_data::validateKeys(sky, { "faces", "zenithColor", "sunDirection" }, {}, path, "/sky", error) ||
		!json_data::requireArray(sky["faces"], 6, path, "/sky/faces", error))
		return fail();
	if (sky["faces"].size() != 6)
	{
		error = json_data::makeError(path, "/sky/faces", "expected exactly 6 cubemap faces (+X, -X, +Y, -Y, +Z, -Z)");
		return fail();
	}
	for (std::size_t i = 0; i < 6; ++i)
		if (!json_data::resolveDataPath(base, base, sky["faces"][i], out.sky_faces[i], path, childPointer("/sky/faces", i), error))
			return fail();
	if (!readColor3(sky["zenithColor"], out.zenith_color, path, "/sky/zenithColor", error) ||
		!json_data::readVector3(sky["sunDirection"], out.sun_direction, path, "/sky/sunDirection", error))
		return fail();
	if (out.sun_direction.length() < 0.001f)
	{
		error = json_data::makeError(path, "/sky/sunDirection", "the sun direction cannot be zero");
		return fail();
	}

	const Json& fog = document["fog"];
	if (!json_data::validateKeys(fog, { "color", "startMetres", "endMetres" }, {}, path, "/fog", error) ||
		!readColor3(fog["color"], out.fog_color, path, "/fog/color", error) ||
		!json_data::readFloatInRange(fog["startMetres"], 0.0f, 10000.0f, out.fog_start, path, "/fog/startMetres", error) ||
		!json_data::readFloatInRange(fog["endMetres"], 0.0f, 10000.0f, out.fog_end, path, "/fog/endMetres", error))
		return fail();
	if (out.fog_end <= out.fog_start)
	{
		error = json_data::makeError(path, "/fog/endMetres", "must be greater than startMetres");
		return fail();
	}
	return result;
}

float TerrainHeightfield::flatteningMask(float distance_outside, float flat_margin, float ramp_width)
{
	if (distance_outside <= flat_margin)
		return 0.0f;
	const float t = std::clamp((distance_outside - flat_margin) / ramp_width, 0.0f, 1.0f);
	return t * t * (3.0f - 2.0f * t);
}

float TerrainHeightfield::distanceOutside(const PlayArea& area, float x, float z)
{
	const float dx = std::max({ area.min_x - x, 0.0f, x - area.max_x });
	const float dz = std::max({ area.min_z - z, 0.0f, z - area.max_z });
	return std::sqrt(dx * dx + dz * dz);
}

bool TerrainHeightfield::build(const std::vector<float>& samples, int new_resolution,
	const TerrainDefinition& definition, const PlayArea& play_area, std::string& error)
{
	resolution = 0;
	heights.clear();
	if (new_resolution < 2 || samples.size() != static_cast<std::size_t>(new_resolution) * new_resolution)
	{
		error = "the height map must be a square of at least 2 x 2 samples";
		return false;
	}

	// Smooth the 8-bit samples a little, so slopes do not show 0.4 m steps.
	std::vector<float> smoothed = samples;
	std::vector<float> scratch(smoothed.size());
	const int n = new_resolution;
	for (int pass = 0; pass < definition.smoothing_passes; ++pass)
	{
		for (int z = 0; z < n; ++z)
			for (int x = 0; x < n; ++x)
			{
				float sum = 0.0f;
				int count = 0;
				for (int dz = -1; dz <= 1; ++dz)
					for (int dx = -1; dx <= 1; ++dx)
					{
						const int sx = x + dx, sz = z + dz;
						if (sx < 0 || sz < 0 || sx >= n || sz >= n)
							continue;
						sum += smoothed[static_cast<std::size_t>(sz) * n + sx];
						++count;
					}
				scratch[static_cast<std::size_t>(z) * n + x] = sum / count;
			}
		smoothed.swap(scratch);
	}

	resolution = n;
	spacing = definition.size_metres / (n - 1);
	const float centre_x = (play_area.min_x + play_area.max_x) * 0.5f;
	const float centre_z = (play_area.min_z + play_area.max_z) * 0.5f;
	min_x = centre_x - definition.size_metres * 0.5f;
	min_z = centre_z - definition.size_metres * 0.5f;

	heights.resize(smoothed.size());
	for (int z = 0; z < n; ++z)
		for (int x = 0; x < n; ++x)
		{
			const float wx = min_x + x * spacing;
			const float wz = min_z + z * spacing;
			const float mask = flatteningMask(distanceOutside(play_area, wx, wz), definition.flat_margin, definition.ramp_width);
			const std::size_t i = static_cast<std::size_t>(z) * n + x;
			// mask == 0 gives exactly 0.0f, so the map stays perfectly flat.
			heights[i] = mask == 0.0f ? 0.0f : std::clamp(smoothed[i], 0.0f, 1.0f) * definition.max_height * mask;
		}
	return true;
}

Vector3 TerrainHeightfield::getVertex(int ix, int iz) const
{
	return Vector3(min_x + ix * spacing, heightOfVertex(ix, iz), min_z + iz * spacing);
}

Vector3 TerrainHeightfield::getNormal(int ix, int iz) const
{
	// Central differences (one-sided at the border).
	const int x0 = std::max(ix - 1, 0), x1 = std::min(ix + 1, resolution - 1);
	const int z0 = std::max(iz - 1, 0), z1 = std::min(iz + 1, resolution - 1);
	const float dhdx = (heightOfVertex(x1, iz) - heightOfVertex(x0, iz)) / ((x1 - x0) * spacing);
	const float dhdz = (heightOfVertex(ix, z1) - heightOfVertex(ix, z0)) / ((z1 - z0) * spacing);
	Vector3 normal(-dhdx, 1.0f, -dhdz);
	normal.normalize();
	return normal;
}

float TerrainHeightfield::heightAt(float x, float z) const
{
	if (!isBuilt())
		return 0.0f;
	const float gx = std::clamp((x - min_x) / spacing, 0.0f, static_cast<float>(resolution - 1));
	const float gz = std::clamp((z - min_z) / spacing, 0.0f, static_cast<float>(resolution - 1));
	const int ix = std::min(static_cast<int>(gx), resolution - 2);
	const int iz = std::min(static_cast<int>(gz), resolution - 2);
	const float fx = gx - ix, fz = gz - iz;
	const float h00 = heightOfVertex(ix, iz), h10 = heightOfVertex(ix + 1, iz);
	const float h01 = heightOfVertex(ix, iz + 1), h11 = heightOfVertex(ix + 1, iz + 1);
	return (h00 * (1.0f - fx) + h10 * fx) * (1.0f - fz) + (h01 * (1.0f - fx) + h11 * fx) * fz;
}
