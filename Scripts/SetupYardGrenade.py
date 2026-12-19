"""Create the single-player test assets and install one thrower in Lvl_Test."""
import os
import math
import random
import wave
import array
import unreal as u

root = "/Game/Enchanter/ThrowTest"
level = "/Game/Enchanter/Lvl_Test"
tools = u.AssetToolsHelpers.get_asset_tools()
lib = u.EditorAssetLibrary
mel = u.MaterialEditingLibrary
levels = u.get_editor_subsystem(u.LevelEditorSubsystem)
actors = u.get_editor_subsystem(u.EditorActorSubsystem)
assert levels.load_level(level)
before = actors.get_all_level_actors()
assert any(a.get_actor_label() == "TY_Excavatable_Earth" for a in before)
assert not any(isinstance(a, u.YardThrower) for a in before)

def material(name, color, translucent=False):
    obj = lib.load_asset(root+"/"+name) if lib.does_asset_exist(root+"/"+name) else None
    if obj:
        return obj
    obj = tools.create_asset(name, root, u.Material, u.MaterialFactoryNew())
    obj.set_editor_property("used_with_instanced_static_meshes", True)
    if translucent:
        obj.set_editor_property("blend_mode", u.BlendMode.BLEND_TRANSLUCENT)
    obj.set_editor_property("shading_model", u.MaterialShadingModel.MSM_UNLIT)
    rgb = mel.create_material_expression(obj, u.MaterialExpressionConstant3Vector, -420, -240)
    rgb.set_editor_property("constant", u.LinearColor(*color, 1))
    assert mel.connect_material_property(rgb, "", u.MaterialProperty.MP_EMISSIVE_COLOR)
    if translucent:
        rim = mel.create_material_expression(obj, u.MaterialExpressionFresnel, -815, 120)
        rim.set_editor_property("exponent", 1.3)
        inverse = mel.create_material_expression(obj, u.MaterialExpressionOneMinus, -500, 120)
        multiply = mel.create_material_expression(obj, u.MaterialExpressionMultiply, -240, 120)
        multiply.set_editor_property("const_b", .48)
        assert mel.connect_material_expressions(rim, "", inverse, "")
        assert mel.connect_material_expressions(inverse, "", multiply, "A")
        assert mel.connect_material_property(multiply, "", u.MaterialProperty.MP_OPACITY)
    mel.recompile_material(obj)
    assert lib.save_loaded_asset(obj, False)
    return obj

def sound():
    path = root+"/S_YardBlast"
    if lib.does_asset_exist(path):
        return lib.load_asset(path)
    name = os.path.abspath(os.path.join(u.Paths.project_saved_dir(), "S_YardBlast.wav"))
    rng = random.Random(787)
    samples = array.array("h")
    low = 0.
    phase = 0.
    for i in range(72000):
        t = i/48000.
        noise = rng.uniform(-1, 1)
        low += (noise-low)*(.035+.26*math.exp(-19*t))
        phase += math.tau*(46+94*math.exp(-20*t))/48000
        boom = .68*math.sin(phase)*math.exp(-6.5*t)
        crack = noise*.89*math.exp(-38*t)
        tail = low*(1.5*math.exp(-2.9*t)+.42*math.exp(-32*abs(t-.17)))
        samples.append(int(27900*math.tanh(boom+crack+tail)*min(1,t*1450,(1.5-t)*9)))
    with wave.open(name, "wb") as f:
        f.setparams((1, 2, 48000, 0, "NONE", ""))
        f.writeframes(samples.tobytes())
    task = u.AssetImportTask()
    for key,value in dict(filename=name, destination_path=root, automated=True, save=True, replace_existing=False).items():
        task.set_editor_property(key,value)
    tools.import_asset_tasks([task])
    assert lib.does_asset_exist(path)
    return lib.load_asset(path)

def blueprint(name, parent, settings):
    path = root+"/"+name
    if lib.does_asset_exist(path):
        return lib.load_blueprint_class(path)
    factory = u.BlueprintFactory()
    factory.set_editor_property("parent_class",parent)
    bp = tools.create_asset(name,root,u.Blueprint,factory)
    u.BlueprintEditorLibrary.compile_blueprint(bp)
    cdo = u.get_default_object(bp.generated_class())
    for attr,value in settings.items():
        cdo.set_editor_property(attr,value)
    u.BlueprintEditorLibrary.compile_blueprint(bp)
    assert lib.save_loaded_asset(bp,False)
    return bp.generated_class()

flash = material("M_YardFlare",(36,9,.55))
dust = material("M_YardDust",(.135,.086,.052),True)
blast = sound()
grenade = blueprint("BP_YardGrenade",u.YardGrenade,dict(glow_material=flash,dust_material=dust,blast_sound=blast))
thrower = blueprint("BP_YardThrower",u.YardThrower,dict(grenade_class=grenade))
assert u.get_default_object(grenade).get_editor_property("blast_sound")
actor = actors.spawn_actor_from_class(thrower,u.Vector(-1300,0,0))
actor.set_actor_label("TY_GrenadeTest_G")
actor.set_folder_path("TestYard/00_Earth")
assert actor.get_editor_property("grenade_class") == grenade
assert len(actors.get_all_level_actors()) == len(before)+1
actors.set_selected_level_actors([])
assert levels.save_current_level()
u.log("Yard grenade ready: "+actor.get_path_name())