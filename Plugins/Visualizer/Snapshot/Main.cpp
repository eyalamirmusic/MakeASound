#include "HeadlessVisualizer.h"

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string>

namespace
{
int findScene(const std::string& name)
{
    for (auto index = 0; index < Visualizer::getNumScenes(); ++index)
        if (Visualizer::getScenes()[static_cast<std::size_t>(index)].name == name)
            return index;

    return -1;
}

int printUsage()
{
    std::puts("VisualizerSnapshot <scene> <file.png> [seconds of music = 4]"
              " [width = 960] [height = 540] [scale = 2]"
              " [seconds of silence after it = 0]");

    for (auto& scene: Visualizer::getScenes())
        std::printf("  %s\n", scene.name.c_str());

    return EXIT_FAILURE;
}

int writeSnapshot(int argc, char** argv)
{
    auto getNumber = [&](int index, double fallback)
    { return argc > index ? std::atof(argv[index]) : fallback; };

    auto scene = argc > 2 ? findScene(argv[1]) : -1;

    if (scene < 0)
        return printUsage();

    if (!eacp::GPU::Device::shared().isValid())
    {
        std::puts("No valid GPU");
        return EXIT_FAILURE;
    }

    auto visualizer =
        Visualizer::HeadlessVisualizer {scene,
                                        static_cast<int>(getNumber(4, 960)),
                                        static_cast<int>(getNumber(5, 540)),
                                        static_cast<float>(getNumber(6, 2))};
    auto image = visualizer.playMusic(getNumber(3, 4));

    if (auto silence = getNumber(7, 0); silence > 0)
        image = visualizer.playNothing(silence);

    image.save(argv[2]);
    return EXIT_SUCCESS;
}
} // namespace

int main(int argc, char** argv)
{
    try
    {
        return writeSnapshot(argc, argv);
    }
    catch (const std::exception& error)
    {
        std::puts(error.what());
        return EXIT_FAILURE;
    }
}
