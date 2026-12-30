#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <SDL_mixer.h>
#include <iostream>

int main()
{
    if (SDL_Init(SDL_INIT_AUDIO) != 0)
    {
        std::cerr << "SDL audio: " << SDL_GetError() << '\n';
        return 1;
    }
    const auto cleanup = []
    {
        Mix_CloseAudio();
        Mix_Quit();
        SDL_Quit();
    };
    if ((Mix_Init(MIX_INIT_MP3) & MIX_INIT_MP3) == 0)
    {
        std::cerr << "MP3 decoder: " << Mix_GetError() << '\n';
        cleanup();
        return 1;
    }
    if (Mix_OpenAudio(44100, MIX_DEFAULT_FORMAT, 2, 1024) != 0)
    {
        std::cerr << "Audio device: " << Mix_GetError() << '\n';
        cleanup();
        return 1;
    }
    Mix_Chunk* move = Mix_LoadWAV("assets/sounds/move-self.mp3");
    Mix_Chunk* capture = Mix_LoadWAV("assets/sounds/capture.mp3");
    if (!move || !capture)
    {
        std::cerr << "Sound decode: " << Mix_GetError() << '\n';
        if (move)
            Mix_FreeChunk(move);
        if (capture)
            Mix_FreeChunk(capture);
        cleanup();
        return 1;
    }
    const bool queued = Mix_PlayChannel(-1, move, 0) >= 0 && Mix_PlayChannel(-1, capture, 0) >= 0;
    Mix_FreeChunk(move);
    Mix_FreeChunk(capture);
    cleanup();
    if (!queued)
    {
        std::cerr << "Sound queue: " << Mix_GetError() << '\n';
        return 1;
    }
    return 0;
}
