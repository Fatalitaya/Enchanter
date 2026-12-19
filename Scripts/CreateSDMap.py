import unreal

path = "/Game/Maps/SD_M0"
if unreal.EditorAssetLibrary.does_asset_exist(path):
    raise RuntimeError("Refusing to replace an existing map")
levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
if not levels.new_level(path):
    raise RuntimeError("Cannot create SD_M0")

def place(cls, xyz, pitch=0):
    actor = actors.spawn_actor_from_class(cls, unreal.Vector(*xyz), unreal.Rotator(0, pitch, 0))
    if not actor:
        raise RuntimeError(str(cls))
    return actor

place(unreal.load_class(None, "/Script/SDTerrain.SDRegionHost"), (-800, -800, 0))
place(unreal.PlayerStart, (-600, 0, 200))
place(unreal.DirectionalLight, (0, 0, 800), -55)
camera = place(unreal.CameraActor, (-740, 0, 620), -40)
camera.set_editor_property("auto_activate_for_player", unreal.AutoReceiveInput.PLAYER0)
if not levels.save_current_level():
    raise RuntimeError("Cannot save SD_M0")
