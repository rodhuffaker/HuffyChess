#ifdef CHESSLAN_WITH_SDL
#include "ui/SdlApp.hpp"
#else
#include "chess/Position.hpp"
#endif
#ifdef _WIN32
#include <windows.h>
#endif
#include <iostream>

#if defined(_WIN32) && defined(CHESSLAN_WITH_SDL)
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
{
    return runSdlApp();
}
#else
int main()
{
#ifdef CHESSLAN_WITH_SDL
    return runSdlApp();
#else
    auto position = chess::Position::starting();
    std::cout << "Huffy Chess local chess core\n"
              << position.fen() << "\nLegal moves: " << position.legalMoves().size() << '\n';
    return 0;
#endif
}
#endif
