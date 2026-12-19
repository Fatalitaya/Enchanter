import unreal

path = "/Game/Maps/SD_BlueprintGround"
if unreal.EditorAssetLibrary.does_asset_exist(path):
    raise RuntimeError("Existing proof map")
folder = "/Game/StrataDestruction"
tools = unreal.AssetToolsHelpers.get_asset_tools()

def make_blueprint(name, base, defaults):
    asset_path = folder + "/" + name
    if unreal.EditorAssetLibrary.does_asset_exist(asset_path):
        raise RuntimeError("Existing asset " + asset_path)
    factory = unreal.BlueprintFactory()
    factory.set_editor_property("parent_class", unreal.load_class(None, base))
    bp = tools.create_asset(name, folder, unreal.Blueprint, factory)
    if not bp:
        raise RuntimeError("Cannot create " + name)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    cdo = unreal.get_default_object(bp.generated_class())
    for key, value in defaults.items():
        cdo.set_editor_property(key, value)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    if not unreal.EditorAssetLibrary.save_loaded_asset(bp, False):
        raise RuntimeError("Cannot save " + name)
    return bp.generated_class()

ground_class = make_blueprint("BP_SD_Terrain", "/Script/SDTerrain.SDDestructibleTerrain",
                              {"side": 2, "interactive_demo": True})
building_class = make_blueprint("BP_SD_Building", "/Script/SDStructure.SDDestructibleBuilding", {})
levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
if not levels.new_level(path):
    raise RuntimeError("Cannot create proof map")

def place(cls, xyz, pitch=0):
    a = actors.spawn_actor_from_class(cls, unreal.Vector(*xyz), unreal.Rotator(0, pitch, 0))
    if not a:
        raise RuntimeError(str(cls))
    return a

host = place(ground_class, (-1600,-1600,0))
wall = place(building_class, (900,0,120))
if not host.get_editor_property("interactive_demo") or host.get_editor_property("side") != 2:
    raise RuntimeError("Blueprint defaults were lost")
if not wall.static_mesh_component.get_editor_property("static_mesh"):
    raise RuntimeError("Missing building mesh")
unreal.log("SD BP actors " + host.get_class().get_path_name() + " " + wall.get_class().get_path_name())
wall.set_actor_scale3d(unreal.Vector(0.55,3,2.4))
place(unreal.PlayerStart,(-800,0,250))
place(unreal.DirectionalLight,(0,0,900),-48)
place(unreal.SkyLight,(0,0,700))
cam = place(unreal.CameraActor,(-1750,0,1850),-46)
cam.set_editor_property("auto_activate_for_player",unreal.AutoReceiveInput.PLAYER0)
if not levels.save_current_level():
    raise RuntimeError("Save failed")