#pragma once

#include "Sample.h"
#include "SampleVoice.h"
#include "../Audio/Processor.h"
#include "../Realtime/SPSCQueue.h"
#include "../Realtime/Smoother.h"

#include <atomic>
#include <cstdint>
#include <vector>

namespace MakeASound::MSampler
{

// When every sound voice is busy.
enum class VoiceStealing
{
    Oldest,
    None
};

struct MixerOptions
{
    // Clamped to 1..maxSoundVoices.
    int numSoundVoices = 8;
    VoiceStealing stealing = VoiceStealing::Oldest;
    float fadeSeconds = 0.005f;
    float volumeRampSeconds = 0.02f;
};

// Controlled from exactly one game thread; rendered on the audio thread.
class Mixer : public Processor
{
public:
    static constexpr int maxSoundVoices = 64;
    static constexpr int commandQueueSize = 256;

    explicit Mixer(const MixerOptions& optionsToUse = {});

    Mixer(const Mixer&) = delete;
    Mixer& operator=(const Mixer&) = delete;

    BusLayout getBusLayout() const override { return BusLayout::stereoOut(); }

    void prepare(const ProcessSpec& spec) override;

    // Voices keep playing.
    void reset() noexcept override;

    void process(ProcessContext& context) noexcept override;

    // Audio thread. Overwrites output.
    void render(Buffer& output) noexcept;

    // Control thread, from here to getSoundVolume(); false when the queue is full.
    bool playMusic(SamplePtr sample, bool loop = true);
    bool stopMusic();
    bool pauseMusic();
    bool resumeMusic();

    // True while paused.
    bool isMusicPlaying() const noexcept;
    bool isMusicPaused() const noexcept { return musicPaused; }

    // volume is a linear gain.
    bool play(SamplePtr sample, float volume = 1.f);

    bool stopAllSounds();
    bool stopAll();

    // Linear gains, >= 0. The getters return the target, not the current gain.
    bool setMasterVolume(float volume);
    bool setMusicVolume(float volume);
    bool setSoundVolume(float volume);
    float getMasterVolume() const noexcept { return masterVolume; }
    float getMusicVolume() const noexcept { return musicVolume; }
    float getSoundVolume() const noexcept { return soundVolume; }

    // Any thread. As of the last rendered block, fading voices excluded.
    int getNumActiveSounds() const noexcept
    {
        return activeSounds.load(std::memory_order_relaxed);
    }

    int getNumSoundVoices() const noexcept { return numSoundVoices; }

private:
    enum class CommandType : std::uint8_t
    {
        PlayMusic,
        StopMusic,
        PauseMusic,
        ResumeMusic,
        PlaySound,
        StopSounds,
        StopAll,
        MasterVolume,
        MusicVolume,
        SoundVolume
    };

    struct Command
    {
        CommandType type = CommandType::StopAll;
        SamplePtr sample;
        std::uint32_t serial = 0;
        float value = 1.f;
        bool loop = false;
    };

    struct Slot
    {
        SampleVoice voice;
        std::uint64_t order = 0;
        std::uint32_t serial = 0;
        bool music = false;
    };

    bool push(CommandType type, float value = 1.f);

    void applyCommands() noexcept;
    void startSound(Command& command) noexcept;
    void startSlot(Slot& slot, Command& command, bool music) noexcept;
    void moveToTail(Slot& slot) noexcept;
    void renderSlot(Slot& slot, Buffer& bus) noexcept;
    void renderChunk(Buffer& output) noexcept;

    MixerOptions options;
    int numSoundVoices = 8;

    std::uint32_t musicSerial = 0;
    bool musicPlaying = false;
    bool musicPaused = false;
    float masterVolume = 1.f;
    float musicVolume = 1.f;
    float soundVolume = 1.f;

    SPSCQueue<Command, commandQueueSize> commands;
    std::atomic<std::uint32_t> musicEndedSerial {0};
    std::atomic<int> activeSounds {0};

    Slot musicSlot;
    std::vector<Slot> soundSlots;
    std::vector<Slot> tails;
    std::uint64_t nextOrder = 0;
    double sampleRate = 0.0;
    int maxBlockSize = 0;
    int fadeSamples = 0;
    Smoother masterGain;
    Smoother musicGain;
    Smoother soundGain;
    Buffer musicBus;
    Buffer soundBus;
};

} // namespace MakeASound::MSampler
