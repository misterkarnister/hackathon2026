#pragma once

#include <SDL3/SDL_render.h>
#include <SDL3/SDL_surface.h>

#include <cstdint>
#include <filesystem>

namespace hackathon {

class Texture {
public:
    Texture() = default;
    ~Texture();

    Texture(const Texture&) = delete;
    Texture& operator=(const Texture&) = delete;
    Texture(Texture&& other) noexcept;
    Texture& operator=(Texture&& other) noexcept;

    bool load(SDL_Renderer* renderer, const std::filesystem::path& path);
    bool loadFromSurface(SDL_Renderer* renderer, SDL_Surface* surface);
    void destroy();

    [[nodiscard]] bool valid() const { return texture_ != nullptr; }
    [[nodiscard]] SDL_Texture* get() const { return texture_; }
    [[nodiscard]] float width() const { return width_; }
    [[nodiscard]] float height() const { return height_; }

    bool setBlendMode(SDL_BlendMode blendMode) const;
    bool setColorMod(std::uint8_t r, std::uint8_t g, std::uint8_t b) const;
    bool setAlphaMod(std::uint8_t a) const;
    bool render(SDL_Renderer* renderer, const SDL_FRect& destination) const;
    bool render(SDL_Renderer* renderer,
                const SDL_FRect& source,
                const SDL_FRect& destination) const;
    bool render(SDL_Renderer* renderer, float x, float y) const;
    bool renderRotated(SDL_Renderer* renderer,
                       const SDL_FRect& destination,
                       double angleDegrees,
                       const SDL_FPoint* center = nullptr,
                       SDL_FlipMode flip = SDL_FLIP_NONE) const;

private:
    SDL_Texture* texture_ = nullptr;
    float width_ = 0.0f;
    float height_ = 0.0f;
};

} // namespace hackathon
