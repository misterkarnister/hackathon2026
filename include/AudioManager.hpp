#pragma once

#include <SDL3/SDL_audio.h>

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
    void playSfx(const std::string& key, float volume = 1.0f);
    void playAmbient(const std::string& key, float volume = 0.35f);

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
};

} // namespace hackathon
