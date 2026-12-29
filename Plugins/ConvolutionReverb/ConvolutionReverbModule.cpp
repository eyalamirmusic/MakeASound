#include "ConvolutionReverbPlugin.h"

namespace MakeASound
{

ModuleDescription describeModule()
{
    auto module = ModuleDescription {};
    module.vendor = "MakeASound";
    module.manufacturerCode = "MkAS";
    module.plugins.add(
        {.name = "Convolution Reverb",
         .category = Category::Effect,
         .pluginCode = "CvRv",
         .create = []
         { return EA::makeOwned<MakeASoundExamples::ConvolutionReverbPlugin>(); }});
    return module;
}

} // namespace MakeASound
