"""Dress the structural test lane. All measuring aids are non-blocking."""
import os
import sys
import unreal as u
scripts=os.path.abspath(os.path.join(u.Paths.project_dir(),"Scripts"))
if scripts not in sys.path: sys.path.insert(0,scripts)
from SDMapCommon import lib,actors,open_map,save_map,place,props,V
path=open_map("SD_ProofGround")
scene=actors.get_all_level_actors()
sleeper=next(a for a in scene if a.get_actor_label()=="SD_Sleeper")
sleeper.static_mesh_component.set_collision_profile_name("PhysicsActor")
sleeper.static_mesh_component.set_simulate_physics(True)
camera=next(a for a in scene if isinstance(a,u.CameraActor))
camera.set_actor_location_and_rotation(V(-760,-820,1080),u.Rotator(0,-37,34),False,True)
camera.get_component_by_class(u.CameraComponent).set_field_of_view(62)
sun=next(a for a in scene if isinstance(a,u.DirectionalLight))
direction=sun.get_component_by_class(u.DirectionalLightComponent)
direction.set_mobility(u.ComponentMobility.MOVABLE)
direction.set_atmosphere_sun_light(True)
direction.set_intensity(6.5)
sun.set_actor_rotation(u.Rotator(0,-36,112),False)
place("RangeSky",u.SkyAtmosphere,(0,0,0))
wall=next(a for a in scene if isinstance(a,u.SDWall))
wall.set_actor_scale3d(V(.18,3,2.4))
host=next(a for a in scene if isinstance(a,u.SDRegionHost) and a.get_actor_location().x==-1600 and a.get_actor_location().y==-1600)
base="/Game/StrataDestruction/Presets/DA_SD_"
profile=lib.load_asset(base+"ProofImpact") if lib.does_asset_exist(base+"ProofImpact") else lib.duplicate_asset(base+"Default",base+"ProofImpact")
props(profile,impulse_ns=2600.)
assert lib.save_loaded_asset(profile,False)
props(host,impact_profiles=[profile])
mats={k:lib.load_asset("/Game/Enchanter/TestYard/M_"+k) for k in ("Concrete","Granite","Ochre","Chalk","Steel","Basalt","Oxide")}
wall.static_mesh_component.set_material(0,mats["Concrete"])
cube=lib.load_asset("/Engine/BasicShapes/Cube")
def shape(name,position,size,material):
    actor=place("Measure_"+name,u.StaticMeshActor,position,scale=tuple(d*.01 for d in size))
    mesh=actor.static_mesh_component
    mesh.set_static_mesh(cube)
    mesh.set_material(0,mats[material])
    if name.startswith(("Back","Limit")):
        actor.set_actor_location(V(*position),False,True)
        mesh.set_collision_profile_name("BlockAll")
        mesh.set_collision_enabled(u.CollisionEnabled.QUERY_AND_PHYSICS)
    else:
        mesh.set_collision_profile_name("NoCollision")
    return actor
for side in [-1,1]:
    for n in range(2):
        y=side*(333+320*n)
        key=str(side)+"_"+str(n)
        shape("Back"+key,(930,y,106),(58,312,212),"Granite")
        shape("Cap"+key,(930,y,216),(68,314,8),"Steel")
        shape("Band"+key,(899,y,176),(4,312,14),"Ochre")
        shape("Skirt"+key,(897,y,23),(10,312,46),"Basalt")
        for i in range(3):
            shape("Seam"+key+"_"+str(i),(900,y+(i-1)*102,104),(4,2,116),"Basalt")
    y=side*465
    shape("Scale"+str(side),(460,y,7),(20,20,14),"Steel")
    for n in range(6):
        shape("Height"+str(side)+"_"+str(n),(460,y,21+14*n),(9,9,14),"Chalk" if n%2 else "Oxide")
    for n in range(15):
        shape("Tick"+str(side)+"_"+str(n),(-375+75*n,side*523,1),(6,58 if n%4==0 else 25,1.5),"Chalk")
    shape("Lane"+str(side),(140,side*565,1),(1270,6,1.5),"Ochre")
    for n in range(2):
        shape("Limit"+str(side)+"_"+str(n),(1550,side*(400+800*n),50),(92,790,100),"Basalt")
shape("Field",(0,0,-560),(55000,55000,12),"Granite")
count=save_map(path)
for actor in actors.get_all_level_actors():
    label=actor.get_actor_label()
    if label.startswith("SD_Measure_"):
        blocking=label.startswith(("SD_Measure_Back","SD_Measure_Limit"))
        assert (actor.static_mesh_component.get_collision_enabled()!=u.CollisionEnabled.NO_COLLISION)==blocking,label
count
