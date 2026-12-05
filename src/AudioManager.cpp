#include "AudioManager.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <utility>

namespace hackathon {

namespace {
constexpr std::size_t kMaxSimultaneousSfxStreams = 16;
} // namespace

AudioManager::~AudioManager() {
    shutdown();
}

bool AudioManager::init() {
    if (initialized_) {
        return true;
    }

    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        std::fprintf(stderr,
                     "[AudioManager] Warning: SDL_InitSubSystem(SDL_INIT_AUDIO) failed: %s\n",
                     SDL_GetError());
        initialized_ = true;
        audioAvailable_ = false;
        return true;
    }

    deviceId_ = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, nullptr);
    if (deviceId_ == 0) {
        std::fprintf(stderr,
                     "[AudioManager] Warning: No playback device available (%s); audio muted.\n",
                     SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        initialized_ = true;
        audioAvailable_ = false;
        return true;
    }

    audioAvailable_ = true;
    initialized_ = true;
    return true;
}

void AudioManager::shutdown() {
    if (ambientStream_ != nullptr) {
        SDL_DestroyAudioStream(ambientStream_);
        ambientStream_ = nullptr;
    }
    activeAmbientKey_.clear();

    for (SDL_AudioStream* stream : activeSfxStreams_) {
        if (stream != nullptr) {
            SDL_DestroyAudioStream(stream);
        }
    }
    activeSfxStreams_.clear();

    for (auto& [key, clip] : clips_) {
        if (clip.buffer != nullptr) {
            SDL_free(clip.buffer);
            clip.buffer = nullptr;
        }
    }
    clips_.clear();
    missingLoggedKeys_.clear();

    if (deviceId_ != 0) {
        SDL_CloseAudioDevice(deviceId_);
        deviceId_ = 0;
    }

    if (audioAvailable_) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        audioAvailable_ = false;
    }

    initialized_ = false;
}

void AudioManager::loadSound(const std::string& key, const std::string& path) {
    if (key.empty() || path.empty()) {
        return;
    }

    const std::u8string u8Path(reinterpret_cast<const char8_t*>(path.data()), path.size());
    std::error_code ec;
    if (!std::filesystem::exists(std::filesystem::path(u8Path), ec)) {
        if (missingLoggedKeys_.insert(key).second) {
            std::printf("[AudioManager] Optional WAV '%s' (%s) missing; sound muted.\n",
                        key.c_str(), path.c_str());
        }
        return;
    }

    SoundClip clip;
    if (!SDL_LoadWAV(path.c_str(), &clip.spec, &clip.buffer, &clip.length) ||
        clip.buffer == nullptr || clip.length == 0) {
        if (clip.buffer != nullptr) {
            SDL_free(clip.buffer);
        }
        if (missingLoggedKeys_.insert(key).second) {
            std::fprintf(stderr,
                         "[AudioManager] Warning: Failed to load WAV '%s' (%s): %s\n",
                         key.c_str(), path.c_str(), SDL_GetError());
        }
        return;
    }

    if (const auto existing = clips_.find(key); existing != clips_.end()) {
        if (existing->second.buffer != nullptr) {
            SDL_free(existing->second.buffer);
        }
        existing->second = clip;
    } else {
        clips_.emplace(key, clip);
    }
}

void AudioManager::playSfx(const std::string& key, float volume) {
    if (!audioAvailable_ || deviceId_ == 0) {
        return;
    }

    const auto it = clips_.find(key);
    if (it == clips_.end() || it->second.buffer == nullptr || it->second.length == 0) {
        if (missingLoggedKeys_.insert(key).second) {
            std::printf("[AudioManager] Sound '%s' not loaded; skipping playback.\n",
                        key.c_str());
        }
        return;
    }

    if (activeSfxStreams_.size() >= kMaxSimultaneousSfxStreams) {
        SDL_AudioStream* oldest = activeSfxStreams_.front();
        if (oldest != nullptr) {
            SDL_DestroyAudioStream(oldest);
        }
        activeSfxStreams_.erase(activeSfxStreams_.begin());
    }

    const SoundClip& clip = it->second;
    SDL_AudioStream* stream = SDL_CreateAudioStream(&clip.spec, nullptr);
    if (stream == nullptr) {
        return;
    }

    if (!SDL_BindAudioStream(deviceId_, stream)) {
        SDL_DestroyAudioStream(stream);
        return;
    }

    SDL_SetAudioStreamGain(stream, std::max(0.0f, volume));
    if (!SDL_PutAudioStreamData(stream, clip.buffer, static_cast<int>(clip.length))) {
        SDL_DestroyAudioStream(stream);
        return;
    }
    SDL_FlushAudioStream(stream);
    activeSfxStreams_.push_back(stream);
}

void AudioManager::playAmbient(const std::string& key, float volume) {
    activeAmbientKey_ = key;
    ambientVolume_ = std::max(0.0f, volume);

    if (ambientStream_ != nullptr) {
        SDL_DestroyAudioStream(ambientStream_);
        ambientStream_ = nullptr;
    }

    if (!audioAvailable_ || deviceId_ == 0) {
        return;
    }

    const auto it = clips_.find(key);
    if (it == clips_.end() || it->second.buffer == nullptr || it->second.length == 0) {
        if (missingLoggedKeys_.insert(key).second) {
            std::printf("[AudioManager] Ambient '%s' not loaded; ambient muted.\n",
                        key.c_str());
        }
        return;
    }

    const SoundClip& clip = it->second;
    ambientStream_ = SDL_CreateAudioStream(&clip.spec, nullptr);
    if (ambientStream_ == nullptr) {
        return;
    }

    if (!SDL_BindAudioStream(deviceId_, ambientStream_)) {
        SDL_DestroyAudioStream(ambientStream_);
        ambientStream_ = nullptr;
        return;
    }

    SDL_SetAudioStreamGain(ambientStream_, ambientVolume_);
    const int lenBytes = static_cast<int>(clip.length);
    SDL_PutAudioStreamData(ambientStream_, clip.buffer, lenBytes);
    SDL_PutAudioStreamData(ambientStream_, clip.buffer, lenBytes);
}

void AudioManager::update() {
    if (!audioAvailable_ || deviceId_ == 0) {
        return;
    }

    std::erase_if(activeSfxStreams_, [](SDL_AudioStream* stream) {
        if (stream == nullptr) {
            return true;
        }
        if (SDL_GetAudioStreamAvailable(stream) <= 0 &&
            SDL_GetAudioStreamQueued(stream) <= 0) {
            SDL_DestroyAudioStream(stream);
            return true;
        }
        return false;
    });

    if (ambientStream_ != nullptr && !activeAmbientKey_.empty()) {
        if (const auto it = clips_.find(activeAmbientKey_);
            it != clips_.end() && it->second.buffer != nullptr && it->second.length > 0) {
            const int clipBytes = static_cast<int>(it->second.length);
            if (SDL_GetAudioStreamQueued(ambientStream_) < clipBytes) {
                SDL_PutAudioStreamData(ambientStream_, it->second.buffer, clipBytes);
            }
        }
    }
}

} // namespace hackathon
