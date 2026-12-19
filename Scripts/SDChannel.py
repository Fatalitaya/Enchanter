"""Run through SDMCP.py in an idle editor. Only the two sample asset packages are written."""
import unreal as u

def install_impact_channel():
    lib=u.EditorAssetLibrary
    base="/Game/StrataDestruction"
    folder=base+"/Presets"
    path=folder+"/NDC_SD_Impact"
    blueprint=lib.load_asset(base+"/BP_SD_Feedback")
    assert blueprint and blueprint.generated_class(), "Create BP_SD_Feedback first"
    defaults=u.get_default_object(blueprint.generated_class())
    previous=defaults.get_editor_property("event_channel")
    if previous:
        assert previous.get_path_name()==path+".NDC_SD_Impact", "Keeping custom channel assignment"
    if lib.does_asset_exist(path):
        channel=lib.load_asset(path)
    else:
        channel=u.AssetToolsHelpers.get_asset_tools().create_asset(
            "NDC_SD_Impact",folder,u.NiagaraDataChannelAsset,u.NiagaraDataChannelAssetFactoryNew())
    assert channel, "Unable to create Niagara Data Channel"
    result=u.SDChannelTools.setup_impact_channel(channel)
    assert result.startswith("OK"),result
    assert lib.save_loaded_asset(channel,False)
    if not previous:
        defaults.set_editor_property("event_channel",channel)
        u.BlueprintEditorLibrary.compile_blueprint(blueprint)
    assert lib.save_loaded_asset(blueprint,False)

install_impact_channel()
result=u.SDChannelTools.reload_impact_sample()
assert result.startswith("OK"),result
result
