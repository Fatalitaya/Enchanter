import sys
import unreal as u
import os
scripts=os.path.abspath(os.path.join(u.Paths.project_dir(),"Scripts"))
if scripts not in sys.path: sys.path.insert(0,scripts)
from SDMapCommon import lib, tools, levels, actors, editor, root, V, props, blueprint, open_map, place, light, save_map

def asset(name,cls,**settings):
    path=root+"/Presets"
    if lib.does_asset_exist(path+"/"+name): return lib.load_asset(path+"/"+name)
    factory=props(u.DataAssetFactory(),data_asset_class=cls)
    obj=tools.create_asset(name,path,cls,factory)
    props(obj,**settings)
    assert lib.save_loaded_asset(obj,False)
    return obj

grounds=[]
for i,(label,mat) in enumerate([("Loam","Earth"),("Gravel","Granite"),("Asphalt","Basalt"),("Rock","Stone")],1):
    grounds.append(asset("DA_SD_"+label,u.SDGroundProfile,material_id=i,
        surface_material=lib.load_asset("/Game/Enchanter/TestYard/M_"+mat),weight=0 if i==4 else 10000,
        layer_thickness_mm=100 if i==3 else 0,exposed_material_id=1 if i==3 else 0))
impacts=[]
for label,r,d,b in [("Default",400,900,160),("Grenade",260,550,90),("Shell",540,1200,210),("Trench",190,1100,50)]:
    impacts.append(asset("DA_SD_"+label,u.SDImpactProfile,profile_id=label,radius_cm=r,depth_mm=d,rim_mm=b,
        response_percent={1:100,2:55,3:25,4:0},width_percent={1:100,2:85,3:70},impulse_ns=200,damage=100))
cube=lib.load_asset("/Engine/BasicShapes/Cube")
parts=[]
for n,label in enumerate(["LeftPier","RightPier","Beam"]):
    guid=u.Guid()
    guid.import_text("A730CDE33B5248FAA0E52D36E7B6879"+str(n))
    parts.append(props(u.SDPartDefinition(),guid=guid,part_id=label,foundation=n!=2,
        local_probes=[V(x,y,-50) for x in (-40,40) for y in (-40,40)] if n!=2 else [],
        supports={"LeftPier":600,"RightPier":600} if n==2 else {},intact_proxy=cube,ruin_proxy=cube))
frame=asset("DA_SD_Frame",u.SDStructureAsset,parts=parts)
seq=asset("DA_SD_Slide",u.SDSequenceAsset,bounds=u.Box(V(0,0,-100),V(800,800,1000)),
        stages=[props(u.SDSequenceStage(),start_seconds=i,end_seconds=i+1,proxy=cube) for i in range(3)],final_proxy=cube)
manifest=asset("DA_SD_Training",u.SDMapManifest)
for name,mass in [("Pier",1000),("Beam",600),("Floor",1200),("Wall",850),("Rubble",100)]:
    blueprint("BP_SD_"+name,u.SDDestructibleBuilding,mass_kg=mass,rubble_mesh=cube)
path=open_map("SD_AuthoringGround")
terrain=place("Training",u.SDDestructibleTerrain,(-1600,-1600,0),side=2,zone_id="Training",
             interactive_demo=True,impact_profiles=impacts)
volume=place("Authoring",u.SDAuthoringVolume,(-1600,-1600,0),zone_id="Training",side=2,grounds=grounds,
        impact=impacts[0],structures=[frame],sequences=[seq],output=manifest,
        brushes=[props(u.SDBrushArea(),start=V(0,0,0),end=V(350,3200,0),feather_cm=200)])
for name,x,y,z,s in [("LeftPier",850,-260,135,(.65,.65,2.7)),("RightPier",850,260,135,(.65,.65,2.7)),
                      ("Beam",850,0,295,(.6,5.9,.5))]:
    place(name,u.SDDestructibleBuilding,(x,y,z),scale=s,part_id=name,structure_definition=frame,foundation=name!="Beam")
light(0,0,0)
result=volume.bake_zone()
assert result.startswith("OK"),result
assert lib.save_loaded_asset(manifest,False)
report=save_map(path)
(result,report)