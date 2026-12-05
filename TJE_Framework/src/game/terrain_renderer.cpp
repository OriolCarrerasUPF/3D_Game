#include "terrain_renderer.h"

#include "framework/camera.h"
#include "graphics/mesh.h"
#include "graphics/shader.h"
#include "graphics/texture.h"

#include <iostream>

TerrainRenderer::TerrainRenderer() = default;
TerrainRenderer::~TerrainRenderer() = default;

bool TerrainRenderer::load(const TerrainDefinition& new_definition, const PlayArea& play_area, std::string& error)
{
	definition = new_definition;

	// 1. Height map image -> samples in [0, 1] (red channel of the grey PNG). Image row 0
	//    is the top of the PNG, which TerrainHeightfield takes as the smallest z.
	Image image;
	const std::string heightmap = definition.heightmap_path.string();
	if (!image.loadPNG(heightmap.c_str(), false) || image.width != image.height || image.width < 2)
	{
		error = heightmap + ": cannot read the height map (it must be a square PNG)";
		return false;
	}
	const int resolution = static_cast<int>(image.width);
	std::vector<float> samples(static_cast<std::size_t>(resolution) * resolution);
	for (int z = 0; z < resolution; ++z)
		for (int x = 0; x < resolution; ++x)
			samples[static_cast<std::size_t>(z) * resolution + x] =
				image.data[(static_cast<std::size_t>(z) * resolution + x) * image.bytes_per_pixel] / 255.0f;
	if (!heightfield.build(samples, resolution, definition, play_area, error))
	{
		error = heightmap + ": " + error;
		return false;
	}

	// 2. Mesh: one vertex per sample, two triangles per grid square (indexed).
	terrain_mesh = std::make_unique<Mesh>();
	Mesh& mesh = *terrain_mesh;
	const std::size_t vertex_count = static_cast<std::size_t>(resolution) * resolution;
	mesh.vertices.reserve(vertex_count);
	mesh.normals.reserve(vertex_count);
	mesh.uvs.reserve(vertex_count);
	for (int z = 0; z < resolution; ++z)
		for (int x = 0; x < resolution; ++x)
		{
			mesh.vertices.push_back(heightfield.getVertex(x, z));
			mesh.normals.push_back(heightfield.getNormal(x, z));
			mesh.uvs.push_back(Vector2(x / float(resolution - 1), z / float(resolution - 1)));
		}
	mesh.indices.reserve(static_cast<std::size_t>(resolution - 1) * (resolution - 1) * 2);
	for (int z = 0; z + 1 < resolution; ++z)
		for (int x = 0; x + 1 < resolution; ++x)
		{
			const unsigned int a = z * resolution + x;         // (x,   z)
			const unsigned int b = a + 1;                      // (x+1, z)
			const unsigned int c = a + resolution;             // (x,   z+1)
			const unsigned int d = c + 1;                      // (x+1, z+1)
			mesh.indices.push_back(Vector3u(a, c, b));         // counter-clockwise seen from above
			mesh.indices.push_back(Vector3u(b, c, d));
		}
	mesh.updateBoundingBox();
	mesh.uploadToVRAM();

	// 3. Shaders and textures.
	terrain_shader = Shader::Get("data/shaders/basic.vs", "data/shaders/terrain.fs");
	sky_shader = Shader::Get("data/shaders/skybox.vs", "data/shaders/skybox.fs");
	if (!terrain_shader || !terrain_shader->compiled || !sky_shader || !sky_shader->compiled)
	{
		error = "data/shaders: the terrain or skybox shader did not compile";
		return false;
	}
	const std::string noise = definition.noise_texture_path.string();
	noise_texture = Texture::Get(noise.c_str(), true, true);
	if (!noise_texture)
	{
		error = noise + ": cannot load the ground noise texture";
		return false;
	}

	std::vector<std::string> faces;
	for (const std::filesystem::path& face : definition.sky_faces)
		faces.push_back(face.string());
	sky_cubemap = new Texture();
	if (!sky_cubemap->loadCubemap("arkfall_sky", faces, true, false))
	{
		delete sky_cubemap;   // only registered in the Texture cache on success
		sky_cubemap = nullptr;
		error = faces.front() + ": cannot load the sky cubemap";
		return false;
	}
	sky_mesh = std::make_unique<Mesh>();
	sky_mesh->createCube();
	sky_mesh->uploadToVRAM();

	std::cout << " + Terrain: " << resolution << " x " << resolution << " vertices, "
		<< mesh.indices.size() << " triangles, " << definition.size_metres << " m wide" << std::endl;
	return true;
}

void TerrainRenderer::renderSky(Camera* camera)
{
	if (!camera || !sky_mesh || !sky_cubemap)
		return;
	// Drawn first and without depth, so everything else is painted over it.
	glDisable(GL_DEPTH_TEST);
	glDepthMask(GL_FALSE);
	sky_shader->enable();
	sky_shader->setUniform("u_viewprojection", camera->viewprojection_matrix);
	sky_shader->setUniform("u_camera_position", camera->eye);
	sky_shader->setUniform("u_sky", sky_cubemap, 0);
	sky_mesh->render(GL_TRIANGLES);
	sky_shader->disable();
	glDepthMask(GL_TRUE);
	glEnable(GL_DEPTH_TEST);
}

void TerrainRenderer::renderTerrain(Camera* camera)
{
	if (!camera || !terrain_mesh)
		return;
	terrain_shader->enable();
	terrain_shader->setUniform("u_viewprojection", camera->viewprojection_matrix);
	terrain_shader->setUniform("u_model", Matrix44());
	terrain_shader->setUniform("u_plain_color", definition.plain_color);
	terrain_shader->setUniform("u_slope_color", definition.slope_color);
	terrain_shader->setUniform("u_peak_color", definition.peak_color);
	terrain_shader->setUniform("u_max_height", definition.max_height);
	terrain_shader->setUniform("u_noise", noise_texture, 0);
	terrain_shader->setUniform("u_noise_tiling", definition.noise_tiles_per_metre);
	terrain_shader->setUniform("u_noise_strength", definition.noise_strength);
	terrain_shader->setUniform("u_light_direction", definition.sun_direction);
	terrain_shader->setUniform("u_camera_position", camera->eye);
	terrain_shader->setUniform("u_fog_color", definition.fog_color);
	terrain_shader->setUniform("u_fog_start", definition.fog_start);
	terrain_shader->setUniform("u_fog_end", definition.fog_end);
	terrain_mesh->render(GL_TRIANGLES);
	terrain_shader->disable();
}
