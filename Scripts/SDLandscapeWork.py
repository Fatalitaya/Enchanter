"""Run via Python in a rendering UE editor with the Strata presets installed."""
import math
import unreal as u

lib = u.EditorAssetLibrary
tools = u.AssetToolsHelpers.get_asset_tools()
levels = u.get_editor_subsystem(u.LevelEditorSubsystem)
actors = u.get_editor_subsystem(u.EditorActorSubsystem)
editor = u.get_editor_subsystem(u.UnrealEditorSubsystem)
landscapes = u.get_editor_subsystem(u.LandscapeEditorSubsystem)
presets = "/Game/StrataDestruction/Presets"
source = "/Game/Maps/SD_Landscape_Source"
work = "/Game/Maps/SD_Landscape_SDWork"
V = u.Vector


def props(obj, **settings):
    for key, value in settings.items():
        obj.set_editor_property(key, value)
    return obj


def place(name, cls, xyz, rotation=(0, 0, 0), **settings):
    label = "SD_Landscape_" + name
    found = [a for a in actors.get_all_level_actors() if a.get_actor_label() == label]
    assert len(found) <= 1, label
    if found:
        return found[0]
    a = actors.spawn_actor_from_class(cls, V(*xyz), u.Rotator(*rotation))
    assert a, name
    a.set_actor_label(label)
    return props(a, **settings)


def surface_material():
    name = "M_SD_LandscapeCut"
    path = presets + "/" + name
    if lib.does_asset_exist(path):
        return lib.load_asset(path)
    mat = tools.create_asset(name, presets, u.Material, u.MaterialFactoryNew())
    props(mat, blend_mode=u.BlendMode.BLEND_MASKED)
    edit = u.MaterialEditingLibrary
    vis = edit.create_material_expression(mat, u.MaterialExpressionLandscapeVisibilityMask, -450, 160)
    col = edit.create_material_expression(mat, u.MaterialExpressionConstant3Vector, -450, 0)
    props(col, constant=u.LinearColor(0.12, 0.18, 0.055, 1))
    assert edit.connect_material_property(vis, "", u.MaterialProperty.MP_OPACITY_MASK)
    assert edit.connect_material_property(col, "", u.MaterialProperty.MP_BASE_COLOR)
    edit.recompile_material(mat)
    assert lib.save_loaded_asset(mat, False)
    return mat


def get_surface(path, material):
    if lib.does_asset_exist(path):
        assert levels.load_level(path)
    else:
        assert levels.new_level(path)
    existing = landscapes.get_landscapes()
    assert len(existing) <= 1
    if existing:
        land = existing[0]
        assert land.get_actor_label() == "SD_SlopedLandscape"
    else:
        # 62 quads per side at 1 metre, with a 32 metre insert centred on the origin.
        land = landscapes.create_landscape(V(0, 0, 0), u.Rotator(0, 0, 0), V(100, 100, 32),
                                           u.IntPoint(2, 2), 1, 31, material)
        land.set_actor_label("SD_SlopedLandscape")
        heights = [4.0 * (x-31) + 12.0 * math.sin((y-31)/6.0)
                   for y in range(63) for x in range(63)]
        landscapes.set_heightmap_data(land, "Layer", heights)
    merged = landscapes.get_heightmap_data(land, "")
    assert len(merged) == 3969 and max(merged) - min(merged) > 200
    place("Sun", u.DirectionalLight, (0, 0, 1100), (0, -48, -35))
    place("Sky", u.SkyLight, (0, 0, 700))
    place("Atmosphere", u.SkyAtmosphere, (0, 0, 0))
    place("Start", u.PlayerStart, (-650, 0, 190))
    place("Camera", u.CameraActor, (-2500, -1900, 2600), (0, -39, 37),
          auto_activate_for_player=u.AutoReceiveInput.PLAYER0)
    return land


mat = surface_material()
ground = lib.load_asset(presets + "/DA_SD_Loam")
impact = lib.load_asset(presets + "/DA_SD_Default")
assert ground and impact
manifest_path = presets + "/DA_SD_Landscape"
if lib.does_asset_exist(manifest_path):
    manifest = lib.load_asset(manifest_path)
else:
    factory = props(u.DataAssetFactory(), data_asset_class=u.SDMapManifest)
    manifest = tools.create_asset("DA_SD_Landscape", presets, u.SDMapManifest, factory)
    assert lib.save_loaded_asset(manifest, False)

if not lib.does_asset_exist(source):
    get_surface(source, mat)
    assert levels.save_current_level()
land = get_surface(work, mat)
host = place("Host", u.SDRegionHost, (-1600, -1600, 0), zone_id="Hillside", side=2, interactive_demo=False)
volume = place("Volume", u.SDAuthoringVolume, (-1600, -1600, 0), zone_id="Hillside", side=2,
               landscape_source=land, grounds=[ground], impact=impact, output=manifest)
result = volume.bake_zone()
assert result.startswith("OK") and host.get_editor_property("map_manifest") == manifest, result
assert lib.save_loaded_asset(manifest, False)
u.SystemLibrary.execute_console_command(editor.get_editor_world(), "SD.OpenZone Hillside")
landscapes.get_heightmap_data(land, "")
actors.set_selected_level_actors([])
assert levels.save_current_level()
assert levels.load_level(work)
volumes = [a for a in actors.get_all_level_actors() if isinstance(a, u.SDAuthoringVolume)]
assert len(volumes) == 1 and volumes[0].validate_zone().startswith("OK")
(result, work, str(manifest.get_editor_property("base_hash")))
