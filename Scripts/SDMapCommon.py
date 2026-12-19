import unreal as u
lib=u.EditorAssetLibrary
tools=u.AssetToolsHelpers.get_asset_tools()
levels=u.get_editor_subsystem(u.LevelEditorSubsystem)
actors=u.get_editor_subsystem(u.EditorActorSubsystem)
editor=u.get_editor_subsystem(u.UnrealEditorSubsystem)
root="/Game/StrataDestruction"
V=u.Vector
def props(o,**values):
    for k,v in values.items():
        o.set_editor_property(k,v)
    return o

def blueprint(name,parent,**defaults):
    path=root+"/"+name
    if lib.does_asset_exist(path):
        bp=lib.load_asset(path)
    else:
        factory=props(u.BlueprintFactory(),parent_class=parent)
        bp=tools.create_asset(name,root,u.Blueprint,factory)
        u.BlueprintEditorLibrary.compile_blueprint(bp)
        props(u.get_default_object(bp.generated_class()),**defaults)
    u.BlueprintEditorLibrary.compile_blueprint(bp)
    cls=bp.generated_class()
    assert cls and lib.save_loaded_asset(bp,False),name
    return cls

def open_map(name):
    path=name if name.startswith("/") else "/Game/Maps/"+name
    if lib.does_asset_exist(path):
        assert levels.load_level(path),path
    else:
        assert levels.new_level(path),path
    return path

def place(name,cls,xyz,rotation=(0,0,0),scale=None,**values):
    tag="SDManaged_"+name
    found=[a for a in actors.get_all_level_actors() if tag in [str(t) for t in a.get_editor_property("tags")]]
    assert len(found)<=1,name
    if found: return found[0]
    a=actors.spawn_actor_from_class(cls,V(*xyz),u.Rotator(*rotation))
    assert a,name
    a.set_actor_label("SD_"+name)
    a.set_folder_path("StrataDestruction")
    a.set_editor_property("tags",[tag])
    if scale: a.set_actor_scale3d(V(*scale))
    return props(a,**values)

def light(x,y,z):
    place("Sun",u.DirectionalLight,(x,y,z+1000),(0,-48,-35))
    place("Sky",u.SkyLight,(x,y,z+800))
    place("Atmosphere",u.SkyAtmosphere,(x,y,z))
    place("Start",u.PlayerStart,(x-260,y,160+z))
    cam=place("Overview",u.CameraActor,(x-940,y-770,z+980),(0,-34,39))
    props(cam,auto_activate_for_player=u.AutoReceiveInput.PLAYER0)

def save_map(path):
    actors.set_selected_level_actors([])
    assert levels.save_current_level(),path
    assert levels.load_level(path)
    return len(actors.get_all_level_actors())
