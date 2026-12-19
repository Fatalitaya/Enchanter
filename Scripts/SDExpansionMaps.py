import sys
import unreal as u
import os
scripts=os.path.abspath(os.path.join(u.Paths.project_dir(),"Scripts"))
if scripts not in sys.path: sys.path.insert(0,scripts)
from SDMapCommon import lib, tools, levels, actors, editor, root, V, props, blueprint, open_map, place, light, save_map


sites={}
for name,kind in zip(["Landslide","LooseLayer","SDF","ChaosHeightfield"],
                     ["LANDSLIDE","LOOSE_LAYER","LOCAL_SDF","CHAOS_HEIGHT_FIELD"]):
    backend=getattr(u.SDExpansionBackend,kind)
    cls=blueprint("BP_SD_"+name,u.SDExpansionSite,backend=backend)
    path=open_map("SD_"+name)
    site=place(name,cls,(-400,-400,0),backend=backend)
    light(0,0,0)
    if name=="Landslide":
        u.SystemLibrary.execute_console_command(editor.get_editor_world(),"Strata.BakeSlide")
    sites[name]=save_map(path)
    check=[a for a in actors.get_all_level_actors() if isinstance(a,u.SDExpansionSite)]
    assert len(check)==1 and check[0].get_editor_property("backend")==backend,name
    if name=="Landslide": sites["cache"]=str(check[0].get_editor_property("slide_cache"))
sites