#include "AudioManager.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <utility>

namespace hackathon {

namespace {
constexpr std::size_t kMaxSimultaneousSfxStreams = 16;
constexpr int kMixerSfxTrackCount = 12;

std::string toLowerExtension(const std::filesystem::path& path) {
    std::string ext = path.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return ext;
}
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

    // SDL_mixer handles the streaming/looping background music (MP3 and friends).
    if (MIX_Init()) {
        mixerInitialized_ = true;
        mixer_ = MIX_CreateMixerDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, nullptr);
        if (mixer_ == nullptr) {
            std::fprintf(stderr,
                         "[AudioManager] Warning: MIX_CreateMixerDevice failed: %s\n",
                         SDL_GetError());
            MIX_Quit();
            mixerInitialized_ = false;
        } else {
            musicTrack_ = MIX_CreateTrack(mixer_);
            if (musicTrack_ == nullptr) {
                std::fprintf(stderr,
                             "[AudioManager] Warning: MIX_CreateTrack failed: %s\n",
                             SDL_GetError());
            }
            overlayTrack_ = MIX_CreateTrack(mixer_);
            if (overlayTrack_ == nullptr) {
                std::fprintf(stderr,
                             "[AudioManager] Warning: MIX_CreateTrack (overlay) failed: %s\n",
                             SDL_GetError());
            }
            for (int i = 0; i < kMixerSfxTrackCount; ++i) {
                if (MIX_Track* track = MIX_CreateTrack(mixer_)) {
                    mixerSfxTracks_.push_back(track);
                }
            }
        }
    } else {
        std::fprintf(stderr,
                     "[AudioManager] Warning: MIX_Init failed: %s\n",
                     SDL_GetError());
    }

    return true;
}

void AudioManager::shutdown() {
    if (overlayTrack_ != nullptr) {
        MIX_DestroyTrack(overlayTrack_);
        overlayTrack_ = nullptr;
    }
    activeOverlayKey_.clear();
    mainMusicPaused_ = false;
    if (musicTrack_ != nullptr) {
        MIX_DestroyTrack(musicTrack_);
        musicTrack_ = nullptr;
    }
    if (mixer_ != nullptr) {
        for (MIX_Track* track : mixerSfxTracks_) {
            if (track != nullptr) {
                MIX_DestroyTrack(track);
            }
        }
        mixerSfxTracks_.clear();
        MIX_DestroyMixer(mixer_);
        mixer_ = nullptr;
    }
    for (auto& [key, audio] : musicClips_) {
        (void)key;
        if (audio != nullptr) {
            MIX_DestroyAudio(audio);
        }
    }
    musicClips_.clear();
    for (auto& [key, audio] : mixerSfxClips_) {
        (void)key;
        if (audio != nullptr) {
            MIX_DestroyAudio(audio);
        }
    }
    mixerSfxClips_.clear();
    nextMixerSfxTrack_ = 0;
    activeMusicKey_.clear();
    if (mixerInitialized_) {
        MIX_Quit();
        mixerInitialized_ = false;
    }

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
    const std::filesystem::path fsPath(u8Path);
    std::error_code ec;
    if (!std::filesystem::exists(fsPath, ec)) {
        if (missingLoggedKeys_.insert(key).second) {
            std::printf("[AudioManager] Optional sound '%s' (%s) missing; sound muted.\n",
                        key.c_str(), path.c_str());
        }
        return;
    }

    if (toLowerExtension(fsPath) != ".wav") {
        // Compressed SFX (MP3/OGG/FLAC) are decoded by SDL_mixer.
        if (mixer_ == nullptr) {
            return;
        }
        MIX_Audio* audio = MIX_LoadAudio(mixer_, path.c_str(), true);
        if (audio == nullptr) {
            if (missingLoggedKeys_.insert(key).second) {
                std::fprintf(stderr,
                             "[AudioManager] Warning: Failed to load sound '%s' (%s): %s\n",
                             key.c_str(), path.c_str(), SDL_GetError());
            }
            return;
        }
        if (const auto existing = mixerSfxClips_.find(key);
            existing != mixerSfxClips_.end()) {
            if (existing->second != nullptr) {
                MIX_DestroyAudio(existing->second);
            }
            existing->second = audio;
        } else {
            mixerSfxClips_.emplace(key, audio);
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

float AudioManager::soundDurationSeconds(const std::string& key) const {
    const auto it = clips_.find(key);
    if (it == clips_.end() || it->second.length == 0) {
        return 0.0f;
    }
    const SDL_AudioSpec& spec = it->second.spec;
    const int bytesPerSample = SDL_AUDIO_BITSIZE(spec.format) / 8;
    if (spec.freq <= 0 || spec.channels <= 0 || bytesPerSample <= 0) {
        return 0.0f;
    }
    const float bytesPerSecond = static_cast<float>(spec.freq) *
                                 static_cast<float>(spec.channels) *
                                 static_cast<float>(bytesPerSample);
    if (bytesPerSecond <= 0.0f) {
        return 0.0f;
    }
    return static_cast<float>(it->second.length) / bytesPerSecond;
}

void AudioManager::loadMusic(const std::string& key, const std::string& path) {
    if (key.empty() || path.empty() || mixer_ == nullptr) {
        return;
    }

    const std::u8string u8Path(reinterpret_cast<const char8_t*>(path.data()), path.size());
    std::error_code ec;
    if (!std::filesystem::exists(std::filesystem::path(u8Path), ec)) {
        if (missingLoggedKeys_.insert(key).second) {
            std::printf("[AudioManager] Optional music '%s' (%s) missing; music muted.\n",
                        key.c_str(), path.c_str());
        }
        return;
    }

    MIX_Audio* audio = MIX_LoadAudio(mixer_, path.c_str(), false);
    if (audio == nullptr) {
        if (missingLoggedKeys_.insert(key).second) {
            std::fprintf(stderr,
                         "[AudioManager] Warning: Failed to load music '%s' (%s): %s\n",
                         key.c_str(), path.c_str(), SDL_GetError());
        }
        return;
    }

    if (const auto existing = musicClips_.find(key); existing != musicClips_.end()) {
        if (existing->second != nullptr) {
            MIX_DestroyAudio(existing->second);
        }
        existing->second = audio;
    } else {
        musicClips_.emplace(key, audio);
    }
}

void AudioManager::playMusic(const std::string& key, float volume) {
    if (mixer_ == nullptr || musicTrack_ == nullptr || key.empty()) {
        return;
    }

    const float clampedVolume = std::max(0.0f, volume);
    if (key == activeMusicKey_) {
        if (std::abs(clampedVolume - activeMusicVolume_) > 0.001f) {
            MIX_SetTrackGain(musicTrack_, clampedVolume);
            activeMusicVolume_ = clampedVolume;
        }
        return;
    }

    const auto it = musicClips_.find(key);
    if (it == musicClips_.end() || it->second == nullptr) {
        if (missingLoggedKeys_.insert(key).second) {
            std::printf("[AudioManager] Music '%s' not loaded; skipping playback.\n",
                        key.c_str());
        }
        return;
    }

    if (!MIX_SetTrackAudio(musicTrack_, it->second) ||
        !MIX_SetTrackGain(musicTrack_, clampedVolume)) {
        std::fprintf(stderr, "[AudioManager] Warning: Failed to configure music track: %s\n",
                     SDL_GetError());
        return;
    }

    // Loops have to be requested when playback starts (or afterwards); setting
    // them on an already-stopped track is ignored by SDL_mixer.
    SDL_PropertiesID options = SDL_CreateProperties();
    if (options != 0) {
        SDL_SetNumberProperty(options, MIX_PROP_PLAY_LOOPS_NUMBER, -1);
    }
    const bool started = MIX_PlayTrack(musicTrack_, options);
    if (options != 0) {
        SDL_DestroyProperties(options);
    }
    if (!started) {
        std::fprintf(stderr, "[AudioManager] Warning: Failed to start music '%s': %s\n",
                     key.c_str(), SDL_GetError());
        return;
    }
    MIX_SetTrackLoops(musicTrack_, -1);

    activeMusicKey_ = key;
    activeMusicVolume_ = clampedVolume;
}

void AudioManager::stopMusic() {
    if (overlayTrack_ != nullptr) {
        MIX_StopTrack(overlayTrack_, 0);
    }
    activeOverlayKey_.clear();
    mainMusicPaused_ = false;
    if (musicTrack_ != nullptr) {
        MIX_StopTrack(musicTrack_, 0);
    }
    activeMusicKey_.clear();
}

void AudioManager::playOverlayMusic(const std::string& key, float volume) {
    if (mixer_ == nullptr || overlayTrack_ == nullptr || key.empty()) {
        return;
    }

    const auto it = musicClips_.find(key);
    if (it == musicClips_.end() || it->second == nullptr) {
        if (missingLoggedKeys_.insert(key).second) {
            std::printf("[AudioManager] Music '%s' not loaded; skipping overlay.\n",
                        key.c_str());
        }
        return;
    }

    const float clampedVolume = std::max(0.0f, volume);

    // Freeze the current music where it is so it can be resumed seamlessly when
    // the overlay ends.
    if (!mainMusicPaused_ && musicTrack_ != nullptr &&
        MIX_TrackPlaying(musicTrack_)) {
        MIX_PauseTrack(musicTrack_);
        mainMusicPaused_ = true;
    }

    if (key == activeOverlayKey_) {
        if (std::abs(clampedVolume - activeOverlayVolume_) > 0.001f) {
            MIX_SetTrackGain(overlayTrack_, clampedVolume);
            activeOverlayVolume_ = clampedVolume;
        }
        return;
    }

    if (!MIX_SetTrackAudio(overlayTrack_, it->second) ||
        !MIX_SetTrackGain(overlayTrack_, clampedVolume)) {
        std::fprintf(stderr,
                     "[AudioManager] Warning: Failed to configure overlay music: %s\n",
                     SDL_GetError());
        return;
    }

    SDL_PropertiesID options = SDL_CreateProperties();
    if (options != 0) {
        SDL_SetNumberProperty(options, MIX_PROP_PLAY_LOOPS_NUMBER, -1);
    }
    const bool started = MIX_PlayTrack(overlayTrack_, options);
    if (options != 0) {
        SDL_DestroyProperties(options);
    }
    if (!started) {
        std::fprintf(stderr, "[AudioManager] Warning: Failed to start overlay music '%s': %s\n",
                     key.c_str(), SDL_GetError());
        return;
    }
    MIX_SetTrackLoops(overlayTrack_, -1);

    activeOverlayKey_ = key;
    activeOverlayVolume_ = clampedVolume;
}

void AudioManager::stopOverlayMusic() {
    if (!activeOverlayKey_.empty() && overlayTrack_ != nullptr) {
        MIX_StopTrack(overlayTrack_, 0);
    }
    activeOverlayKey_.clear();

    if (mainMusicPaused_ && musicTrack_ != nullptr) {
        MIX_ResumeTrack(musicTrack_);
        mainMusicPaused_ = false;
    }
}

void AudioManager::playSfx(const std::string& key, float volume) {
    if (const auto mixIt = mixerSfxClips_.find(key); mixIt != mixerSfxClips_.end()) {
        playMixerSfx(mixIt->second, volume);
        return;
    }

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

void AudioManager::playMixerSfx(MIX_Audio* audio, float volume) {
    if (mixer_ == nullptr || audio == nullptr || mixerSfxTracks_.empty()) {
        return;
    }

    MIX_Track* track = nullptr;
    for (MIX_Track* candidate : mixerSfxTracks_) {
        if (candidate != nullptr && !MIX_TrackPlaying(candidate)) {
            track = candidate;
            break;
        }
    }
    if (track == nullptr) {
        track = mixerSfxTracks_[nextMixerSfxTrack_ % mixerSfxTracks_.size()];
        nextMixerSfxTrack_ = (nextMixerSfxTrack_ + 1) % mixerSfxTracks_.size();
        if (track == nullptr) {
            return;
        }
        MIX_StopTrack(track, 0);
    }

    if (!MIX_SetTrackAudio(track, audio) ||
        !MIX_SetTrackGain(track, std::max(0.0f, volume))) {
        return;
    }
    MIX_PlayTrack(track, 0);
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
