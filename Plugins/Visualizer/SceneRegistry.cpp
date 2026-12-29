#include "SceneRegistry.h"

#include "Scenes/SpectrumScene.h"
#include "Scenes/TerrainScene.h"
#include "Scenes/RadialScene.h"
#include "Scenes/ParticlesScene.h"
#include "Scenes/LiquidScene.h"

namespace Visualizer
{

std::span<const SceneInfo> getScenes()
{
    static const SceneInfo scenes[] = {
        {"Spectrum", createSpectrumScene},
        {"Terrain", createTerrainScene},
        {"Radial", createRadialScene},
        {"Particles", createParticlesScene},
        {"Liquid", createLiquidScene},
    };

    return scenes;
}

int getNumScenes()
{
    return static_cast<int>(getScenes().size());
}

MakeASound::Vector<std::string> getSceneNames()
{
    auto names = MakeASound::Vector<std::string> {};

    for (auto& scene: getScenes())
        names.add(scene.name);

    return names;
}

} // namespace Visualizer
