#include <Game/Editor/MaterialEdits.h>
#include <cassert>
#include <chrono>
#include <iostream>

int main() try
{
    using namespace dx3d;
    namespace fs = std::filesystem;
    AssetManagerDesc desc{};
    desc.graphicsDevice = std::make_shared<GraphicsDevice>(GraphicsDeviceDesc{});
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = fs::current_path() / "Intermediate" / ("dx3d-material-" + std::to_string(id));
    if (!fs::create_directory(dir)) return 1;

    desc.assetsRoot = dir / "Models";
    fs::create_directory(desc.assetsRoot);
    AssetManager assets(desc);
    MaterialEdits edits;
    std::shared_ptr<Material> selected;
    edits.saveCopy(assets, selected, "Original");
    auto other = assets.getSurface("Original.mat.json");
    assert(selected == other);
    fs::create_directory(dir / "Textures");
    for (const auto* name : {"Verdant.png", "Verdant-roughness.png"})
        fs::copy_file(fs::path("DX3D/Assets/Textures") / name, dir / "Textures" / name);
    using Map = MaterialEdits::Map;
    edits.setMap(assets, selected, Map::Color, "Verdant.png");
    assert(other->diffuseTexture && other->diffuseTexture == assets.getTexture("../Textures/Verdant.png"));
    edits.revert(*selected);
    assert(!selected->diffuseTexture && selected->diffuseTexturePath.empty());
    edits.setMap(assets, selected, Map::Color, "Verdant.png");
    edits.setMap(assets, selected, Map::Roughness, "Verdant-roughness.png");
    D3D11_SHADER_RESOURCE_VIEW_DESC view{};
    selected->diffuseTexture->getSRV()->GetDesc(&view);
    assert(view.Texture2D.MipLevels == 12);
    SurfaceControls draft(*selected);
    draft.unlit = true;
    draft.star = true;
    draft.smoothSphere = true;
    draft.atmosphere = 0.6f;
    draft.atmosphereWidth = 0.08f;
    draft.atmosphereColor = {0.2f, 0.5f, 0.7f};
    draft.glow = 1.2f;
    draft.glowWidth = 1.5f;
    draft.color = {0.8f, 0.2f, 0.1f};
    draft.emission = 2;
    edits.preview(selected, draft);
    draft.emission = 3;
    edits.preview(selected, draft);
    assert(other->emission == 3 && edits.dirty(*other));
    try { edits.saveCopy(assets, selected, "Original"); assert(false); }
    catch (const std::runtime_error&) {}
    assert(selected == other && edits.dirty(*other));
    edits.saveCopy(assets, selected, "Copy");
    assert(selected != other && other->emission == 0 && !other->unlit && !edits.dirty(*other));
    assert(!other->diffuseTexture && !other->roughnessTexture);
    assert(!other->star && selected->star);
    assert(selected->emission == 3 && selected->unlit);

    draft.emission = 7;
    edits.preview(selected, draft);
    edits.revert(*selected);
    assert(selected->emission == 3);
    edits.preview(selected, draft);
    edits.save(assets, *selected);
    assert(!edits.dirty(*selected));
    draft.emission = 100;
    edits.preview(selected, draft);
    try { edits.save(assets, *selected); assert(false); }
    catch (const std::runtime_error&) {}
    assert(edits.dirty(*selected));
    edits.revert(*selected);
    AssetManager fresh(desc);
    const auto copy = fresh.getSurface("Copy.mat.json");
    assert(copy->unlit && copy->emission == 7 && copy->diffuseColor.x == 0.8f);
    assert(copy->star && copy->glow == 1.2f && copy->glowWidth == 1.5f);
    assert(copy->diffuseTexture && copy->roughnessTexture);
    assert(other->atmosphere == 0 && copy->atmosphere == 0.6f);
    assert(copy->atmosphereWidth == 0.08f && copy->atmosphereColor.z == 0.7f);
    assert(copy->roughnessTexturePath == "../Textures/Verdant-roughness.png");
    auto secondStar = selected;
    edits.switchOnCopy(assets, selected, "Local", false);
    assert(!selected->star && secondStar->star && selected != secondStar);
    assert(selected->smoothSphere && !other->smoothSphere);
    assert(!fresh.getSurface("Local.mat.json")->star);
    edits.setMap(assets, selected, Map::Color, "");
    edits.setMap(assets, selected, Map::Roughness, "");
    edits.save(assets, *selected);
    AssetManager cleared(desc);
    auto saved = cleared.getSurface("Local.mat.json");
    assert(!saved->diffuseTexture && !saved->roughnessTexture);
    assert(selected->glow == secondStar->glow);
    assert(!fresh.getSurface("Original.mat.json")->unlit);
    fs::remove(dir / "Materials/Original.mat.json");
    fs::remove(dir / "Materials/Copy.mat.json");
    fs::remove(dir / "Materials/Local.mat.json");
    fs::remove(dir / "Materials");
    fs::remove(dir / "Textures/Verdant.png");
    fs::remove(dir / "Textures/Verdant-roughness.png");
    fs::remove(dir / "Textures");
    fs::remove(desc.assetsRoot);
    fs::remove(dir);
    std::cout << "Shared preview, copy, revert, validation, save and reload passed.\n";
}
catch (const std::exception& e)
{
    std::cerr << e.what() << '\n';
    return 1;
}
