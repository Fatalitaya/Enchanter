import os
import sys
import unreal as u
scripts=os.path.abspath(os.path.join(u.Paths.project_dir(),"Scripts"))
if scripts not in sys.path: sys.path.insert(0,scripts)
from SDMapCommon import lib,tools,root,props,actors,open_map,save_map
mel=u.MaterialEditingLibrary
path=root+"/Presets"
black=path+"/T_SD_Clear"
if not lib.does_asset_exist(black):
    tex=lib.duplicate_asset("/Engine/EngineResources/Black",black)
    props(tex,srgb=False)
    assert lib.save_loaded_asset(tex,False)
tex=lib.load_asset(black)
name="M_SD_Loam"
if not lib.does_asset_exist(path+"/"+name):
    mat=tools.create_asset(name,path,u.Material,u.MaterialFactoryNew())
    def color(x,y,r,g,b):
        return props(mel.create_material_expression(mat,u.MaterialExpressionConstant3Vector,x,y),constant=u.LinearColor(r,g,b,1))
    def mix(a,b,mask,channel,x,y):
        n=mel.create_material_expression(mat,u.MaterialExpressionLinearInterpolate,x,y)
        assert mel.connect_material_expressions(a,"",n,"A")
        assert mel.connect_material_expressions(b,"",n,"B")
        assert mel.connect_material_expressions(mask,channel,n,"Alpha")
        return n
    state=props(mel.create_material_expression(mat,u.MaterialExpressionTextureSampleParameter2D,-1150,300),
                texture=tex,parameter_name="SDState",sampler_type=u.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    soil=color(-1000,-330,.23,.148,.071)
    dark=color(-1000,-120,.057,.026,.013)
    rim=color(-600,60,.346,.239,.133)
    cut=mix(soil,dark,state,"R",-640,-280)
    result=mix(cut,rim,state,"G",-290,-200)
    assert mel.connect_material_property(result,"",u.MaterialProperty.MP_BASE_COLOR)
    mel.recompile_material(mat)
    assert lib.save_loaded_asset(mat,False)
mat=lib.load_asset(path+"/"+name)
profile=lib.load_asset(path+"/DA_SD_Loam")
props(profile,surface_material=mat)
assert lib.save_loaded_asset(profile,False)
report=[]
for level in ("SD_ProofGround","SD_AuthoringGround","SD_Landscape_SDWork"):
    where=open_map(level)
    for a in actors.get_all_level_actors():
        if isinstance(a,u.SDRegionHost):
            props(a,surface_material=mat)
        if isinstance(a,u.SDAuthoringVolume):
            result=a.bake_zone()
            assert result.startswith("OK"),result
            assert lib.save_loaded_asset(a.get_editor_property("output"),False)
    report.append(save_map(where))
report