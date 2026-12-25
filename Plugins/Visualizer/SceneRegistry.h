#pragma once

#include "Scene.h"

#include <span>
#include <string>

namespace Visualizer
{

struct SceneInfo
{
    std::string name;
    MakeASound::OwningPointer<Scene> (*create)();
};

// In the order of the plug-in's Visualizer parameter.
std::span<const SceneInfo> getScenes();
int getNumScenes();

MakeASound::Vector<std::string> getSceneNames();

} // namespace Visualizer
