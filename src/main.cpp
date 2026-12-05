#include "Game.hpp"

#include <cstdio>

int main(int, char**) {
    hackathon::Game game;
    if (!game.init("Wszystko ma swoja cene", 1280, 720)) {
        std::fprintf(stderr, "Failed to initialize game\n");
        return 1;
    }

    game.run();
    return 0;
}
