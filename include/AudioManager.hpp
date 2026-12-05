#pragma once

#include <SDL3/SDL_audio.h>
#include <SDL3_mixer/SDL_mixer.h>

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace hackathon {

class AudioManager {
public:
    AudioManager() = default;
    ~AudioManager();

    AudioManager(const AudioManager&) = delete;
    AudioManager& operator=(const AudioManager&) = delete;

    bool init();
    void shutdown();
    void update();

    void loadSound(const std::string& key, const std::string& path);
    void loadMusic(const std::string& key, const std::string& path);
    void playSfx(const std::string& key, float volume = 1.0f);
    void playAmbient(const std::string& key, float volume = 0.35f);

    // Approximate playback length of a loaded sound (0 when unknown). Useful for
    // throttling cues so they do not overlap themselves.
    [[nodiscard]] float soundDurationSeconds(const std::string& key) const;

    // Starts looping music for the given key. Re-calling with the key that is
    // already playing only updates its volume, so it is safe to call every frame.
    void playMusic(const std::string& key, float volume = 0.45f);
    void stopMusic();
    [[nodiscard]] const std::string& activeMusicKey() const { return activeMusicKey_; }

    // Plays a looping track in place of the current music while pausing the main
    // track in position; stopOverlayMusic() resumes it exactly where it stopped.
    void playOverlayMusic(const std::string& key, float volume = 0.45f);
    void stopOverlayMusic();

private:
    struct SoundClip {
        SDL_AudioSpec spec{};
        Uint8* buffer = nullptr;
        Uint32 length = 0;
    };

    SDL_AudioDeviceID deviceId_ = 0;
    bool initialized_ = false;
    bool audioAvailable_ = false;

    std::unordered_map<std::string, SoundClip> clips_;
    std::unordered_set<std::string> missingLoggedKeys_;

    std::vector<SDL_AudioStream*> activeSfxStreams_;

    SDL_AudioStream* ambientStream_ = nullptr;
    std::string activeAmbientKey_;
    float ambientVolume_ = 0.35f;

    bool mixerInitialized_ = false;
    MIX_Mixer* mixer_ = nullptr;
    MIX_Track* musicTrack_ = nullptr;
    std::unordered_map<std::string, MIX_Audio*> musicClips_;
    std::string activeMusicKey_;
    float activeMusicVolume_ = 0.45f;

    // Secondary music track used to overlay a different loop (e.g. the hex altar
    // menu) without losing the position of the main track.
    MIX_Track* overlayTrack_ = nullptr;
    std::string activeOverlayKey_;
    float activeOverlayVolume_ = 0.45f;
    bool mainMusicPaused_ = false;

    // SFX decoded/streamed through SDL_mixer (MP3/OGG/FLAC...). WAV SFX keep
    // using the lightweight SDL audio-stream path above.
    std::unordered_map<std::string, MIX_Audio*> mixerSfxClips_;
    std::vector<MIX_Track*> mixerSfxTracks_;
    std::size_t nextMixerSfxTrack_ = 0;

    void playMixerSfx(MIX_Audio* audio, float volume);
};

} // namespace hackathon
