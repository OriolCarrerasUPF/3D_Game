#include "colony_world.h"

#include "world_transform.h"

#include "framework/camera.h"
#include "graphics/mesh.h"
#include "graphics/shader.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace
{
	Matrix44 makeSceneTransform(const StaticSceneInstance& instance)
	{
		return world_transform::makeInstanceTransform(instance.position,
			instance.rotation_y_degrees * DEG2RAD, instance.scale);
	}

	Matrix44 makeAssetTransform(const AssetDefinition& asset)
	{
		return world_transform::makeAssetTransform(asset.default_scale, asset.pivot_offset);
	}

	// World XZ rectangle and top height of an instance's picking bounds.
	void registerWalkableSurface(SurfaceHeightMap& heights, const AssetDefinition& asset, const Matrix44& instance_transform)
	{
		const Vector3& lo = asset.picking_bounds_min;
		const Vector3& hi = asset.picking_bounds_max;
		float min_x = std::numeric_limits<float>::max(), min_z = std::numeric_limits<float>::max();
		float max_x = std::numeric_limits<float>::lowest(), max_z = std::numeric_limits<float>::lowest();
		float top_y = std::numeric_limits<float>::lowest();
		for (int corner = 0; corner < 8; ++corner)
		{
			const Vector3 local((corner & 1) ? hi.x : lo.x, (corner & 2) ? hi.y : lo.y, (corner & 4) ? hi.z : lo.z);
			const Vector3 world = instance_transform * local;
			min_x = std::min(min_x, world.x); max_x = std::max(max_x, world.x);
			min_z = std::min(min_z, world.z); max_z = std::max(max_z, world.z);
			top_y = std::max(top_y, world.y);
		}
		heights.addSurface(min_x, min_z, max_x, max_z, top_y);
	}

	// Overlay heights above the visual ground, so markers never z-fight the floor.
	constexpr float cell_marker_lift = 0.03f;
	constexpr float route_lift = 0.15f;
	constexpr float selection_lift = 0.06f;
	constexpr float min_building_pick_height = 0.4f;

	// Rotates an XZ offset by yaw with the world_transform convention (+90 deg maps +X to +Z).
	Vector3 rotateXZ(const Vector3& offset, float yaw)
	{
		const float c = std::cos(yaw);
		const float s = std::sin(yaw);
		return Vector3(offset.x * c - offset.z * s, offset.y, offset.x * s + offset.z * c);
	}
}

// ---------------------------------------------------------------------------- EntityMesh

EntityMesh::EntityMesh(Mesh* mesh, const Material& material, Shader* instanced_shader,
	const Matrix44& asset_transform, const std::string& asset_id)
	: mesh(mesh)
	, material(material)
	, instanced_shader(instanced_shader)
	, asset_transform(asset_transform)
	, asset_id(asset_id)
{
}

bool EntityMesh::isOutsideFrustum(Camera* camera)
{
	if (!mesh || !camera || instance_models.empty())
		return false;
	if (bounds_dirty)
	{
		for (std::size_t i = 0; i < instance_models.size(); ++i)
		{
			Vector3 lo, hi;
			world_transform::transformBounds(instance_models[i], mesh->aabb_min, mesh->aabb_max, lo, hi);
			if (i == 0)
			{
				bounds_min = lo;
				bounds_max = hi;
				continue;
			}
			bounds_min.set(std::min(bounds_min.x, lo.x), std::min(bounds_min.y, lo.y), std::min(bounds_min.z, lo.z));
			bounds_max.set(std::max(bounds_max.x, hi.x), std::max(bounds_max.y, hi.y), std::max(bounds_max.z, hi.z));
		}
		bounds_dirty = false;
	}
	const Vector3 center = (bounds_min + bounds_max) * 0.5f;
	const Vector3 half = (bounds_max - bounds_min) * 0.5f;
	return camera->testBoxInFrustum(center, half) == CLIP_OUTSIDE;
}

void EntityMesh::refreshEntityModel()
{
	bounds_dirty = true;
	// A single instance is drawn through Entity::model so parenting keeps working.
	if (instance_models.size() == 1)
		model = instance_models.front();
	else
		model.setIdentity();
}

void EntityMesh::setInstances(const std::vector<Matrix44>& instance_transforms)
{
	instance_models.clear();
	instance_models.reserve(instance_transforms.size());
	for (const Matrix44& instance_transform : instance_transforms)
		instance_models.push_back(world_transform::composeAssetThenInstance(asset_transform, instance_transform));
	refreshEntityModel();
}

std::size_t EntityMesh::addInstance(const Matrix44& instance_transform)
{
	instance_models.push_back(world_transform::composeAssetThenInstance(asset_transform, instance_transform));
	refreshEntityModel();
	return instance_models.size() - 1;
}

void EntityMesh::setInstance(std::size_t index, const Matrix44& instance_transform)
{
	if (index >= instance_models.size())
		return;
	instance_models[index] = world_transform::composeAssetThenInstance(asset_transform, instance_transform);
	bounds_dirty = true;
	if (instance_models.size() == 1)
		model = instance_models.front();
}

void EntityMesh::removeInstance(std::size_t index)
{
	if (index >= instance_models.size())
		return;
	instance_models[index] = instance_models.back();
	instance_models.pop_back();
	refreshEntityModel();
}

void EntityMesh::clearInstances()
{
	instance_models.clear();
	refreshEntityModel();
}

void EntityMesh::render(Camera* camera)
{
	if (mesh && camera && !instance_models.empty())
	{
		const bool instanced = isInstanced();
		Shader* active_shader = instanced ? instanced_shader : material.shader;
		if (active_shader && active_shader->compiled)
		{
			active_shader->enable();
			active_shader->setUniform("u_viewprojection", camera->viewprojection_matrix);
			active_shader->setUniform("u_color", material.color);

			if (instanced)
			{
				mesh->renderInstanced(GL_TRIANGLES, instance_models.data(), static_cast<int>(instance_models.size()));
			}
			else
			{
				active_shader->setUniform("u_model", getGlobalMatrix());
				mesh->render(GL_TRIANGLES);
			}
			active_shader->disable();
		}
	}
	Entity::render(camera);
}

// ---------------------------------------------------------------------------- ColonyWorld

ColonyWorld::ColonyWorld(const AssetCatalog& assets, const GameDefinitions& definitions)
	: assets(&assets)
	, definitions(&definitions)
{
}

ColonyWorld::~ColonyWorld() = default;

std::unique_ptr<EntityMesh> ColonyWorld::makeView(const AssetDefinition& asset, const SemanticMaterial& material) const
{
	Material render_material;
	render_material.shader = assets->getStandardShader();
	render_material.color = material.tint;
	auto view = std::make_unique<EntityMesh>(asset.mesh, render_material, assets->getInstancedShader(),
		makeAssetTransform(asset), asset.id);
	view->name = asset.id;
	return view;
}

bool ColonyWorld::buildStaticViews(const SceneLoadResult& scene, DataLoadError& error)
{
	if (!scene)
	{
		error = *scene.error;
		return false;
	}

	struct InstanceGroup
	{
		const AssetDefinition* asset = nullptr;
		const SemanticMaterial* material = nullptr;
		std::vector<Matrix44> transforms;
		std::vector<std::size_t> deposit_rocks;   // indices into pending_rocks
	};
	std::vector<DepositRock> pending_rocks;
	std::map<std::pair<std::string, std::string>, InstanceGroup> groups;
	SurfaceHeightMap pending_heights;

	for (const StaticSceneInstance& instance : scene.instances)
	{
		const AssetDefinition* asset = assets->findAsset(instance.asset_id);
		const SemanticMaterial* material = assets->findMaterial(instance.material_id);
		if (!asset || !material)
		{
			error = DataLoadError{ "data/arkfall/scene.json", "/instances/" + instance.id,
				"scene instance references an undefined asset or material" };
			return false;
		}

		const Matrix44 transform = makeSceneTransform(instance);
		if (asset->walkable_surface)
			registerWalkableSurface(pending_heights, *asset, transform);

		if (!asset->mesh)
		{
			if (asset->load_failure_is_fatal)
			{
				error = DataLoadError{ asset->model_path, "/instances/" + instance.id,
					"required scene asset was not loaded" };
				return false;
			}
			continue;
		}

		InstanceGroup& group = groups[{ instance.asset_id, instance.material_id }];
		group.asset = asset;
		group.material = material;
		// Deposit rocks (assets "*_deposit") can be hidden later, by a mine built on them.
		const std::string suffix = "_deposit";
		if (instance.asset_id.size() > suffix.size() &&
			instance.asset_id.compare(instance.asset_id.size() - suffix.size(), suffix.size(), suffix) == 0)
		{
			DepositRock rock;
			rock.index = group.transforms.size();
			rock.transform = transform;
			rock.x = instance.position.x;
			rock.z = instance.position.z;
			group.deposit_rocks.push_back(pending_rocks.size());
			pending_rocks.push_back(rock);
		}
		group.transforms.push_back(transform);
	}

	std::vector<std::unique_ptr<EntityMesh>> pending_views;
	std::size_t pending_instance_count = 0;
	for (const auto& [key, group] : groups)
	{
		(void)key;
		if (!group.asset || !group.material || !group.asset->mesh)
			continue;
		std::unique_ptr<EntityMesh> view = makeView(*group.asset, *group.material);
		view->setInstances(group.transforms);
		for (std::size_t rock : group.deposit_rocks)
			pending_rocks[rock].view = view.get();
		pending_instance_count += group.transforms.size();
		pending_views.push_back(std::move(view));
	}

	static_views.swap(pending_views);
	deposit_rocks.swap(pending_rocks);
	instance_count = pending_instance_count;
	surface_heights = pending_heights;
	static_surface_heights = pending_heights;
	return true;
}

// ---------------------------------------------------------------------------- simulation views

void ColonyWorld::syncVisuals(const ColonySimulation& simulation, float alpha, float animation_dt)
{
	alpha = std::clamp(alpha, 0.0f, 1.0f);
	syncBuildings(simulation);
	syncDepositRocks(simulation);
	if (corridor_revision != simulation.getGrid().getRevision())
		syncCorridorPieces(simulation);
	syncColonists(simulation, alpha, std::max(animation_dt, 0.0f));
	const NavigationGrid& grid = simulation.getGrid();
	if (overlay_revision != grid.getRevision())
		rebuildNavigationOverlay(grid);
	updateRouteOverlay(simulation, alpha);
	updateSelectionOverlay();
	updateBuildingSelectionOverlay(simulation);
	updateBlueprintOverlay(simulation);
	updateGhostOverlay(simulation);
}

void ColonyWorld::destroyColonistView(const ColonistView& view)
{
	destroyDynamicView(view.view);
	for (DynamicViewId limb : view.limbs)
		destroyDynamicView(limb);
}

void ColonyWorld::syncColonists(const ColonySimulation& simulation, float alpha, float animation_dt)
{
	// Remove views of colonists that no longer exist (later: dead colonists, restart).
	for (auto it = colonist_views.begin(); it != colonist_views.end();)
	{
		const ColonistRecord* colonist = simulation.findColonist(it->first);
		// P05B: a colonist inside a dome is hidden (no view, not pickable).
		if (!colonist || colonist->state == ColonistState::Dead ||
			colonist->current_dome != INVALID_BUILDING)
		{
			destroyColonistView(it->second);
			it = colonist_views.erase(it);
		}
		else
			++it;
	}

	const NavigationGrid& grid = simulation.getGrid();
	const float cell = grid.getCellSize();
	for (const ColonistRecord& colonist : simulation.getColonists())
	{
		if (colonist.state == ColonistState::Dead || colonist.current_dome != INVALID_BUILDING)
			continue;
		auto it = colonist_views.find(colonist.id);
		if (it == colonist_views.end())
		{
			// New colonist: create its view.
			const ColonistRoleDefinition* role = definitions->colonists.findRole(colonist.job);
			if (!role)
				throw std::runtime_error("colonist " + std::to_string(colonist.id) + " has no role visual");
			DataLoadError error;
			ColonistView created;
			created.picking_asset = assets->findAsset(role->asset_id);
			created.display_yaw = colonist.yaw;
			// Animated roles are drawn in pieces (theory 18, submesh animation); otherwise
			// the whole suit is one static view.
			created.view = createDynamicView(role->parts ? role->parts->body : role->asset_id, role->material_id, error);
			if (created.view == invalid_dynamic_view)
				throw std::runtime_error(error.describe());
			if (role->parts)
				for (const std::string* limb : { &role->parts->leg_left, &role->parts->leg_right,
						&role->parts->arm_left, &role->parts->arm_right })
				{
					const DynamicViewId id = createDynamicView(*limb, role->material_id, error);
					if (id == invalid_dynamic_view)
					{
						destroyColonistView(created);
						throw std::runtime_error(error.describe());
					}
					created.limbs.push_back(id);
				}
			it = colonist_views.emplace(colonist.id, std::move(created)).first;
		}
		ColonistView& view = it->second;
		Vector3 position(lerp(colonist.previous_position.x, colonist.position.x, alpha), 0.0f,
			lerp(colonist.previous_position.z, colonist.position.z, alpha));
		// Passage axis (C5.2): blend the offsets of the cell the colonist left and the one it
		// walks to, so it moves along the middle of corridors and through the door frame.
		const Cell from = colonist.last_cell;
		const Cell to = colonist.route.finished() ? from : colonist.route.cells[colonist.route.next_index];
		const auto offset_from = base_layout::offsetAt(passage_offsets, from);
		const auto offset_to = base_layout::offsetAt(passage_offsets, to);
		float t = 0.0f;
		if (!(to == from))
		{
			const Vector3 start = grid.cellCenter(from);
			t = std::clamp(std::sqrt((position.x - start.x) * (position.x - start.x) +
				(position.z - start.z) * (position.z - start.z)) / cell, 0.0f, 1.0f);
		}
		position.x += lerp(offset_from.first, offset_to.first, t) * cell;
		position.z += lerp(offset_from.second, offset_to.second, t) * cell;
		float target_yaw = lerpAngleRad(colonist.previous_yaw, colonist.yaw, alpha);

		// An Engineer at a construction cell builds (the same rule as countPresentBuilders):
		// it turns to the blueprint and hammers.
		bool building = false;
		if (colonist.state == ColonistState::Working && colonist.reservation.construction &&
			colonist.route.finished())
			if (const BuildingRecord* site = simulation.findBuilding(colonist.reservation.building))
				if (!site->footprint_cells.empty())
				{
					Vector3 centre(0.0f, 0.0f, 0.0f);
					for (Cell c : site->footprint_cells)
						centre = centre + grid.cellCenter(c);
					centre = centre * (1.0f / static_cast<float>(site->footprint_cells.size()));
					const float dx = centre.x - position.x;
					const float dz = centre.z - position.z;
					if (dx * dx + dz * dz > 1e-4f)
						target_yaw = world_transform::yawFromDirection(dx, dz);
					building = true;
				}

		const float walked = view.has_last_position
			? std::sqrt((position.x - view.last_position.x) * (position.x - view.last_position.x) +
				(position.z - view.last_position.z) * (position.z - view.last_position.z))
			: 0.0f;
		// Walking = moving faster than a shuffle; while paused (dt = 0) the weights hold.
		const bool walking = !building && animation_dt > 0.0f && walked > 0.3f * animation_dt &&
			walked < 5.0f; // a jump (restart, teleport) is not a step
		view.last_position = position;
		view.has_last_position = true;
		colonist_animation::advance(view.animation, animation_dt, walking ? walked : 0.0f, walking, building);
		// Smoothed facing: turning to the blueprint (or back to the path) takes a moment.
		view.display_yaw = lerpAngleRad(view.display_yaw, target_yaw, 1.0f - std::exp(-12.0f * animation_dt));
		if (animation_dt <= 0.0f && !building)
			view.display_yaw = target_yaw; // paused or the first frame: follow the simulation

		if (view.limbs.empty())
		{
			setDynamicViewPose(view.view, position, view.display_yaw);
			continue;
		}
		using namespace colonist_animation;
		const Pose pose = evaluate(view.animation);
		setDynamicViewLocalPose(view.view, bodyMatrix(pose), position, view.display_yaw);
		setDynamicViewLocalPose(view.limbs[0], legMatrix(pose, Side::Left), position, view.display_yaw);
		setDynamicViewLocalPose(view.limbs[1], legMatrix(pose, Side::Right), position, view.display_yaw);
		setDynamicViewLocalPose(view.limbs[2], armMatrix(pose, Side::Left), position, view.display_yaw);
		setDynamicViewLocalPose(view.limbs[3], armMatrix(pose, Side::Right), position, view.display_yaw);
	}
}

void ColonyWorld::syncDepositRocks(const ColonySimulation& simulation)
{
	// Cells of the deposits that a completed mine stands on (a mine blueprint keeps the rock).
	std::vector<Cell> covered;
	const std::vector<DepositDefinition>& deposits = simulation.getScenario().deposits;
	for (const BuildingRecord& building : simulation.getBuildings())
		if (building.isComplete() && building.deposit_index && *building.deposit_index < deposits.size())
			for (Cell cell : deposits[*building.deposit_index].cells())
				covered.push_back(cell);

	// Picking boxes: the 4 x 4 cells up to the rock height; a covered deposit is picked
	// through its mine instead.
	const NavigationGrid& grid = simulation.getGrid();
	const float cell_size = grid.getCellSize();
	constexpr float rock_height = 2.2f;
	deposit_boxes.assign(deposits.size(), DepositBox{});
	for (std::size_t i = 0; i < deposits.size(); ++i)
	{
		const Cell anchor = deposits[i].cell;
		const float size = static_cast<float>(DepositDefinition::deposit_size) * cell_size;
		const float x0 = grid.getOriginX() + static_cast<float>(anchor.x) * cell_size;
		const float z0 = grid.getOriginZ() + static_cast<float>(anchor.z) * cell_size;
		deposit_boxes[i].box_min = Vector3(x0, 0.0f, z0);
		deposit_boxes[i].box_max = Vector3(x0 + size, rock_height, z0 + size);
		deposit_boxes[i].pickable = std::find(covered.begin(), covered.end(), anchor) == covered.end();
	}
	for (DepositRock& rock : deposit_rocks)
	{
		Cell cell;
		const bool hide = rock.view && grid.worldToCell(rock.x, rock.z, cell) &&
			std::find(covered.begin(), covered.end(), cell) != covered.end();
		if (!rock.view || hide == rock.hidden)
			continue;
		Matrix44 collapsed;
		collapsed.setScale(0.0f, 0.0f, 0.0f);
		rock.view->setInstance(rock.index, hide ? collapsed : rock.transform);
		rock.hidden = hide;
	}
}

void ColonyWorld::syncBuildings(const ColonySimulation& simulation)
{
	// Remove views of buildings that no longer exist (restart; demolition is not in the MVP)
	// and of blueprints that just completed (P07: they get their models below).
	for (auto it = building_views.begin(); it != building_views.end();)
	{
		const BuildingRecord* record = simulation.findBuilding(it->first);
		if (!record || record->isComplete() != it->second.complete)
		{
			for (DynamicViewId view : it->second.views)
				destroyDynamicView(view);
			it = building_views.erase(it);
		}
		else
			++it;
	}

	const NavigationGrid& grid = simulation.getGrid();
	const float cell = grid.getCellSize();
	for (const BuildingRecord& building : simulation.getBuildings())
	{
		if (building_views.count(building.id))
			continue; // buildings never move: posed once (again when a blueprint completes)
		const BuildingDefinition* def = simulation.findDefinition(building.type);
		if (!def || building.footprint_cells.empty())
			continue;

		// Placement frame: footprint centre and quarter-turn yaw (the Exit Door is a 2 x 3
		// airlock like any other footprint since P05B).
		const float base_yaw = static_cast<float>(building.quarter_turns) * 0.5f * PI;
		int cx0 = building.footprint_cells.front().x, cx1 = cx0, cz0 = building.footprint_cells.front().z, cz1 = cz0;
		for (Cell c : building.footprint_cells)
		{
			cx0 = std::min(cx0, c.x); cx1 = std::max(cx1, c.x);
			cz0 = std::min(cz0, c.z); cz1 = std::max(cz1, c.z);
		}
		const float min_x = grid.getOriginX() + static_cast<float>(cx0) * cell;
		const float max_x = grid.getOriginX() + static_cast<float>(cx1 + 1) * cell;
		const float min_z = grid.getOriginZ() + static_cast<float>(cz0) * cell;
		const float max_z = grid.getOriginZ() + static_cast<float>(cz1 + 1) * cell;
		const Vector3 centre((min_x + max_x) * 0.5f, 0.0f, (min_z + max_z) * 0.5f);

		BuildingView view;
		view.complete = building.isComplete();
		float top = min_building_pick_height;
		// A blueprint is drawn by updateBlueprintOverlay; it is pickable as a low box.
		for (const BuildingVisualDefinition& visual : building.isComplete() ? def->visuals : std::vector<BuildingVisualDefinition>())
		{
			DataLoadError error;
			const DynamicViewId id = createDynamicView(visual.asset_id, visual.material_id, error);
			if (id == invalid_dynamic_view)
				throw std::runtime_error(error.describe());
			const AssetDefinition* asset = assets->findAsset(visual.asset_id);
			const Vector3 position = centre + rotateXZ(visual.offset, base_yaw);
			setDynamicViewPose(id, position, base_yaw + visual.yaw_degrees * DEG2RAD, visual.scale, false);
			if (asset)
				top = std::max(top, asset->picking_bounds_max.y * visual.scale + visual.offset.y);
			view.views.push_back(id);
		}
		// Corridors and airlocks have a floor once built: colonists walking there stand on it.
		if (def->hasWalkableFootprint() && building.isComplete())
			surface_heights.addSurface(min_x, min_z, max_x, max_z, baseFloorHeight());
		view.box_min = Vector3(min_x, 0.0f, min_z);
		view.box_max = Vector3(max_x, top, max_z);
		building_views.emplace(building.id, std::move(view));
	}
}

float ColonyWorld::baseFloorHeight() const
{
	// Top of the team-authored corridor floor (0.1 m, plan C5.2); the airlock matches it.
	const AssetDefinition* floor = assets->findAsset("corridor_floor");
	return floor ? floor->picking_bounds_max.y : 0.1f; // picking bounds are already scaled
}

void ColonyWorld::syncCorridorPieces(const ColonySimulation& simulation)
{
	const NavigationGrid& grid = simulation.getGrid();
	corridor_revision = grid.getRevision();
	for (DynamicViewId piece : corridor_piece_views)
		destroyDynamicView(piece);
	corridor_piece_views.clear();
	passage_offsets.clear();

	base_layout::CellSet corridor, inside;
	base_layout::EdgeSet open_edges;
	for (int z = 0; z < grid.getHeight(); ++z)
		for (int x = 0; x < grid.getWidth(); ++x)
			if (grid.getZone(Cell{ x, z }) == Zone::Inside)
				inside.insert({ x, z });
	for (const BuildingRecord& building : simulation.getBuildings())
	{
		const BuildingDefinition* def = simulation.findDefinition(building.type);
		if (!def || !building.isComplete())
			continue;
		if (def->placement == PlacementKind::Corridor)
			for (Cell c : building.footprint_cells)
				corridor.insert(base_layout::key(c));
		else if (def->placement == PlacementKind::Airlock)
			base_layout::addAirlockOffsets(building.footprint_cells, building.quarter_turns, passage_offsets);
		else if (def->isDome())
		{
			// Walkable domes are inside cells, but for the corridor view they are a wall
			// (the dome shell) except at their entrances.
			for (Cell c : building.footprint_cells)
				inside.erase(base_layout::key(c));
			// A dome entrance leaves the corridor open towards the dome.
			for (Cell access : building.access_cells)
				for (Cell c : building.footprint_cells)
					if (std::abs(c.x - access.x) + std::abs(c.z - access.z) == 1)
						open_edges.insert({ base_layout::key(access), base_layout::key(c) });
		}
	}

	const std::vector<base_layout::Piece> pieces = base_layout::corridorPieces(corridor, inside, open_edges);
	base_layout::addCorridorOffsets(pieces, passage_offsets);
	const float cell = grid.getCellSize();
	for (const base_layout::Piece& piece : pieces)
	{
		const char* asset_id = piece.kind == base_layout::PieceKind::Wall ? base_layout::wall_asset_id
			: piece.kind == base_layout::PieceKind::Arch ? base_layout::arch_asset_id : base_layout::junction_asset_id;
		DataLoadError error;
		const DynamicViewId id = createDynamicView(asset_id, base_layout::piece_material_id, error);
		if (id == invalid_dynamic_view)
			throw std::runtime_error(error.describe());
		const Vector3 position(grid.getOriginX() + piece.x * cell, 0.0f, grid.getOriginZ() + piece.z * cell);
		setDynamicViewPose(id, position, piece.yaw_degrees * DEG2RAD, 1.0f, false);
		corridor_piece_views.push_back(id);
	}
}

void ColonyWorld::updateBuildingSelectionOverlay(const ColonySimulation& simulation)
{
	std::vector<Vector3> outline;
	std::vector<Vector3> access;
	const BuildingRecord* building = simulation.findBuilding(selected_building);
	const auto view = building_views.find(selected_building);
	if (building && view != building_views.end())
	{
		const NavigationGrid& grid = simulation.getGrid();
		const Vector3& lo = view->second.box_min;
		const Vector3& hi = view->second.box_max;
		const float y = getVisualGroundHeight((lo.x + hi.x) * 0.5f, (lo.z + hi.z) * 0.5f) + selection_lift;
		const Vector3 a(lo.x, y, lo.z), b(hi.x, y, lo.z), c(hi.x, y, hi.z), d(lo.x, y, hi.z);
		outline.insert(outline.end(), { a, b, b, c, c, d, d, a });
		for (Cell cell : building->access_cells)
			addCellQuad(access, grid, cell, grid.getCellSize() * 0.2f, cell_marker_lift);
	}
	else if (selected_deposit >= 0 && static_cast<std::size_t>(selected_deposit) < deposit_boxes.size())
	{
		// A selected deposit: outline its 4 x 4 cells on the ground.
		const Vector3& lo = deposit_boxes[static_cast<std::size_t>(selected_deposit)].box_min;
		const Vector3& hi = deposit_boxes[static_cast<std::size_t>(selected_deposit)].box_max;
		const float y = getVisualGroundHeight((lo.x + hi.x) * 0.5f, (lo.z + hi.z) * 0.5f) + selection_lift;
		const Vector3 a(lo.x, y, lo.z), b(hi.x, y, lo.z), c(hi.x, y, hi.z), d(lo.x, y, hi.z);
		outline.insert(outline.end(), { a, b, b, c, c, d, d, a });
	}
	setOverlayLayer("building_selection", "ui_selection", OverlayPrimitive::Lines, outline, false);
	setOverlayLayer("building_access", "ui_access", OverlayPrimitive::Triangles, access, false);
}

void ColonyWorld::clearSimulationViews()
{
	for (const auto& [id, view] : colonist_views)
	{
		(void)id;
		destroyColonistView(view);
	}
	colonist_views.clear();
	for (const auto& [id, view] : building_views)
	{
		(void)id;
		for (DynamicViewId dynamic : view.views)
			destroyDynamicView(dynamic);
	}
	building_views.clear();
	for (DynamicViewId piece : corridor_piece_views)
		destroyDynamicView(piece);
	corridor_piece_views.clear();
	corridor_revision = std::numeric_limits<std::uint64_t>::max();
	passage_offsets.clear();
	surface_heights = static_surface_heights;
	selected_building = INVALID_BUILDING;
	overlay_revision = std::numeric_limits<std::uint64_t>::max();
	selected_colonist = INVALID_COLONIST;
	ghost = PlacementPreview();
	clearOverlayLayers();
	destroyRocketViews();
}

void ColonyWorld::addCellQuad(std::vector<Vector3>& out, const NavigationGrid& grid, Cell cell, float inset, float lift) const
{
	const Vector3 c = grid.cellCenter(cell);
	const float half = grid.getCellSize() * 0.5f - inset;
	const float y = getVisualGroundHeight(c.x, c.z) + lift;
	const Vector3 a(c.x - half, y, c.z - half), b(c.x + half, y, c.z - half);
	const Vector3 d(c.x - half, y, c.z + half), e(c.x + half, y, c.z + half);
	out.insert(out.end(), { a, b, e, a, e, d });
}

void ColonyWorld::rebuildNavigationOverlay(const NavigationGrid& grid)
{
	overlay_revision = grid.getRevision();
	const float inset = grid.getCellSize() * 0.05f;

	std::vector<Vector3> blocked;
	for (int z = 0; z < grid.getHeight(); ++z)
		for (int x = 0; x < grid.getWidth(); ++x)
			if (grid.isBlocked(Cell{ x, z }))
				addCellQuad(blocked, grid, Cell{ x, z }, inset, cell_marker_lift);
	setOverlayLayer("debug_blocked", "debug_blocked", OverlayPrimitive::Triangles, blocked, true);

	std::vector<Vector3> open_doors, closed_doors;
	for (std::size_t door = 0; door < grid.getDoorCount(); ++door)
		for (const DoorPortal& portal : grid.getDoorPortals(door))
		{
			std::vector<Vector3>& out = grid.isDoorOpen(door) ? open_doors : closed_doors;
			addCellQuad(out, grid, portal.outside, inset, cell_marker_lift);
			addCellQuad(out, grid, portal.inside, inset, cell_marker_lift);
		}
	setOverlayLayer("debug_door_open", "debug_door_open", OverlayPrimitive::Triangles, open_doors, true);
	setOverlayLayer("debug_door_closed", "debug_door_closed", OverlayPrimitive::Triangles, closed_doors, true);
}

void ColonyWorld::updateRouteOverlay(const ColonySimulation& simulation, float alpha)
{
	const NavigationGrid& grid = simulation.getGrid();
	std::vector<Vector3> lines;
	for (const ColonistRecord& colonist : simulation.getColonists())
	{
		if (colonist.route.finished() || colonist.state == ColonistState::Dead)
			continue;
		Vector3 from(lerp(colonist.previous_position.x, colonist.position.x, alpha), 0.0f,
			lerp(colonist.previous_position.z, colonist.position.z, alpha));
		from.y = getVisualGroundHeight(from.x, from.z) + route_lift;
		for (std::size_t i = colonist.route.next_index; i < colonist.route.cells.size(); ++i)
		{
			Vector3 to = grid.cellCenter(colonist.route.cells[i]);
			to.y = getVisualGroundHeight(to.x, to.z) + route_lift;
			lines.push_back(from);
			lines.push_back(to);
			from = to;
		}
	}
	setOverlayLayer("debug_route", "debug_path", OverlayPrimitive::Lines, lines, true);
}

void ColonyWorld::updateSelectionOverlay()
{
	std::vector<Vector3> ring;
	const auto it = colonist_views.find(selected_colonist);
	if (it != colonist_views.end())
	{
		const auto record = dynamic_records.find(it->second.view);
		if (record != dynamic_records.end())
		{
			const Vector3 center = record->second.visual_position;
			const int segments = 24;
			for (const float radius : { 0.62f, 0.7f })
				for (int i = 0; i < segments; ++i)
				{
					const float a0 = 2.0f * PI * static_cast<float>(i) / segments;
					const float a1 = 2.0f * PI * static_cast<float>(i + 1) / segments;
					ring.push_back(Vector3(center.x + radius * std::cos(a0), center.y + selection_lift, center.z + radius * std::sin(a0)));
					ring.push_back(Vector3(center.x + radius * std::cos(a1), center.y + selection_lift, center.z + radius * std::sin(a1)));
				}
		}
	}
	setOverlayLayer("selection", "ui_selection", OverlayPrimitive::Lines, ring, false);
}

void ColonyWorld::updateBlueprintOverlay(const ColonySimulation& simulation)
{
	// Blueprints: a translucent footprint and a progress bar along its first row.
	const NavigationGrid& grid = simulation.getGrid();
	std::vector<Vector3> cells;
	std::vector<Vector3> progress;
	for (const BuildingRecord& building : simulation.getBuildings())
	{
		if (building.isComplete() || building.footprint_cells.empty())
			continue;
		for (Cell cell : building.footprint_cells)
			addCellQuad(cells, grid, cell, grid.getCellSize() * 0.06f, cell_marker_lift);
		const BuildingDefinition* def = simulation.findDefinition(building.type);
		const float total = def ? def->construction_seconds : 0.0f;
		const float fraction = total > 0.0f ? std::clamp(building.construction_progress / total, 0.0f, 1.0f) : 0.0f;
		if (fraction <= 0.0f)
			continue;
		const auto view = building_views.find(building.id);
		if (view == building_views.end())
			continue;
		const Vector3& lo = view->second.box_min;
		const Vector3& hi = view->second.box_max;
		const float y = getVisualGroundHeight(lo.x, lo.z) + cell_marker_lift + 0.02f;
		const float x1 = lo.x + (hi.x - lo.x) * fraction;
		const float z0 = lo.z + 0.08f, z1 = lo.z + 0.28f;
		progress.insert(progress.end(), { Vector3(lo.x, y, z0), Vector3(x1, y, z0), Vector3(x1, y, z1),
			Vector3(lo.x, y, z0), Vector3(x1, y, z1), Vector3(lo.x, y, z1) });
	}
	setOverlayLayer("blueprints", "ui_blueprint", OverlayPrimitive::Triangles, cells, false);
	setOverlayLayer("blueprint_progress", "ui_progress", OverlayPrimitive::Triangles, progress, false);
}

void ColonyWorld::updateGhostOverlay(const ColonySimulation& simulation)
{
	const NavigationGrid& grid = simulation.getGrid();
	std::vector<Vector3> valid;
	std::vector<Vector3> invalid;
	std::vector<Vector3> access;
	std::vector<Vector3> lines;
	if (ghost.visible)
	{
		const float inset = grid.getCellSize() * 0.04f;
		for (Cell cell : ghost.valid_cells)
			if (grid.inBounds(cell))
				addCellQuad(valid, grid, cell, inset, cell_marker_lift + 0.01f);
		for (Cell cell : ghost.invalid_cells)
			if (grid.inBounds(cell))
				addCellQuad(invalid, grid, cell, inset, cell_marker_lift + 0.01f);
		for (Cell cell : ghost.access_cells)
			if (grid.inBounds(cell))
				addCellQuad(access, grid, cell, grid.getCellSize() * 0.25f, cell_marker_lift + 0.015f);
		if (ghost.show_arrow && grid.inBounds(ghost.arrow_cell))
		{
			// Facing arrow for the current quarter turn (world_transform yaw convention).
			const Vector3 c = grid.cellCenter(ghost.arrow_cell);
			const float y = getVisualGroundHeight(c.x, c.z) + route_lift;
			const Vector3 facing = world_transform::directionFromYaw(ghost.quarter_turns * 0.5f * PI);
			const Vector3 side(facing.z, 0.0f, -facing.x);
			const Vector3 tip(c.x + facing.x * 0.45f, y, c.z + facing.z * 0.45f);
			const Vector3 base(c.x - facing.x * 0.3f, y, c.z - facing.z * 0.3f);
			lines.insert(lines.end(), { base, tip,
				tip, Vector3(tip.x - facing.x * 0.2f + side.x * 0.15f, y, tip.z - facing.z * 0.2f + side.z * 0.15f),
				tip, Vector3(tip.x - facing.x * 0.2f - side.x * 0.15f, y, tip.z - facing.z * 0.2f - side.z * 0.15f) });
		}
		if (!ghost.new_corridor_cells.empty())
		{
			// Arches and junction caps the strip would add (C5.2): the pieces of the layout
			// with the new cells that the current layout does not have.
			base_layout::CellSet corridor, inside;
			for (int z = 0; z < grid.getHeight(); ++z)
				for (int x = 0; x < grid.getWidth(); ++x)
					if (grid.getZone(Cell{ x, z }) == Zone::Inside)
						inside.insert({ x, z });
			for (const BuildingRecord& building : simulation.getBuildings())
			{
				const BuildingDefinition* def = simulation.findDefinition(building.type);
				if (!def)
					continue;
				if (def->placement == PlacementKind::Corridor)
					for (Cell c : building.footprint_cells)
					{
						corridor.insert(base_layout::key(c));
						inside.insert(base_layout::key(c));
					}
				else if (def->placement == PlacementKind::Airlock)
					for (Cell c : building.inside_cells)
						inside.insert(base_layout::key(c));
				else if (def->isDome())
					for (Cell c : building.footprint_cells)
						inside.erase(base_layout::key(c));
			}
			auto roofPieces = [](const base_layout::CellSet& corridor_cells, const base_layout::CellSet& inside_cells) {
				std::vector<base_layout::Piece> pieces = base_layout::archPieces(corridor_cells, inside_cells);
				const std::vector<base_layout::Piece> caps = base_layout::junctionPieces(corridor_cells, inside_cells);
				pieces.insert(pieces.end(), caps.begin(), caps.end());
				return pieces;
			};
			const std::vector<base_layout::Piece> before = roofPieces(corridor, inside);
			for (Cell c : ghost.new_corridor_cells)
			{
				corridor.insert(base_layout::key(c));
				inside.insert(base_layout::key(c));
			}
			const float cell = grid.getCellSize();
			for (const base_layout::Piece& piece : roofPieces(corridor, inside))
			{
				const bool existed = std::any_of(before.begin(), before.end(), [&piece](const base_layout::Piece& old) {
					return old.kind == piece.kind && std::fabs(old.x - piece.x) < 1e-4f && std::fabs(old.z - piece.z) < 1e-4f &&
						std::fabs(old.yaw_degrees - piece.yaw_degrees) < 1e-4f;
				});
				if (existed)
					continue;
				const Vector3 centre(grid.getOriginX() + piece.x * cell, 0.0f, grid.getOriginZ() + piece.z * cell);
				const float yaw = piece.yaw_degrees * DEG2RAD;
				auto arc = [&](const Vector3& from, const Vector3& to, float top) {
					// A rounded rib from rail height (2.3 m) up to `top` and down again.
					const int segments = 8;
					Vector3 previous;
					for (int i = 0; i <= segments; ++i)
					{
						const float t = static_cast<float>(i) / segments;
						const float u = 2.0f * t - 1.0f;
						Vector3 point = centre + rotateXZ(from * (1.0f - t) + to * t, yaw) * cell;
						point.y = 2.3f + (top - 2.3f) * (1.0f - u * u);
						if (i > 0)
						{
							lines.push_back(previous);
							lines.push_back(point);
						}
						previous = point;
					}
				};
				if (piece.kind == base_layout::PieceKind::Arch)
					arc(Vector3(-1.0f, 0.0f, 0.0f), Vector3(1.0f, 0.0f, 0.0f), 2.92f);
				else
				{
					arc(Vector3(-1.0f, 0.0f, -1.0f), Vector3(1.0f, 0.0f, 1.0f), 3.02f);
					arc(Vector3(-1.0f, 0.0f, 1.0f), Vector3(1.0f, 0.0f, -1.0f), 3.02f);
				}
			}
		}
	}
	setOverlayLayer("ghost_valid", "ui_ghost_valid", OverlayPrimitive::Triangles, valid, false);
	setOverlayLayer("ghost_invalid", "ui_ghost_invalid", OverlayPrimitive::Triangles, invalid, false);
	setOverlayLayer("ghost_access", "ui_access", OverlayPrimitive::Triangles, access, false);
	setOverlayLayer("ghost_arrow", "ui_selection", OverlayPrimitive::Lines, lines, false);
}

// ---------------------------------------------------------------------------- picking

bool ColonyWorld::pickColonist(const picking::Ray& ray, ColonistId& out_id, float& out_distance) const
{
	bool found = false;
	float best = std::numeric_limits<float>::max();
	ColonistId best_id = INVALID_COLONIST;
	for (const auto& [id, view] : colonist_views) // std::map: ascending ids, so ties keep the lowest
	{
		const auto record = dynamic_records.find(view.view);
		if (record == dynamic_records.end() || !record->second.group || !record->second.group->asset)
			continue;
		// Animated colonists pick with the whole suit's box, not the body piece's.
		const AssetDefinition& asset = view.picking_asset ? *view.picking_asset : *record->second.group->asset;
		float t = 0.0f;
		if (picking::intersectPlacedBox(ray, asset.picking_bounds_min, asset.picking_bounds_max,
				record->second.visual_position, record->second.visual_yaw, t) && t < best)
		{
			best = t;
			best_id = id;
			found = true;
		}
	}
	if (found)
	{
		out_id = best_id;
		out_distance = best;
	}
	return found;
}

bool ColonyWorld::pickBuilding(const picking::Ray& ray, BuildingId& out_id, float& out_distance) const
{
	bool found = false;
	float best = std::numeric_limits<float>::max();
	BuildingId best_id = INVALID_BUILDING;
	for (const auto& [id, view] : building_views) // ascending ids: ties keep the lowest
	{
		float t = 0.0f;
		if (picking::intersectAabb(ray, view.box_min, view.box_max, t) && t < best)
		{
			best = t;
			best_id = id;
			found = true;
		}
	}
	if (found)
	{
		out_id = best_id;
		out_distance = best;
	}
	return found;
}

bool ColonyWorld::pickDeposit(const picking::Ray& ray, int& out_index, float& out_distance) const
{
	bool found = false;
	float best = std::numeric_limits<float>::max();
	for (std::size_t i = 0; i < deposit_boxes.size(); ++i)
	{
		float t = 0.0f;
		if (deposit_boxes[i].pickable && picking::intersectAabb(ray, deposit_boxes[i].box_min, deposit_boxes[i].box_max, t) && t < best)
		{
			best = t;
			out_index = static_cast<int>(i);
			found = true;
		}
	}
	if (found)
		out_distance = best;
	return found;
}

bool ColonyWorld::pickGround(const picking::Ray& ray, Vector3& out_point) const
{
	// Intersect y = 0, then refine once against the visual height found there (the
	// interior floor is 0.1 m above the terrain).
	Vector3 point;
	float t = 0.0f;
	if (!picking::intersectHorizontalPlane(ray, 0.0f, point, t))
		return false;
	const float height = getVisualGroundHeight(point.x, point.z);
	if (height != 0.0f)
	{
		Vector3 refined;
		if (picking::intersectHorizontalPlane(ray, height, refined, t) &&
			getVisualGroundHeight(refined.x, refined.z) == height)
			point = refined;
	}
	out_point = point;
	return true;
}

// ---------------------------------------------------------------------------- dynamic views

DynamicViewId ColonyWorld::createDynamicView(const std::string& asset_id, const std::string& material_id, DataLoadError& error)
{
	const AssetDefinition* asset = assets->findAsset(asset_id);
	const SemanticMaterial* material = assets->findMaterial(material_id);
	if (!asset || !material)
	{
		error = DataLoadError{ "", "", "dynamic view references unknown asset '" + asset_id + "' or material '" + material_id + "'" };
		return invalid_dynamic_view;
	}
	if (!asset->mesh)
	{
		error = DataLoadError{ asset->model_path, "", "dynamic view asset '" + asset_id + "' has not been loaded" };
		return invalid_dynamic_view;
	}

	DynamicGroup& group = dynamic_groups[{ asset_id, material_id }];
	if (!group.view)
	{
		group.view = makeView(*asset, *material);
		group.asset = asset;
		if (!world_transform::forwardAxisYaw(asset->forward_axis, group.forward_yaw))
			group.forward_yaw = 0.0f;
	}

	const DynamicViewId id = next_dynamic_id++;
	const std::size_t slot = group.view->addInstance(Matrix44());
	group.slot_owners.push_back(id);
	DynamicRecord record;
	record.group = &group;
	record.slot = slot;
	dynamic_records[id] = record;
	return id;
}

bool ColonyWorld::setDynamicViewPose(DynamicViewId id, const Vector3& gameplay_position, float yaw_radians, float scale,
	bool on_visual_surface)
{
	return poseDynamicView(id, Matrix44(), gameplay_position, yaw_radians, scale, on_visual_surface);
}

bool ColonyWorld::setDynamicViewLocalPose(DynamicViewId id, const Matrix44& local, const Vector3& gameplay_position,
	float yaw_radians)
{
	return poseDynamicView(id, local, gameplay_position, yaw_radians, 1.0f, true);
}

bool ColonyWorld::poseDynamicView(DynamicViewId id, const Matrix44& local, const Vector3& gameplay_position,
	float yaw_radians, float scale, bool on_visual_surface)
{
	const auto it = dynamic_records.find(id);
	if (it == dynamic_records.end())
		return false;
	DynamicRecord& record = it->second;
	DynamicGroup& group = *record.group;
	const float surface = on_visual_surface ? surface_heights.heightAt(gameplay_position.x, gameplay_position.z) : 0.0f;
	record.visual_position.set(gameplay_position.x, gameplay_position.y + surface, gameplay_position.z);
	record.visual_yaw = yaw_radians + group.forward_yaw;
	// Row-vector order: the local (joint) transform first, then the placement.
	group.view->setInstance(record.slot, local * world_transform::makeInstanceTransform(
		record.visual_position, record.visual_yaw, Vector3(scale, scale, scale)));
	return true;
}

bool ColonyWorld::setDynamicViewMatrix(DynamicViewId id, const Matrix44& local, const Vector3& position, float yaw_radians)
{
	return poseDynamicView(id, local, position, yaw_radians, 1.0f, false);
}

bool ColonyWorld::destroyDynamicView(DynamicViewId id)
{
	const auto it = dynamic_records.find(id);
	if (it == dynamic_records.end())
		return false;
	DynamicGroup& group = *it->second.group;
	const std::size_t slot = it->second.slot;
	const std::size_t last = group.slot_owners.size() - 1;

	group.view->removeInstance(slot); // moves the last instance into `slot`
	if (slot != last)
	{
		const DynamicViewId moved = group.slot_owners[last];
		group.slot_owners[slot] = moved;
		dynamic_records[moved].slot = slot;
	}
	group.slot_owners.pop_back();
	dynamic_records.erase(it);
	return true;
}

void ColonyWorld::clearDynamicViews()
{
	dynamic_records.clear();
	dynamic_groups.clear();
	colonist_views.clear();
	building_views.clear();
	rocket_view = invalid_dynamic_view;
	rocket_flames.clear();
	next_dynamic_id = 1;
}

// ---------------------------------------------------------------------------- overlay

void ColonyWorld::setOverlayLayer(const std::string& name, const std::string& material_id, OverlayPrimitive primitive,
	const std::vector<Vector3>& vertices, bool debug_only)
{
	OverlayLayer& layer = overlay_layers[name];
	if (!layer.mesh)
		layer.mesh = std::make_unique<Mesh>();
	const SemanticMaterial* material = assets->findMaterial(material_id);
	layer.color = material ? material->tint : Vector4(1.0f, 0.0f, 1.0f, 1.0f);
	layer.primitive = primitive;
	layer.debug_only = debug_only;
	// Client-side vertex array (no VBO): the geometry changes often and is tiny.
	layer.mesh->vertices = vertices;
}

void ColonyWorld::clearOverlayLayers()
{
	overlay_layers.clear();
}

void ColonyWorld::renderOverlay(Camera* camera)
{
	Shader* shader = assets->getDebugShader();
	if (!camera || !shader || !shader->compiled || overlay_layers.empty())
		return;

	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glDepthMask(GL_FALSE);
	glLineWidth(3.0f);
	shader->enable();
	shader->setUniform("u_viewprojection", camera->viewprojection_matrix);
	shader->setUniform("u_model", Matrix44());
	for (auto& [name, layer] : overlay_layers)
	{
		(void)name;
		if (!layer.mesh || layer.mesh->vertices.empty() || (layer.debug_only && !debug_overlay_visible))
			continue;
		shader->setUniform("u_color", layer.color);
		layer.mesh->render(layer.primitive == OverlayPrimitive::Lines ? GL_LINES : GL_TRIANGLES);
	}
	shader->disable();
	glLineWidth(1.0f);
	glDepthMask(GL_TRUE);
	glDisable(GL_BLEND);
}

void ColonyWorld::render(Camera* camera)
{
	// P11 frustum rejection: a view whose box around all its instances is fully outside the
	// frustum is skipped. The terrain group covers the whole map and is always drawn.
	culled_views = 0;
	drawn_views = 0;
	auto draw = [&](EntityMesh& view) {
		if (view.isOutsideFrustum(camera))
		{
			++culled_views;
			return;
		}
		++drawn_views;
		view.render(camera);
	};
	for (const std::unique_ptr<EntityMesh>& view : static_views)
		draw(*view);
	for (auto& [key, group] : dynamic_groups)
	{
		if (group.view && key.second != rocket_flame_material_id)
			draw(*group.view);
	}
	// Rocket plume: glowing, so it is added on top of what is behind it (the inner core
	// shows through the outer flame) and does not hide anything drawn after it.
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE);
	glDepthMask(GL_FALSE);
	for (auto& [key, group] : dynamic_groups)
	{
		if (group.view && key.second == rocket_flame_material_id)
			draw(*group.view);
	}
	glDepthMask(GL_TRUE);
	glDisable(GL_BLEND);
	renderOverlay(camera);
}

std::size_t ColonyWorld::getInstanceCountForAsset(const std::string& asset_id) const
{
	std::size_t count = 0;
	for (const std::unique_ptr<EntityMesh>& view : static_views)
	{
		if (view->getAssetId() == asset_id)
			count += view->getInstanceCount();
	}
	return count;
}

std::size_t ColonyWorld::getInstancedViewCount() const
{
	std::size_t count = 0;
	for (const std::unique_ptr<EntityMesh>& view : static_views)
		count += view->isInstanced() ? 1 : 0;
	return count;
}

// ---------------------------------------------------------------------------- rocket landing

namespace
{
	// One engine of the shuttle: where its plume hangs from and how big it is.
	struct Nozzle
	{
		float x = 0.0f;
		float y = 0.0f;
		float z = 0.0f;
		float radius = 0.0f;
		float length = 0.0f;   // plume length at full thrust (metres)
	};

	std::vector<Nozzle> rocketNozzles()
	{
		using namespace rocket_landing;
		std::vector<Nozzle> nozzles;
		nozzles.push_back(Nozzle{ 0.0f, main_exit_y, 0.0f, main_exit_radius, 3.4f });
		const float diagonal = vernier_radius * 0.70710678f;
		for (const float sx : { 1.0f, -1.0f })
			for (const float sz : { 1.0f, -1.0f })
				nozzles.push_back(Nozzle{ sx * diagonal, vernier_exit_y, sz * diagonal, vernier_exit_radius, 1.4f });
		return nozzles;
	}

	// Cheap value noise in [0, 1): a new random value 20 times a second, blended smoothly.
	float flickerNoise(float t, float seed)
	{
		auto hash = [](float n) {
			const float v = std::sin(n * 12.9898f) * 43758.5453f;
			return v - std::floor(v);
		};
		const float step = t * 20.0f;
		const float i = std::floor(step);
		const float f = step - i;
		const float a = hash(i + seed * 17.0f);
		const float b = hash(i + 1.0f + seed * 17.0f);
		return a + (b - a) * f * f * (3.0f - 2.0f * f);
	}
}

void ColonyWorld::setRocket(const rocket_landing::Pose& pose, float animation_dt)
{
	if (!pose.visible)
	{
		destroyRocketViews();
		return;
	}
	DataLoadError error;
	if (rocket_view == invalid_dynamic_view)
	{
		rocket_view = createDynamicView(rocket_asset_id, rocket_material_id, error);
		if (rocket_view == invalid_dynamic_view)
			throw std::runtime_error(error.describe());
		rocket_flame_time = 0.0f;
	}
	setDynamicViewMatrix(rocket_view, Matrix44(), pose.position, 0.0f);

	const bool lit = pose.throttle > 0.02f;
	setRocketFlames(lit);
	if (!lit)
		return;

	// Animated plume: every nozzle has an outer flame and a bright inner core whose
	// length and width flicker (two sine waves plus value noise, a different phase per
	// nozzle) and that spin about their axis, so the low-poly cones shimmer. Near the deck
	// the plume is cut by the ground and spreads out instead.
	rocket_flame_time += std::max(animation_dt, 0.0f);
	const float t = rocket_flame_time;
	const std::vector<Nozzle> nozzles = rocketNozzles();
	for (std::size_t k = 0; k < nozzles.size(); ++k)
	{
		const Nozzle& nozzle = nozzles[k];
		const float phase = 1.7f * static_cast<float>(k);
		const float flicker = 0.80f + 0.08f * std::sin(t * 31.0f + phase) + 0.06f * std::sin(t * 53.0f + phase * 2.3f) +
			0.16f * flickerNoise(t, phase);
		const float full_length = nozzle.length * pose.throttle * flicker;
		const float room = std::max(0.15f, pose.height + nozzle.y);   // to the deck below the nozzle
		const float length = std::min(full_length, room);
		const float spread = full_length > room ? 1.0f + 0.9f * std::min(1.0f, (full_length - room) / full_length) : 1.0f;
		const float width = nozzle.radius * (0.92f + 0.10f * std::sin(t * 41.0f + phase * 1.3f)) *
			(0.65f + 0.35f * pose.throttle) * spread;
		for (int layer = 0; layer < 2; ++layer)
		{
			const bool inner = layer == 1;
			const float layer_length = inner ? length * (0.55f + 0.10f * flickerNoise(t * 1.3f, phase + 5.0f)) : length;
			Matrix44 scale, spin, place;
			scale.setScale(width, layer_length, width);
			spin.setRotation(t * (inner ? -9.0f : 7.0f) + phase, Vector3(0.0f, 1.0f, 0.0f));
			place.setTranslation(nozzle.x, nozzle.y, nozzle.z);
			setDynamicViewMatrix(rocket_flames[k * 2 + layer], scale * spin * place, pose.position, 0.0f);
		}
	}
}

void ColonyWorld::setRocketFlames(bool lit)
{
	if (!lit)
	{
		for (DynamicViewId flame : rocket_flames)
			destroyDynamicView(flame);
		rocket_flames.clear();
		return;
	}
	if (!rocket_flames.empty())
		return;
	const std::size_t count = rocketNozzles().size();
	for (std::size_t k = 0; k < count; ++k)
		for (const char* asset : { rocket_flame_outer_asset_id, rocket_flame_inner_asset_id })
		{
			DataLoadError error;
			const DynamicViewId id = createDynamicView(asset, rocket_flame_material_id, error);
			if (id == invalid_dynamic_view)
				throw std::runtime_error(error.describe());
			rocket_flames.push_back(id);
		}
}

void ColonyWorld::destroyRocketViews()
{
	setRocketFlames(false);
	if (rocket_view != invalid_dynamic_view)
		destroyDynamicView(rocket_view);
	rocket_view = invalid_dynamic_view;
}
