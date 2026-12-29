#include "Room.h"
#include "SpeakerCabinet.h"
#include "SpringTank.h"
#include "Swell.h"

#include <MakeASound/Files/FileStreams.h>
#include <MakeASound/Files/FlacWriter.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace IRGenerator
{
namespace
{
constexpr auto tightAmbience = RoomSettings {.seed = 2,
                                             .numChannels = 2,
                                             .seconds = 0.15,
                                             .decay = {0.16, 0.09},
                                             .preDelaySeconds = 0.0,
                                             .buildUpSeconds = 0.004,
                                             .lowestFrequency = 150.0,
                                             .highestFrequency = 12000.0,
                                             .reflections = {10, 0.03, 2.5}};

constexpr auto smallRoom = RoomSettings {.seed = 3,
                                         .numChannels = 1,
                                         .seconds = 0.4,
                                         .decay = {0.4, 0.2},
                                         .preDelaySeconds = 0.002,
                                         .buildUpSeconds = 0.008,
                                         .lowestFrequency = 100.0,
                                         .highestFrequency = 9000.0,
                                         .reflections = {12, 0.045, 3.0}};

constexpr auto woodenRoom = RoomSettings {.seed = 4,
                                          .numChannels = 2,
                                          .seconds = 0.7,
                                          .decay = {0.75, 0.22},
                                          .preDelaySeconds = 0.004,
                                          .buildUpSeconds = 0.02,
                                          .lowestFrequency = 70.0,
                                          .highestFrequency = 5000.0,
                                          .reflections = {14, 0.07, 5.0}};

constexpr auto brightPlate = RoomSettings {.seed = 7,
                                           .numChannels = 2,
                                           .seconds = 1.8,
                                           .decay = {1.9, 1.1},
                                           .preDelaySeconds = 0.0,
                                           .buildUpSeconds = 0.003,
                                           .lowestFrequency = 220.0,
                                           .highestFrequency = 16000.0,
                                           .reflections = {}};

constexpr auto chamber = RoomSettings {.seed = 8,
                                       .numChannels = 2,
                                       .seconds = 2.4,
                                       .decay = {2.5, 0.9},
                                       .preDelaySeconds = 0.008,
                                       .buildUpSeconds = 0.03,
                                       .lowestFrequency = 90.0,
                                       .highestFrequency = 8000.0,
                                       .reflections = {10, 0.06, 2.5}};

constexpr auto concertHall = RoomSettings {.seed = 9,
                                           .numChannels = 2,
                                           .seconds = 3.5,
                                           .decay = {3.6, 1.0},
                                           .preDelaySeconds = 0.025,
                                           .buildUpSeconds = 0.09,
                                           .lowestFrequency = 50.0,
                                           .highestFrequency = 7000.0,
                                           .reflections = {16, 0.11, 2.5}};

constexpr auto cathedral = RoomSettings {.seed = 10,
                                         .numChannels = 2,
                                         .seconds = 6.0,
                                         .decay = {6.2, 1.4},
                                         .preDelaySeconds = 0.04,
                                         .buildUpSeconds = 0.35,
                                         .lowestFrequency = 40.0,
                                         .highestFrequency = 3000.0,
                                         .reflections = {8, 0.2, 0.5}};

bool writeFlac(const Response& response, const std::string& path)
{
    constexpr auto fullScale = 32767.0;
    constexpr auto int16ToInt32 = 65536;

    auto samples = std::vector<std::vector<std::int32_t>> {};
    auto channels = std::vector<const std::int32_t*> {};

    for (auto& channel: response)
    {
        auto& converted = samples.emplace_back();

        for (auto sample: channel)
            converted.push_back(
                static_cast<std::int32_t>(std::lround(sample * fullScale))
                * int16ToInt32);
    }

    for (auto& channel: samples)
        channels.push_back(channel.data());

    auto sink = MakeASound::Files::FileSink {path};
    auto writer = MakeASound::Files::FlacWriter {};
    auto options = MakeASound::Files::FlacWriterOptions {
        .sampleRate = sampleRate,
        .numChannels = static_cast<int>(channels.size()),
        .bitDepth = MakeASound::Files::BitDepth::pcm16,
        .compressionLevel = 8};

    return sink.isOpen() && writer.open(sink, options)
           && writer.writeInt32(channels.data(), static_cast<int>(samples[0].size()))
           && writer.finish() && sink.close();
}

bool writeAll(const std::string& folder)
{
    struct Entry
    {
        const char* name;
        Response response;
    };

    for (auto& [name, response]: {Entry {"SpeakerCabinet", makeSpeakerCabinet()},
                                  Entry {"TightAmbience", makeRoom(tightAmbience)},
                                  Entry {"SmallRoom", makeRoom(smallRoom)},
                                  Entry {"WoodenRoom", makeRoom(woodenRoom)},
                                  Entry {"SpringTank", makeSpringTank()},
                                  Entry {"ReverseSwell", makeReverseSwell()},
                                  Entry {"BrightPlate", makeRoom(brightPlate)},
                                  Entry {"Chamber", makeRoom(chamber)},
                                  Entry {"ConcertHall", makeRoom(concertHall)},
                                  Entry {"Cathedral", makeRoom(cathedral)}})
    {
        auto path = folder + "/" + name + ".flac";

        if (!writeFlac(response, path))
        {
            std::fprintf(stderr, "Could not write %s\n", path.c_str());
            return false;
        }

        std::printf("%s\n", path.c_str());
    }

    return true;
}
} // namespace
} // namespace IRGenerator

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        std::fprintf(stderr, "Usage: IRGenerator <existing output folder>\n");
        return EXIT_FAILURE;
    }

    return IRGenerator::writeAll(argv[1]) ? EXIT_SUCCESS : EXIT_FAILURE;
}
