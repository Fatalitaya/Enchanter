"""Bind the reusable masonry collection to both piers, preserving custom assignments."""
import unreal as u

lib = u.EditorAssetLibrary
editor = u.get_editor_subsystem(u.UnrealEditorSubsystem)
levels = u.get_editor_subsystem(u.LevelEditorSubsystem)
actors = u.get_editor_subsystem(u.EditorActorSubsystem)
path = "/Game/Maps/SD_AuthoringGround"
folder = "/Game/StrataDestruction/Presets/"
assert levels.load_level(path)
frame = lib.load_asset(folder + "DA_SD_Frame")
assert frame
u.SystemLibrary.execute_console_command(editor.get_editor_world(), "SD.BakePier")
collection = lib.load_asset(folder + "GC_SD_Pier")
assert collection and collection.get_class().get_name() == "GeometryCollection"
bindings = []
for part in frame.get_editor_property("parts"):
    part_id = str(part.get_editor_property("part_id"))
    if part_id in ("LeftPier", "RightPier"):
        assert part.get_editor_property("collection") == collection, part_id
        cluster = part.get_editor_property("cluster_index")
        assert cluster >= 0
        bindings.append((part_id, cluster))
assert len(bindings) == 2
assert lib.save_loaded_asset(frame, False)
volume = next(a for a in actors.get_all_level_actors() if isinstance(a, u.SDAuthoringVolume))
report = volume.validate_zone()
assert report.startswith("OK"), report
(collection.get_path_name(), bindings, report)
