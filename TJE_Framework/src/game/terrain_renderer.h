#pragma once

// OpenGL side of the outdoor environment (theory 10, "Outdoors"): the terrain mesh built
// from the height map, its shader (flat colours by slope and height, a soft noise and
// fog) and the cubemap skybox drawn behind everything.

#include "terrain_heightfield.h"

#include <memory>
#include <string>

class Camera;
class Mesh;
class Shader;
class Texture;

class TerrainRenderer
{
public:
	TerrainRenderer();
	~TerrainRenderer();
	TerrainRenderer(const TerrainRenderer&) = delete;
	TerrainRenderer& operator=(const TerrainRenderer&) = delete;

	// Loads the height map, builds the mesh and loads the shaders and textures.
	bool load(const TerrainDefinition& definition, const PlayArea& play_area, std::string& error);

	// Draw order: sky first (no depth), then the terrain, then the colony.
	void renderSky(Camera* camera);
	void renderTerrain(Camera* camera);

	// Visual height of the relief at (x, z); 0 everywhere on the playable map.
	float heightAt(float x, float z) const { return heightfield.heightAt(x, z); }
	const TerrainHeightfield& getHeightfield() const { return heightfield; }

private:
	TerrainDefinition definition;
	TerrainHeightfield heightfield;
	std::unique_ptr<Mesh> terrain_mesh;
	std::unique_ptr<Mesh> sky_mesh;
	Shader* terrain_shader = nullptr;   // framework Shader cache
	Shader* sky_shader = nullptr;
	Texture* noise_texture = nullptr;   // framework Texture cache
	Texture* sky_cubemap = nullptr;     // registered in the Texture cache by loadCubemap
};
