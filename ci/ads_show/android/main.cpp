// Показы рекламы на эмуляторе Android (../scenario.h). Сценарий передаёт AdsShowActivity аргументом main
#include <SDL3/SDL_main.h>
#include "basewrapper.h"
#include "../scenario.h"

void ads_show::print(const char* line) { SDL_LogCritical(SDL_LOG_CATEGORY_APPLICATION, "%s", line); }

int main(int argc, char** argv) {
    // под рекламой активность на паузе, а просить показ нужно и тогда
    SDL_SetHint(SDL_HINT_ANDROID_BLOCK_ON_PAUSE, "0");
    if (argc < 2 || !BWrapper::Init(SDL_INIT_VIDEO)) {
        ads_show::print("ADS RESULT FAIL no scenario or no SDL");
        return 1;
    }
    BWrapper::SetActiveWindow(BWrapper::CreateRenderWindow("ads", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 800, 600, SDL_WINDOW_RESIZABLE));

    ads_show::Scenario scenario(argv[1], "ca-app-pub-3940256099942544/1033173712", "demo-interstitial-yandex");
    for (;;) { // после результата тоже: процесс снимает run.sh
        SDL_Event event;
        while (SDL_PollEvent(&event)) {}
        scenario.tick();
        SDL_Delay(50);
    }
}
