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

// What a Mixer does when a sound is played with every sound voice busy.
enum class VoiceStealing
{
    // The voice that started longest ago is faded out (over fadeSeconds) and the
    // new sound takes its place. The default: the newest event is the one the
    // player just caused, so it is the one they expect to hear.
    Oldest,

    // The new sound is dropped; the playing ones carry on.
    None
};

struct MixerOptions
{
    // One-shot voices, clamped to 1..maxSoundVoices.
    int numSoundVoices = 8;
    VoiceStealing stealing = VoiceStealing::Oldest;

    // How long a stop, a steal, a pause and a resume fade for, so none clicks.
    float fadeSeconds = 0.005f;

    // How long a volume change glides for (Smoother ramp time).
    float volumeRampSeconds = 0.02f;
};

// Plays Samples for a game: one music voice (looping by default, pausable) and a
// pool of one-shot sound voices, each group with its own volume, under a master
// volume. Every volume change is smoothed and every stop is faded, so nothing
// zips or clicks. Samples at another rate than the output are resampled with
// linear interpolation; channels are mapped as SampleVoice describes (mono to
// both sides, stereo through, mono output summed).
//
// Two threads. The control thread (the game's: exactly one thread, since the
// command queue is single-producer) calls the public non-audio members; they
// queue a command and return at once, false when the queue is full. None of them
// allocates. The audio thread calls process() or render(), which applies the
// queued commands at the start of the block and never allocates, locks or frees.
//
// Sample lifetime: the command carries the SamplePtr itself and the voice keeps
// it while it plays. Every Sample comes from makeSample(), whose reaper holds the
// last reference (MessageThreadPtr.h), so when a voice ends on the audio thread
// its drop is only an atomic decrement, and the sample is freed on the message
// thread once neither the game nor a voice holds it. The caller may drop its own
// SamplePtr as soon as play() returns.
//
// prepare(), reset() and the destructor follow Processor's rules: never while
// process() can run.
class Mixer : public Processor
{
public:
    static constexpr int maxSoundVoices = 64;
    static constexpr int commandQueueSize = 256;

    explicit Mixer(const MixerOptions& optionsToUse = {});

    Mixer(const Mixer&) = delete;
    Mixer& operator=(const Mixer&) = delete;

    // Output only: stereo by default. Any output channel count is rendered.
    BusLayout getBusLayout() const override { return BusLayout::stereoOut(); }

    void prepare(const ProcessSpec& spec) override;

    // Snaps the volumes to their targets. Voices keep playing: a game's music
    // carries on across a device restart.
    void reset() noexcept override;

    // Renders into the main output.
    void process(ProcessContext& context) noexcept override;

    // Audio thread: applies the queued commands, then overwrites output with the
    // mix. A block longer than the prepared maxBlockSize is rendered in pieces;
    // output channels past the prepared count are silent. Before prepare(), the
    // output is cleared and the commands wait.
    void render(Buffer& output) noexcept;

    // --- Control thread ----------------------------------------------------------

    // Replaces the music (the old one fades out), from the start, unpaused.
    bool playMusic(SamplePtr sample, bool loop = true);
    bool stopMusic();
    bool pauseMusic();
    bool resumeMusic();

    // Music was played and has not been stopped or, for a one-shot, reached its
    // end (as the last rendered block saw). True while paused, as SDL_mixer's
    // Mix_PlayingMusic is.
    bool isMusicPlaying() const noexcept;
    bool isMusicPaused() const noexcept { return musicPaused; }

    // A one-shot sound at volume (linear gain, >= 0), on the first free voice;
    // see VoiceStealing for a full pool.
    bool play(SamplePtr sample, float volume = 1.f);

    // Fades out every sound voice, or every voice including the music.
    bool stopAllSounds();
    bool stopAll();

    // Linear gains, >= 0 (negative values are taken as 0). The getters return
    // what was last set, which the audio thread glides towards.
    bool setMasterVolume(float volume);
    bool setMusicVolume(float volume);
    bool setSoundVolume(float volume);
    float getMasterVolume() const noexcept { return masterVolume; }
    float getMusicVolume() const noexcept { return musicVolume; }
    float getSoundVolume() const noexcept { return soundVolume; }

    // Any thread. Sound voices busy at the end of the last rendered block (fading
    // ones not counted).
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

    // The queue moves a command out when it is popped, so a slot keeps no
    // reference to a sample once the audio thread has taken it.
    struct Command
    {
        CommandType type = CommandType::StopAll;
        SamplePtr sample;
        std::uint32_t serial = 0;
        float value = 1.f;
        bool loop = false;
    };

    // A voice, free while its voice is inactive.
    struct Slot
    {
        SampleVoice voice;
        std::uint64_t order = 0;
        std::uint32_t serial = 0;
        bool music = false;
    };

    // Control side.
    bool push(CommandType type, float value = 1.f);

    // Audio side.
    void applyCommands() noexcept;
    void startSound(Command& command) noexcept;
    void startSlot(Slot& slot, Command& command, bool music) noexcept;
    void moveToTail(Slot& slot) noexcept;
    void renderSlot(Slot& slot, Buffer& bus) noexcept;
    void renderChunk(Buffer& output) noexcept;

    MixerOptions options;
    int numSoundVoices = 8;

    // Control side. musicSerial numbers each playMusic(), so the audio thread can
    // say which music reached its end.
    std::uint32_t musicSerial = 0;
    bool musicPlaying = false;
    bool musicPaused = false;
    float masterVolume = 1.f;
    float musicVolume = 1.f;
    float soundVolume = 1.f;

    // Between the two.
    SPSCQueue<Command, commandQueueSize> commands;
    std::atomic<std::uint32_t> musicEndedSerial {0};
    std::atomic<int> activeSounds {0};

    // Audio side.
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
