#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <SDL3_mixer/SDL_mixer.h>
#include <SDL3_net/SDL_net.h>
#include <SDL3_ttf/SDL_ttf.h>

#include <cstdio>

int main() {
    const int sdl = SDL_GetVersion();
    const int image = IMG_Version();
    const int ttf = TTF_Version();
    const int mixer = MIX_Version();
    const int net = NET_Version();

    std::printf("SDL3 %d.%d.%d\n",
                SDL_VERSIONNUM_MAJOR(sdl),
                SDL_VERSIONNUM_MINOR(sdl),
                SDL_VERSIONNUM_MICRO(sdl));
    std::printf("SDL3_image %d.%d.%d\n",
                SDL_VERSIONNUM_MAJOR(image),
                SDL_VERSIONNUM_MINOR(image),
                SDL_VERSIONNUM_MICRO(image));
    std::printf("SDL3_ttf %d.%d.%d\n",
                SDL_VERSIONNUM_MAJOR(ttf),
                SDL_VERSIONNUM_MINOR(ttf),
                SDL_VERSIONNUM_MICRO(ttf));
    std::printf("SDL3_mixer %d.%d.%d\n",
                SDL_VERSIONNUM_MAJOR(mixer),
                SDL_VERSIONNUM_MINOR(mixer),
                SDL_VERSIONNUM_MICRO(mixer));
    std::printf("SDL3_net %d.%d.%d\n",
                SDL_VERSIONNUM_MAJOR(net),
                SDL_VERSIONNUM_MINOR(net),
                SDL_VERSIONNUM_MICRO(net));

    return (sdl > 0 && image > 0 && ttf > 0 && mixer > 0 && net > 0) ? 0 : 1;
}
