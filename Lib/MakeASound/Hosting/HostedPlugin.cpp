#include "HostedPlugin.h"

#include <algorithm>
#include <vector>

namespace MakeASound::Hosting
{

HostedPlugin::HostedPlugin(PluginDescription descriptionToUse)
    : described(std::move(descriptionToUse))
{
}

void HostedPlugin::refreshParameterValue(int)
{
}

std::string HostedPlugin::saveControllerState()
{
    return {};
}

void HostedPlugin::loadControllerState(const std::string&)
{
}

int HostedPlugin::indexForControllerIndex(int32_t controllerIndex) const noexcept
{
    return controllerIndex >= 0 && controllerIndex < parameters().size()
               ? static_cast<int>(controllerIndex)
               : -1;
}

namespace
{
Vector<Bus>& sideOf(BusLayout& layout, bool isInput) noexcept
{
    return isInput ? layout.inputs : layout.outputs;
}

int mainBusOf(const Vector<Bus>& buses) noexcept
{
    for (auto i = 0; i < buses.size(); ++i)
        if (buses[i].isMain)
            return i;

    return -1;
}
} // namespace

Vector<int> HostedPlugin::supportedChannelCounts(bool isInput,
                                                 int bus,
                                                 int maxChannels) const
{
    auto current = getBusLayout();

    if (bus < 0 || bus >= sideOf(current, isInput).size())
        return {};

    auto counts = Vector<int>();

    for (auto count = 0; count <= std::max(0, maxChannels); ++count)
    {
        auto proposed = current;
        auto& target = sideOf(proposed, isInput)[bus];
        target.numChannels = count;

        auto accepted = acceptsLayout(proposed);

        // A main bus the plugin ties to the other side's: both move together.
        if (!accepted && target.isMain)
        {
            auto& other = sideOf(proposed, !isInput);

            if (auto main = mainBusOf(other);
                main >= 0 && other[main].numChannels != count)
            {
                other[main].numChannels = count;
                accepted = acceptsLayout(proposed);
            }
        }

        if (accepted)
            counts.add(count);
    }

    return counts;
}

Vector<BusLayout> HostedPlugin::supportedLayouts(int maxChannels) const
{
    const auto current = getBusLayout();
    auto layouts = Vector<BusLayout>();
    layouts.add(current);

    // Each bus's choices, inputs then outputs; the count it has now among them.
    auto choices = std::vector<std::vector<int>>();

    for (auto isInput: {true, false})
    {
        const auto& buses = isInput ? current.inputs : current.outputs;

        for (auto i = 0; i < buses.size(); ++i)
        {
            auto counts = supportedChannelCounts(isInput, i, maxChannels);
            auto bus = std::vector<int>(counts.begin(), counts.end());

            if (std::find(bus.begin(), bus.end(), buses[i].numChannels) == bus.end())
                bus.push_back(buses[i].numChannels);

            choices.push_back(std::move(bus));
        }
    }

    auto known = [&layouts](const BusLayout& proposed)
    {
        return std::any_of(layouts.begin(),
                           layouts.end(),
                           [&](const BusLayout& layout)
                           { return layout.acceptsExactly(proposed); });
    };

    // Every combination, as an odometer over the choices.
    auto positions = std::vector<size_t>(choices.size(), 0);

    for (auto probes = 0; probes < maxLayoutProbes; ++probes)
    {
        auto proposed = current;
        auto slot = size_t {0};

        for (auto isInput: {true, false})
            for (auto& bus: sideOf(proposed, isInput))
            {
                bus.numChannels = choices[slot][positions[slot]];
                ++slot;
            }

        if (!known(proposed) && acceptsLayout(proposed))
            layouts.add(proposed);

        auto digit = size_t {0};

        while (digit < positions.size()
               && ++positions[digit] == choices[digit].size())
            positions[digit++] = 0;

        if (digit == positions.size())
            break;
    }

    return layouts;
}

OwningPointer<Editor> HostedPlugin::createEditor()
{
    return editors ? editors(*this) : OwningPointer<Editor>();
}

void HostedPlugin::setEditorFactory(HostedEditorFactory factoryToUse)
{
    editors = std::move(factoryToUse);
}

bool HostedPlugin::takeParameterInfoChanged() noexcept
{
    return parameterInfoChanged.exchange(false, std::memory_order_acq_rel);
}

bool HostedPlugin::takeIoChanged() noexcept
{
    return ioChanged.exchange(false, std::memory_order_acq_rel);
}

bool HostedPlugin::takeLatencyChanged() noexcept
{
    return latencyChanged.exchange(false, std::memory_order_acq_rel);
}

void HostedPlugin::setFallbackPlayhead(const Playhead& playheadToUse) noexcept
{
    fallback = playheadToUse;
}

void HostedPlugin::raiseParameterInfoChanged() noexcept
{
    parameterInfoChanged.store(true, std::memory_order_release);
}

void HostedPlugin::raiseIoChanged() noexcept
{
    ioChanged.store(true, std::memory_order_release);
}

void HostedPlugin::raiseLatencyChanged() noexcept
{
    latencyChanged.store(true, std::memory_order_release);
}

int HostedPlugin::takeDroppedParameterChanges() noexcept
{
    return droppedParameterChanges.exchange(0, std::memory_order_acq_rel);
}

void HostedPlugin::countDroppedParameterChanges(int count) noexcept
{
    if (count > 0)
        droppedParameterChanges.fetch_add(count, std::memory_order_acq_rel);
}

Playhead HostedPlugin::playheadFor(const Playhead& supplied,
                                   int numSamples,
                                   double sampleRate) noexcept
{
    if (supplied.isValid)
        return supplied;

    auto playhead = fallback;
    playhead.isValid = true;
    playhead.sampleTime = fallbackSampleTime;

    // A tempo-synced delay or LFO needs a musical position even with no
    // transport: the samples so far at the fallback's tempo.
    playhead.ppqPosition = sampleRate > 0.0 ? static_cast<double>(fallbackSampleTime)
                                                  / sampleRate * playhead.bpm / 60.0
                                            : 0.0;

    if (playhead.isPlaying)
        fallbackSampleTime += numSamples;

    return playhead;
}

} // namespace MakeASound::Hosting
