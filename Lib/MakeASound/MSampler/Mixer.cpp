#include "Mixer.h"
#include "../Realtime/ScopedNoDenormals.h"

#include <algorithm>
#include <cmath>

namespace MakeASound::MSampler
{

Mixer::Mixer(const MixerOptions& optionsToUse)
    : options(optionsToUse)
    , numSoundVoices(std::clamp(optionsToUse.numSoundVoices, 1, maxSoundVoices))
{
    options.numSoundVoices = numSoundVoices;

    soundSlots.resize(static_cast<std::size_t>(numSoundVoices));

    // Room for every voice to fade at once (a stopAll()) plus a replaced music.
    tails.resize(static_cast<std::size_t>(numSoundVoices) + 2);

    masterGain.reset(1.f);
    musicGain.reset(1.f);
    soundGain.reset(1.f);
}

// --- Control thread ----------------------------------------------------------

bool Mixer::push(CommandType type, float value)
{
    auto command = Command {};
    command.type = type;
    command.value = value;
    return commands.push(command);
}

bool Mixer::playMusic(SamplePtr sample, bool loop)
{
    if (sample == nullptr || sample->isEmpty())
        return false;

    auto command = Command {};
    command.type = CommandType::PlayMusic;
    command.sample = std::move(sample);
    command.serial = musicSerial + 1;
    command.loop = loop;

    if (!commands.push(command))
        return false;

    musicSerial = command.serial;
    musicPlaying = true;
    musicPaused = false;
    return true;
}

bool Mixer::stopMusic()
{
    if (!push(CommandType::StopMusic))
        return false;

    musicPlaying = false;
    musicPaused = false;
    return true;
}

bool Mixer::pauseMusic()
{
    if (!isMusicPlaying() || !push(CommandType::PauseMusic))
        return false;

    musicPaused = true;
    return true;
}

bool Mixer::resumeMusic()
{
    if (!isMusicPlaying() || !push(CommandType::ResumeMusic))
        return false;

    musicPaused = false;
    return true;
}

bool Mixer::isMusicPlaying() const noexcept
{
    return musicPlaying
           && musicEndedSerial.load(std::memory_order_acquire) != musicSerial;
}

bool Mixer::play(SamplePtr sample, float volume)
{
    if (sample == nullptr || sample->isEmpty())
        return false;

    auto command = Command {};
    command.type = CommandType::PlaySound;
    command.sample = std::move(sample);
    command.value = std::max(0.f, volume);
    return commands.push(command);
}

bool Mixer::stopAllSounds()
{
    return push(CommandType::StopSounds);
}

bool Mixer::stopAll()
{
    if (!push(CommandType::StopAll))
        return false;

    musicPlaying = false;
    musicPaused = false;
    return true;
}

bool Mixer::setMasterVolume(float volume)
{
    volume = std::max(0.f, volume);

    if (!push(CommandType::MasterVolume, volume))
        return false;

    masterVolume = volume;
    return true;
}

bool Mixer::setMusicVolume(float volume)
{
    volume = std::max(0.f, volume);

    if (!push(CommandType::MusicVolume, volume))
        return false;

    musicVolume = volume;
    return true;
}

bool Mixer::setSoundVolume(float volume)
{
    volume = std::max(0.f, volume);

    if (!push(CommandType::SoundVolume, volume))
        return false;

    soundVolume = volume;
    return true;
}

// --- Host thread -------------------------------------------------------------

void Mixer::prepare(const ProcessSpec& spec)
{
    sampleRate = spec.sampleRate;
    maxBlockSize = std::max(1, spec.maxBlockSize);

    auto channels = spec.layout.getMainOutputChannels();

    if (channels <= 0)
        channels = 2;

    musicBus.setSize(channels, maxBlockSize);
    soundBus.setSize(channels, maxBlockSize);

    auto fade = static_cast<double>(options.fadeSeconds) * sampleRate;
    fadeSamples = fade > 0.0 ? static_cast<int>(std::lround(fade)) : 0;

    for (auto* gain: {&masterGain, &musicGain, &soundGain})
    {
        gain->setSampleRate(sampleRate > 0.0 ? sampleRate : 44100.0);
        gain->setRampTime(options.volumeRampSeconds);
        gain->reset(gain->getTarget());
    }

    musicSlot.voice.setDeviceRate(sampleRate);

    for (auto& slot: soundSlots)
        slot.voice.setDeviceRate(sampleRate);

    for (auto& slot: tails)
        slot.voice.setDeviceRate(sampleRate);
}

// --- Audio thread ------------------------------------------------------------

void Mixer::reset() noexcept
{
    for (auto* gain: {&masterGain, &musicGain, &soundGain})
        gain->reset(gain->getTarget());
}

void Mixer::process(ProcessContext& context) noexcept
{
    render(context.mainOutput());
}

void Mixer::render(Buffer& output) noexcept
{
    auto noDenormals = ScopedNoDenormals();

    if (sampleRate <= 0.0 || musicBus.isEmpty())
    {
        output.clear();
        return;
    }

    applyCommands();

    for (auto start = 0; start < output.getNumSamples(); start += maxBlockSize)
    {
        auto chunk = output.getSubBuffer(start, maxBlockSize);
        renderChunk(chunk);
    }

    auto busy = 0;

    for (const auto& slot: soundSlots)
        busy += slot.voice.isActive() ? 1 : 0;

    activeSounds.store(busy, std::memory_order_relaxed);
}

void Mixer::renderChunk(Buffer& output) noexcept
{
    output.clear();

    auto numSamples = output.getNumSamples();
    auto channels = std::min(output.getNumChannels(), musicBus.getNumChannels());

    // With no output channel the voices still advance, through one bus channel,
    // so time keeps moving and one-shots still end.
    auto busChannels = std::max(channels, 1);

    auto music = musicBus.getChannelSubset(0, busChannels).getSubBuffer(0, numSamples);
    auto sound = soundBus.getChannelSubset(0, busChannels).getSubBuffer(0, numSamples);
    music.clear();
    sound.clear();

    renderSlot(musicSlot, music);

    for (auto& slot: soundSlots)
        renderSlot(slot, sound);

    for (auto& slot: tails)
        renderSlot(slot, slot.music ? music : sound);

    musicGain.applyGain(music);
    soundGain.applyGain(sound);

    auto mixed = output.getChannelSubset(0, channels);
    mixed.addFrom(music);
    mixed.addFrom(sound);
    masterGain.applyGain(mixed);
}

void Mixer::renderSlot(Slot& slot, Buffer& bus) noexcept
{
    if (!slot.voice.isActive())
        return;

    // A voice that ends drops its sample here: never the last reference.
    if (!slot.voice.addTo(bus) && &slot == &musicSlot)
        musicEndedSerial.store(slot.serial, std::memory_order_release);
}

void Mixer::applyCommands() noexcept
{
    auto command = Command {};

    while (commands.pop(command))
    {
        switch (command.type)
        {
            case CommandType::PlayMusic:
                if (musicSlot.voice.isActive())
                    moveToTail(musicSlot);

                startSlot(musicSlot, command, true);
                break;

            case CommandType::StopMusic:
                if (musicSlot.voice.isActive())
                    moveToTail(musicSlot);
                break;

            case CommandType::PauseMusic:
                musicSlot.voice.pause(fadeSamples);
                break;

            case CommandType::ResumeMusic:
                musicSlot.voice.resume(fadeSamples);
                break;

            case CommandType::PlaySound:
                startSound(command);
                break;

            case CommandType::StopAll:
                if (musicSlot.voice.isActive())
                    moveToTail(musicSlot);

                [[fallthrough]];

            case CommandType::StopSounds:
                for (auto& slot: soundSlots)
                    if (slot.voice.isActive())
                        moveToTail(slot);
                break;

            case CommandType::MasterVolume:
                masterGain.setTarget(command.value);
                break;

            case CommandType::MusicVolume:
                musicGain.setTarget(command.value);
                break;

            case CommandType::SoundVolume:
                soundGain.setTarget(command.value);
                break;
        }

        // A dropped sound's sample goes here, never as the last reference.
        command.sample.reset();
    }
}

void Mixer::startSlot(Slot& slot, Command& command, bool music) noexcept
{
    slot.voice.start(
        std::move(command.sample), sampleRate, command.loop, command.value);
    slot.order = nextOrder++;
    slot.serial = command.serial;
    slot.music = music;
}

void Mixer::startSound(Command& command) noexcept
{
    auto target = std::find_if(soundSlots.begin(),
                               soundSlots.end(),
                               [](const Slot& slot) { return !slot.voice.isActive(); });

    if (target == soundSlots.end())
    {
        if (options.stealing == VoiceStealing::None)
            return;

        target = std::min_element(soundSlots.begin(),
                                  soundSlots.end(),
                                  [](const Slot& a, const Slot& b)
                                  { return a.order < b.order; });
        moveToTail(*target);
    }

    startSlot(*target, command, false);
}

void Mixer::moveToTail(Slot& slot) noexcept
{
    auto tail = std::find_if(tails.begin(),
                             tails.end(),
                             [](const Slot& candidate)
                             { return !candidate.voice.isActive(); });

    // Every tail still fading: the oldest is cut short.
    if (tail == tails.end())
        tail = std::min_element(tails.begin(),
                                tails.end(),
                                [](const Slot& a, const Slot& b)
                                { return a.order < b.order; });

    // A move: no reference count changes, and the old tail's sample (if any) is
    // dropped as a non-last reference.
    *tail = std::move(slot);
    tail->voice.stop(fadeSamples);
    slot.voice.clear();
}

} // namespace MakeASound::MSampler
