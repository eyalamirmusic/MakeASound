#include "VisualizerPlugin.h"

namespace MakeASound
{

ModuleDescription describeModule()
{
    auto module = ModuleDescription {};
    module.vendor = "MakeASound";
    module.manufacturerCode = "MkAS";
    module.plugins.add(
        {.name = "Visualizer",
         .category = Category::Effect,
         .pluginCode = "Vizr",
         .create = []
         { return EA::makeOwned<MakeASoundExamples::VisualizerPlugin>(); }});
    return module;
}

} // namespace MakeASound
