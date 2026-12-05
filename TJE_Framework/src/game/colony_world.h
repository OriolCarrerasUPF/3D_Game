#pragma once

#include "asset_catalog.h"
#include "base_layout.h"
#include "colonist_animation.h"
#include "colony_simulation.h"
#include "game_definitions.h"
#include "picking.h"
#include "rocket_landing.h"
#include "scene_parser.h"
#include "surface_height_map.h"
#include "framework/entities/entity.h"
#include "graphics/material.h"

#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

class Camera;
class Mesh;
class Shader;

// Renderable entity for one asset/material pair. It draws any number of instances:
// one instance uses the standard shader (u_model uniform), several use hardware
// instancing (u_model attribute) in a single call per material run. Instances can be
// added, moved and removed at any time, so the same class serves the static scene
// groups and per-frame dynamic views (colonists, later buildings/blueprints).
class EntityMesh : public Entity
{
public:
	EntityMesh(Mesh* mesh, const Material& material, Shader* instanced_shader,
		const Matrix44& asset_transform, const std::string& asset_id);

	// Instance matrices are placement-only; the asset normalization is applied here.
	void setInstances(const std::vector<Matrix44>& instance_transforms);
	std::size_t addInstance(const Matrix44& instance_transform);
	void setInstance(std::size_t index, const Matrix44& instance_transform);
	// Swap-and-pop removal: the last instance moves into `index`.
	void removeInstance(std::size_t index);
	void clearInstances();

	void render(Camera* camera) override;

	bool isInstanced() const { return instance_models.size() > 1; }
	// P11 frustum rejection: true when the box around every instance is fully outside the
	// camera frustum (the view is then not drawn at all). The box is recomputed only after
	// the instances change.
	bool isOutsideFrustum(Camera* camera);
	std::size_t getInstanceCount() const { return instance_models.size(); }
	const Matrix44& getInstanceModel(std::size_t index) const { return instance_models.at(index); }
	const std::string& getAssetId() const { return asset_id; }

private:
	void refreshEntityModel();

	Mesh* mesh = nullptr; // borrowed from the framework Mesh cache via AssetCatalog
	Material material;
	Shader* instanced_shader = nullptr; // borrowed from the framework Shader cache
	Matrix44 asset_transform;
	std::string asset_id;
	std::vector<Matrix44> instance_models; // final model matrices (asset then instance)
	bool bounds_dirty = true;
	Vector3 bounds_min;                    // world box of every instance (frustum rejection)
	Vector3 bounds_max;
};

using DynamicViewId = std::uint32_t;
constexpr DynamicViewId invalid_dynamic_view = 0;

// P07 build-mode preview drawn on the ground: the footprint cells (or every dragged
// corridor cell) coloured by validity, the access/entrance cells, a facing arrow, and for
// corridors the arches and junction caps the valid cells would add (plan C5.2).
struct PlacementPreview
{
	bool visible = false;
	std::vector<Cell> valid_cells;
	std::vector<Cell> invalid_cells;
	std::vector<Cell> access_cells;
	std::vector<Cell> new_corridor_cells;   // valid corridor cells (arch/junction preview)
	bool show_arrow = false;
	Cell arrow_cell;
	int quarter_turns = 0;
};

// View layer of the colony (plan C1). Owns every render view: the static scene groups
// from scene.json, dynamic views (colonists, later buildings and blueprints) addressed
// by stable integer handles, the visual floor height and the overlay layers. It reads
// the simulation through syncVisuals() and never modifies it.
class ColonyWorld
{
public:
	ColonyWorld(const AssetCatalog& assets, const GameDefinitions& definitions);
	~ColonyWorld();
	ColonyWorld(const ColonyWorld&) = delete;
	ColonyWorld& operator=(const ColonyWorld&) = delete;

	bool buildStaticViews(const SceneLoadResult& scene, DataLoadError& error);

	// ---- Simulation views -------------------------------------------------------
	// Once per frame: creates/removes colonist and building views, moves colonists
	// (interpolated by alpha between the last two ticks), rebuilds the navigation overlay
	// when the grid revision changes and refreshes the route, selection and
	// placement-ghost overlays. Building views come from the buildings.json visual
	// composition (P05) and are posed once, when the building appears.
	// `animation_dt` is the game time since the last call (real time x speed, 0 while
	// paused): it drives the colonist walk and build animations (colonist_animation).
	// Throws std::runtime_error if a role or building visual cannot be created.
	void syncVisuals(const ColonySimulation& simulation, float interpolation_alpha, float animation_dt = 0.0f);
	// Drops every simulation-driven view and overlay (restart).
	void clearSimulationViews();
	std::size_t getColonistViewCount() const { return colonist_views.size(); }
	std::size_t getBuildingViewCount() const { return building_views.size(); }

	// ---- Rocket landing (view only) ---------------------------------------------------
	// Poses the Ark shuttle and its plume (rocket_landing::Flight::pose()); hidden when
	// pose.visible is false. `animation_dt` (game time, 0 while paused) drives the flicker
	// of the flames. Throws std::runtime_error if the rocket assets are not loaded.
	void setRocket(const rocket_landing::Pose& pose, float animation_dt);
	bool isRocketVisible() const { return rocket_view != invalid_dynamic_view; }
	// Rocket asset ids (assets.json), loaded by Game with the referenced assets.
	static constexpr const char* rocket_asset_id = "rocket";
	static constexpr const char* rocket_flame_outer_asset_id = "rocket_flame_outer";
	static constexpr const char* rocket_flame_inner_asset_id = "rocket_flame_inner";
	static constexpr const char* rocket_material_id = "architecture";
	// materials.json; views with this material are drawn last with additive blending.
	static constexpr const char* rocket_flame_material_id = "rocket_flame";

	// ---- Picking (P04) ------------------------------------------------------------
	// Nearest colonist whose transformed picking bounds the ray hits; equal distances
	// resolve to the lowest ColonistId. Uses the poses from the last syncVisuals().
	bool pickColonist(const picking::Ray& ray, ColonistId& out_id, float& out_distance) const;
	// Point where the ray meets the visual ground (terrain or the 0.1 m interior floor).
	bool pickGround(const picking::Ray& ray, Vector3& out_point) const;
	// Nearest building whose box (footprint x visual height) the ray hits (P05); equal
	// distances resolve to the lowest BuildingId.
	bool pickBuilding(const picking::Ray& ray, BuildingId& out_id, float& out_distance) const;
	// Resource deposits still visible (no completed mine on them): 4 x 4 cells x rock height.
	bool pickDeposit(const picking::Ray& ray, int& out_index, float& out_distance) const;
	void setSelectedDeposit(int index) { selected_deposit = index; }

	// ---- UI-driven markers (always visible, independent of the debug overlay) -----
	void setSelectedColonist(ColonistId id) { selected_colonist = id; }
	void setSelectedBuilding(BuildingId id) { selected_building = id; }
	void setPlacementPreview(const PlacementPreview& preview) { ghost = preview; }

	// ---- Low-level dynamic views -------------------------------------------------
	// The asset must already be loaded through AssetCatalog::loadReferencedAssets().
	// Views sharing asset/material are drawn as one instanced group.
	DynamicViewId createDynamicView(const std::string& asset_id, const std::string& material_id, DataLoadError& error);
	// Gameplay position (y is the planar gameplay height, normally 0) and yaw in radians
	// using the world_transform convention. With on_visual_surface the view is drawn on the
	// visual surface height (colonists); buildings and corridor pieces stand on y = 0.
	// `scale` multiplies the asset's own scale (building visuals).
	bool setDynamicViewPose(DynamicViewId id, const Vector3& gameplay_position, float yaw_radians, float scale = 1.0f,
		bool on_visual_surface = true);
	// Same, on the visual surface and unscaled, with a local matrix applied to the model
	// before the placement (an animated colonist piece rotated about its joint).
	bool setDynamicViewLocalPose(DynamicViewId id, const Matrix44& local, const Vector3& gameplay_position,
		float yaw_radians);
	// Unscaled, at the exact gameplay position (not lifted to the visual surface), with a
	// local matrix applied first (the rocket plume: stretched, spun and moved to a nozzle).
	bool setDynamicViewMatrix(DynamicViewId id, const Matrix44& local, const Vector3& position, float yaw_radians);
	bool destroyDynamicView(DynamicViewId id);
	void clearDynamicViews();
	bool hasDynamicView(DynamicViewId id) const { return dynamic_records.count(id) != 0; }
	std::size_t getDynamicViewCount() const { return dynamic_records.size(); }

	// Visual-only height of walkable surfaces (terrain = 0; corridor and airlock floors = 0.1).
	float getVisualGroundHeight(float x, float z) const { return surface_heights.heightAt(x, z); }

	// ---- Overlay layers -------------------------------------------------------------
	// A named layer holds world-space triangles or lines drawn after the scene with
	// alpha blending; material_id selects the colour from materials.json. Debug-only
	// layers are hidden unless the debug overlay (F3) is visible.
	enum class OverlayPrimitive { Triangles, Lines };
	void setOverlayLayer(const std::string& name, const std::string& material_id, OverlayPrimitive primitive,
		const std::vector<Vector3>& vertices, bool debug_only);
	void clearOverlayLayers();
	void setDebugOverlayVisible(bool visible) { debug_overlay_visible = visible; }
	bool isDebugOverlayVisible() const { return debug_overlay_visible; }

	void render(Camera* camera);
	std::size_t getStaticViewCount() const { return static_views.size(); }
	std::size_t getInstanceCount() const { return instance_count; }
	std::size_t getInstanceCountForAsset(const std::string& asset_id) const;
	std::size_t getInstancedViewCount() const;
	// P11: views skipped by frustum rejection in the last render() / views drawn.
	std::size_t getCulledViewCount() const { return culled_views; }
	std::size_t getDrawnViewCount() const { return drawn_views; }

private:
	struct DynamicGroup
	{
		std::unique_ptr<EntityMesh> view;
		const AssetDefinition* asset = nullptr;
		float forward_yaw = 0.0f;
		std::vector<DynamicViewId> slot_owners; // slot index -> view id
	};
	struct DynamicRecord
	{
		DynamicGroup* group = nullptr;
		std::size_t slot = 0;
		Vector3 visual_position;  // last pose, for picking and markers
		float visual_yaw = 0.0f;  // includes the asset's forward-axis yaw
	};
	struct ColonistView
	{
		DynamicViewId view = invalid_dynamic_view;   // body (or the whole suit): pose, selection
		std::vector<DynamicViewId> limbs;            // leg L, leg R, arm L, arm R (animated roles)
		const AssetDefinition* picking_asset = nullptr; // whole suit (role assetId): picking box
		colonist_animation::State animation;
		bool has_last_position = false;
		Vector3 last_position;                       // visual position of the previous frame
		float display_yaw = 0.0f;                    // smoothed facing
	};
	struct BuildingView
	{
		bool complete = false;              // P07: a blueprint has no model, only the overlay
		std::vector<DynamicViewId> views;   // one per buildings.json visual
		Vector3 box_min;                    // world AABB for picking (footprint x height)
		Vector3 box_max;
	};
	struct OverlayLayer
	{
		std::unique_ptr<Mesh> mesh;
		Vector4 color;
		OverlayPrimitive primitive = OverlayPrimitive::Triangles;
		bool debug_only = true;
	};

	void syncColonists(const ColonySimulation& simulation, float alpha, float animation_dt);
	void destroyColonistView(const ColonistView& view);
	void destroyRocketViews();
	void setRocketFlames(bool lit);
	bool poseDynamicView(DynamicViewId id, const Matrix44& local, const Vector3& gameplay_position, float yaw_radians,
		float scale, bool on_visual_surface);
	void syncBuildings(const ColonySimulation& simulation);
	// Deposit rocks of the static scene are hidden while a completed mine covers them.
	void syncDepositRocks(const ColonySimulation& simulation);
	// P05B: corridor walls, arches and junction caps (plan C5.2), rebuilt when the grid
	// revision changes, plus the passage-axis offsets for colonists.
	void syncCorridorPieces(const ColonySimulation& simulation);
	float baseFloorHeight() const;
	void updateBuildingSelectionOverlay(const ColonySimulation& simulation);
	void rebuildNavigationOverlay(const NavigationGrid& grid);
	void updateRouteOverlay(const ColonySimulation& simulation, float alpha);
	void updateSelectionOverlay();
	void updateGhostOverlay(const ColonySimulation& simulation);
	// P07: blueprint footprints and their construction progress.
	void updateBlueprintOverlay(const ColonySimulation& simulation);
	void addCellQuad(std::vector<Vector3>& out, const NavigationGrid& grid, Cell cell, float inset, float lift) const;
	void renderOverlay(Camera* camera);
	std::unique_ptr<EntityMesh> makeView(const AssetDefinition& asset, const SemanticMaterial& material) const;

	const AssetCatalog* assets;
	const GameDefinitions* definitions;
	std::vector<std::unique_ptr<EntityMesh>> static_views;
	struct DepositRock
	{
		EntityMesh* view = nullptr;        // static group that draws it
		std::size_t index = 0;             // instance slot in that group
		Matrix44 transform;                // placement transform from scene.json
		float x = 0.0f;                    // world position (the deposit cell)
		float z = 0.0f;
		bool hidden = false;
	};
	std::vector<DepositRock> deposit_rocks;
	struct DepositBox
	{
		Vector3 box_min;
		Vector3 box_max;
		bool pickable = false;
	};
	std::vector<DepositBox> deposit_boxes;   // one per scenario deposit, refreshed every frame
	int selected_deposit = -1;
	std::size_t instance_count = 0;
	SurfaceHeightMap surface_heights;          // static scene + corridor/airlock floors
	SurfaceHeightMap static_surface_heights;   // static scene only (restart)
	std::vector<DynamicViewId> corridor_piece_views;
	std::uint64_t corridor_revision = std::numeric_limits<std::uint64_t>::max();
	base_layout::OffsetMap passage_offsets;

	std::map<std::pair<std::string, std::string>, DynamicGroup> dynamic_groups;
	std::unordered_map<DynamicViewId, DynamicRecord> dynamic_records;
	DynamicViewId next_dynamic_id = 1;

	std::map<ColonistId, ColonistView> colonist_views;
	DynamicViewId rocket_view = invalid_dynamic_view;
	std::vector<DynamicViewId> rocket_flames;   // per nozzle: outer plume, inner core
	float rocket_flame_time = 0.0f;
	std::map<BuildingId, BuildingView> building_views;
	BuildingId selected_building = INVALID_BUILDING;
	std::uint64_t overlay_revision = std::numeric_limits<std::uint64_t>::max();
	ColonistId selected_colonist = INVALID_COLONIST;
	PlacementPreview ghost;

	std::map<std::string, OverlayLayer> overlay_layers;
	bool debug_overlay_visible = false;
	std::size_t culled_views = 0;
	std::size_t drawn_views = 0;
};
