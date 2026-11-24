// Copyright (C) 2020-2021 Sami Väisänen
// Copyright (C) 2020-2021 Ensisoft http://www.ensisoft.com
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.

#pragma once

#include "config.h"

#include <memory>
#include <queue> // priority_queue
#include <chrono>

#include "audio/fwd.h"
#include "audio/format.h"
#include "audio/element.h"
#include "audio/player.h"

namespace engine
{
    class ClassLibrary;

    // this is in the namespace scope since it might move to
    // a separate file since scripting interface requires this.
    struct AudioEvent {
        enum class Type {
            TrackDone
        };
        std::string source;
        std::string track;
        Type type = Type::TrackDone;
    };

    // AudioEngine is the audio part of the game engine. Currently it
    // provides 2 audio streams for the game to use:
    // a music stream and an FX (effect) stream. Both streams can be
    // controlled independently and can support an arbitrary number of
    // mixer sources.
    class AudioEngine
    {
    public:
        // The possible effect.
        enum class Effect {
            // Ramp up the stream gain from 0.0f to 1.0f
            FadeIn,
            // Ramp down the stream gain from 1.0f to 0.0f
            FadeOut
        };
        using GraphHandle = std::shared_ptr<const audio::GraphClass>;

        AudioEngine(const std::string& name);
       ~AudioEngine();

        inline void EnableCaching(bool on_off) noexcept
        { mEnableCaching = on_off; }
        inline void SetLoader(const audio::Loader* loader) noexcept
        { mLoader = loader; }
        inline void SetFormat(const audio::Format& format) noexcept
        { mFormat = format; }
        inline void SetClassLibrary(const ClassLibrary* library) noexcept
        { mClassLib = library; }
        inline void SetBufferSize(unsigned milliseconds) noexcept
        { mBufferSize = milliseconds; }
        inline const ClassLibrary* GetClassLibrary() const noexcept
        { return mClassLib; }
        inline const audio::Loader* GetLoader() const noexcept
        { return mLoader; }
        inline void EnableEffects(bool on_off) noexcept
        { mEnableEffects = on_off; }
        inline bool IsCachingEnabled() const noexcept
        { return mEnableCaching; }

        // Start the audio engine. You must call this before calling any
        // actual playback functions.
        void Start();
        // Pause current audio streams.
        void SetDebugPause(bool on_off);
        // Add a new audio graph for music playback.
        // The audio graph is initially only prepared and sent to the audio
        // player but set to paused state. In order to begin playing the track
        // ResumeMusic must be called separately.
        // Returns false if the music graph could not be loaded.
        bool PrepareMusicGraph(const GraphHandle& graph);
        // Similar to PrepareMusicGraph except that also schedules a command
        // to start the music playback after 'when' milliseconds elapses.
        // Returns false if the music graph could not be loaded.
        bool PlayMusic(const GraphHandle& graph, unsigned when = 0);
        // Schedule a command to start playing the named music track that
        // has previously been paused after 'when' milliseconds elapses.
        void ResumeMusic(const std::string& track, unsigned when = 0);
        // Schedule a command to pause the named music track after 'when' milliseconds elapses.
        // Note that this will not remove the music track from the mixer.
        void PauseMusic(const std::string& track, unsigned when = 0);
        // Kill and remove the named music track from the music mixer.
        void KillMusic(const std::string& track, unsigned when = 0);
        // Kill all currently playing music tracks.
        void KillAllMusic(unsigned when = 0);
        // Cancel any pending commands on a music track to play/pause/kill.
        void CancelMusicCmds(const std::string& track);

        // Set an effect on the music tracks audio graph. The effect will take place
        // immediately when the audio is playing.
        void SetMusicEffect(const std::string& track, unsigned duration, Effect effect);
        // Adjust the gain (volume) on the music stream. There's no strict range
        // for the gain value, but you likely want to keep this around (0.0f, 1.0f)
        void SetMusicGain(float gain);
        // Schedule a sound effect for playback after 'when' milliseconds elapse.
        // Returns false if the audio effect could not be loaded.
        // Note that sound effects are identified by the name of their audio graph
        // so starting an effect again while the previous one is still playing
        // replaces (cuts off) the previous one. Use PlayOneShot when the same effect
        // needs to be able to overlap with itself.
        bool PlaySoundEffect(const GraphHandle& graph, unsigned when = 0);
        // Fire and forget a sound effect. Every call starts a new independent
        // instance of the effect that is given a unique name (the name of the
        // audio graph followed by a unique running number) so that any number of
        // instances of the same effect can play at the same time without replacing
        // each other. The playback starts after 'when' milliseconds elapse.
        // Returns the unique name of the instance which can be given to
        // KillSoundEffect to stop that instance and which is also the track name
        // in the audio events about the instance. The return value can be
        // ignored. Returns an empty string if the audio effect could not be loaded.
        std::string PlayOneShot(const GraphHandle& graph, unsigned when = 0);
        // Adjust the gain (volume) on the effects stream. There's no strict range
        // for the gain value, but you likely want to keep this around (0.0f, 1.0f)
        void SetSoundEffectGain(float gain);
        // Kill all currently playing sound effects.
        void KillAllSoundEffects(unsigned when);

        void KillSoundEffect(const std::string& track, unsigned when);

        using AudioEventQueue = std::vector<AudioEvent>;
        // Tick the audio engine/player and optionally receive a list of
        // audio events that have happened.
        void Update(AudioEventQueue* events = nullptr);

        void SetAudioThreadTraceWriter(base::TraceWriter* writer);
        void EnableAudioThreadTrace(bool on_off);
    private:
        void OnAudioPlayerEvent(const audio::Player::SourceCompleteEvent& event, AudioEventQueue* events);
        void OnAudioPlayerEvent(const audio::Player::SourceEventEvent& event, AudioEventQueue* events);
        bool StartSoundEffect(const GraphHandle& graph, const std::string& name, unsigned when);
    private:
        class AudioBuffer;
        const audio::Loader* mLoader = nullptr;
        const ClassLibrary* mClassLib = nullptr;
        const std::string mName;
        audio::Format mFormat;
        // approximate default audio buffer size in milliseconds.
        unsigned mBufferSize = 20;
        // the audio player.
        std::unique_ptr<audio::Player> mPlayer;
        // Id of the effect audio graph in the audio player.
        std::size_t mEffectGraphId = 0;
        // Id of the music audio graph in the audio player.
        std::size_t mMusicGraphId  = 0;
        // Id of the single (combined effect+music) audio graph
        std::size_t mAudioGraphId = 0;
        // Counter to generate unique element names for effect graphs
        std::size_t mEffectCounter = 0;
        bool mEnableMusic = true;
        bool mEnableEffects = true;
        bool mEnableCaching = false;
    };

} // namespace
