#include "Game.hpp"

#include <cstdio>

int main(int, char**) {
    hackathon::Game game;
    if (!game.init("hackathon2026", 1280, 720)) {
        std::fprintf(stderr, "Failed to initialize hackathon2026\n");
        return 1;
    }

    game.run();
    return 0;
}
