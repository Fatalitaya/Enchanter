import unreal

path = "/Game/Maps/SD_ProofGround"
if unreal.EditorAssetLibrary.does_asset_exist(path):
    raise RuntimeError("Existing proof map")
levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
if not levels.new_level(path):
    raise RuntimeError("Cannot create proof map")

def place(cls, xyz, pitch=0):
    a = actors.spawn_actor_from_class(cls, unreal.Vector(*xyz), unreal.Rotator(0, pitch, 0))
    if not a:
        raise RuntimeError(str(cls))
    return a

host = place(unreal.load_class(None, "/Script/SDTerrain.SDRegionHost"), (-1600,-1600,0))
host.set_editor_property("side",2)
host.set_editor_property("interactive_demo",True)
zone = unreal.SDGroundZone()
zone.set_editor_property("min_cm",unreal.Vector2D(0,0))
zone.set_editor_property("max_cm",unreal.Vector2D(500,3200))
host.set_editor_property("zones",[zone])
wall = place(unreal.load_class(None, "/Script/SDStructure.SDWall"), (900,0,120))
wall.static_mesh_component.set_static_mesh(unreal.load_asset("/Engine/BasicShapes/Cube"))
wall.set_actor_scale3d(unreal.Vector(0.55,3,2.4))
place(unreal.PlayerStart,(-800,0,250))
place(unreal.DirectionalLight,(0,0,900),-48)
place(unreal.SkyLight,(0,0,700))
cam = place(unreal.CameraActor,(-1750,0,1850),-46)
cam.set_editor_property("auto_activate_for_player",unreal.AutoReceiveInput.PLAYER0)
if not levels.save_current_level():
    raise RuntimeError("Save failed")