"""Create a client-only feedback blueprint and link its soft class from example regions."""
import os
import sys
import unreal as u
scripts=os.path.abspath(os.path.join(u.Paths.project_dir(),"Scripts"))
if scripts not in sys.path: sys.path.insert(0,scripts)
from SDMapCommon import lib,root,props,actors,open_map,save_map,blueprint
stone=root+"/Presets/M_SD_Gravel"
if not lib.does_asset_exist(stone):
    mat=lib.duplicate_asset("/Game/Enchanter/TestYard/M_Granite",stone)
    props(mat,used_with_instanced_static_meshes=True)
    u.MaterialEditingLibrary.recompile_material(mat)
    assert lib.save_loaded_asset(mat,False)
cls=blueprint("BP_SD_Feedback",u.SDSceneFeedback,
    dust_material=lib.load_asset("/Game/Enchanter/ThrowTest/M_YardDust"),
    stone_material=lib.load_asset(stone),
    sound=lib.load_asset("/Game/Enchanter/ThrowTest/S_YardBlast"))
props(u.get_default_object(cls),stone_material=lib.load_asset(stone))
assert lib.save_asset(root+"/BP_SD_Feedback",False)
verified=[]
for level in ("SD_ProofGround","SD_AuthoringGround","SD_Landscape_SDWork","SD_PerformanceGround"):
    path=open_map(level)
    targets=[a for a in actors.get_all_level_actors() if isinstance(a,u.SDRegionHost)]
    assert targets
    for a in targets: props(a,feedback_class=cls)
    save_map(path)
    assert all(a.get_editor_property("feedback_class")==cls for a in actors.get_all_level_actors() if isinstance(a,u.SDRegionHost))
    verified.append(level)
verified
