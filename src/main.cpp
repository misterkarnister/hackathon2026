#include <SDL3/SDL.h>

#include <cstdio>

int main() {
    if (!SDL_Init(0)) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    const int version = SDL_GetVersion();
    std::printf("hackathon2026 - SDL3 %d.%d.%d\n",
                SDL_VERSIONNUM_MAJOR(version),
                SDL_VERSIONNUM_MINOR(version),
                SDL_VERSIONNUM_MICRO(version));

    SDL_Quit();
    return 0;
}
