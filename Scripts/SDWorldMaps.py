import sys
import unreal as u
import os
scripts=os.path.abspath(os.path.join(u.Paths.project_dir(),"Scripts"))
if scripts not in sys.path: sys.path.insert(0,scripts)
from SDMapCommon import lib, tools, levels, actors, editor, root, V, props, blueprint, open_map, place, light, save_map

earth=lib.load_asset('/Game/Enchanter/TestYard/M_Earth')
asphalt=lib.load_asset('/Game/Enchanter/TestYard/M_Basalt')
ochre=lib.load_asset('/Game/Enchanter/TestYard/M_Ochre')
cube=lib.load_asset('/Engine/BasicShapes/Cube')
profiles=[lib.load_asset(root+'/Presets/DA_SD_'+n) for n in ('Grenade','Shell','Trench')]
def ground(name,x,y,**kwargs):
    return place(name,u.SDDestructibleTerrain,(x-1600,y-1600,0),side=2,zone_id=name,
                 surface_material=earth,impact_profiles=profiles,**kwargs)
def box(name,pos,scale,mat,collide=False):
    a=place(name,u.StaticMeshActor,pos,scale=scale)
    mesh=a.static_mesh_component
    mesh.set_static_mesh(cube)
    mesh.set_material(0,mat)
    if not collide: mesh.set_collision_profile_name("NoCollision")
    return mesh
def road(x):
    box('Road',(x,0,.25),(2.4,31.98,.005),asphalt)
    for i in range(-7,8): box('Lane_'+str(i),(x,200*i,.6),(.1,.94,.003),ochre)
def zone(start,end):
    return props(u.SDGroundZone(),min_cm=u.Vector2D(start,0),max_cm=u.Vector2D(end,3200),material_id=3)
def grant_road(host,start,end):
    zones=list(host.get_editor_property('zones'))
    if not any(z.get_editor_property('min_cm').x==start for z in zones):
        props(host,zones=zones+[zone(start,end)])
    props(host,impact_profiles=profiles)
report={}
path=open_map('/Game/Enchanter/Lvl_Test')
yard=next(a for a in actors.get_all_level_actors() if a.get_actor_label()=='TY_Excavatable_Earth')
grant_road(yard,2920,3160)
road(1440)
for j in range(3):
    place('Barrier'+str(j),u.SDDestructibleBuilding,(1150,-1020+215*j,55),scale=(.45,2,1.1),
          part_id='Barrier'+str(j),mass_kg=340,rubble_mesh=cube)
report[path]=save_map(path)
path=open_map('SD_ProofGround')
base=next(a for a in actors.get_all_level_actors() if isinstance(a,u.SDRegionHost) and a.get_actor_location().x==-1600)
props(base,surface_material=earth)
road(-1350)
mobile=ground('Motion',4800,0,async_cooking=True)
props(mobile,zone_id='Mobility')
driver=blueprint('BP_SD_MobilityCourse',u.SDMobilityCourse)
place('MobilityCourse',driver,(4800,0,0))
nav=place('Navigation',u.NavMeshBoundsVolume,(4800,0,0),scale=(16,16,6))
report['nav']=str(nav.get_actor_bounds(False))
scenario=blueprint('BP_SD_Scenario',u.SDScenario)
place('ProofTools',scenario,(0,0,0))
ground('Baseline',0,4800)
m=box('Slope',(4050,-930,100),(7.5,3,.3),asphalt,True)
m.get_owner().set_actor_rotation(u.Rotator(0,13,0),False)
m=box('Sleeper',(4140,850,50),(1,1,1),ochre,True)
m.set_mobility(u.ComponentMobility.MOVABLE)
m.set_collision_profile_name("PhysicsActor")
m.set_simulate_physics(True)
m.put_rigid_body_to_sleep()
report[path]=save_map(path)
for name,count in [('NetworkGround',2),('PerformanceGround',4)]:
    path=open_map('SD_'+name)
    for y in range(count):
        for x in range(count): ground('Field_%d_%d'%(x,y),x*3200,y*3200,async_cooking=True)
    place('Scenario',scenario,(0,0,0))
    if name=='PerformanceGround':
        for i in range(16):
            place('LoadWall'+str(i),u.SDDestructibleBuilding,(3200*(i%4),3200*(i//4),125),
                  scale=(.65,3,2.5),part_id='LoadWall'+str(i))
    light(0,0,0)
    report[path]=save_map(path)
report
