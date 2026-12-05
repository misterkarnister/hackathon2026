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

    // Starts looping music for the given key. Re-calling with the key that is
    // already playing only updates its volume, so it is safe to call every frame.
    void playMusic(const std::string& key, float volume = 0.45f);
    void stopMusic();
    [[nodiscard]] const std::string& activeMusicKey() const { return activeMusicKey_; }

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
};

} // namespace hackathon
