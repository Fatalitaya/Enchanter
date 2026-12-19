"""Run with SDMCP.py on a compiled editor. Place decorative scatter on the training terrain."""
import os
import sys
import unreal as u
scripts=os.path.abspath(os.path.join(u.Paths.project_dir(),"Scripts"))
if scripts not in sys.path: sys.path.insert(0,scripts)
from SDMapCommon import lib,tools,root,props,actors,open_map,save_map,blueprint,place,V
path=open_map("SD_AuthoringGround")
grass=root+"/Presets/M_SD_Grass"
if not lib.does_asset_exist(grass):
    mat=tools.create_asset("M_SD_Grass",root+"/Presets",u.Material,u.MaterialFactoryNew())
    mat.set_editor_property("used_with_instanced_static_meshes",True)
    mel=u.MaterialEditingLibrary
    base=props(mel.create_material_expression(mat,u.MaterialExpressionConstant3Vector,-270,0),
               constant=u.LinearColor(.112,.151,.04,1))
    assert mel.connect_material_property(base,"",u.MaterialProperty.MP_BASE_COLOR)
    mel.recompile_material(mat)
    assert lib.save_loaded_asset(mat,False)
rock=root+"/Presets/M_SD_Gravel"
if not lib.does_asset_exist(rock):
    m=lib.duplicate_asset("/Game/Enchanter/TestYard/M_Granite",rock)
    m.set_editor_property("used_with_instanced_static_meshes",True)
    u.MaterialEditingLibrary.recompile_material(m)
    assert lib.save_loaded_asset(m,False)
for label,mesh,material,scale,seed,lift,remove in (
    ("Grass","Cone",grass,(.105,.057,.26),7329,5,True),
    ("Gravel","Sphere",rock,(.16,.085,.064),1729,1,False)):
    cls=blueprint("BP_SD_"+label,u.SDSurfaceScatter,detail_mesh=lib.load_asset("/Engine/BasicShapes/"+mesh),
                  detail_material=lib.load_asset(material),scale=V(*scale),seed=seed,lift_cm=lift,
                  density=100,remove_on_impact=remove,layer_id=label)
    place(label,cls,(0,0,0),zone_id="Training")
save_map(path)
layers=[str(a.get_editor_property("layer_id")) for a in actors.get_all_level_actors() if isinstance(a,u.SDSurfaceScatter)]
assert sorted(layers)==["Grass","Gravel"],layers
layers