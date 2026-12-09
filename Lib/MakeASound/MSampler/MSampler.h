#pragma once

// MSampler, the optional sample-playback library: decoded samples, freed on the
// message thread (MessageThreadPtr.h), loading them from WAV, AIFF or (with
// MAKEASOUND_BUILD_OGG_VORBIS) Ogg Vorbis bytes, and a
// Mixer that plays music and one-shot sounds. Built on the core and
// MakeASoundFiles, with eacp-core linked privately for the message thread.
//
// Player.h, the Mixer on the default output device, is left out of this umbrella:
// it needs the device library, and lives in its own target (MSamplerPlayer).

#include "../MakeASoundCore.h"
#include "MessageThreadPtr.h"
#include "Sample.h"
#include "SampleLoading.h"
#include "SampleVoice.h"
#include "Mixer.h"
