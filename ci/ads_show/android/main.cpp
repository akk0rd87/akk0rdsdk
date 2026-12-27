// Показы рекламы на эмуляторе Android (../scenario.h). Сценарий передаёт AdsShowActivity аргументом main
#include <SDL3/SDL_main.h>
#include "basewrapper.h"
#include <atomic>
#include <jni.h>
#include "../video.h"

void ads_show::print(const char* line) { SDL_LogCritical(SDL_LOG_CATEGORY_APPLICATION, "%s", line); }

static std::atomic<ads_show::Base*> runningScenario;

// AdsShowActivity: пора ли закрыть экран рекламы, который открыт столько секунд
extern "C" JNIEXPORT jboolean JNICALL Java_org_popapp_citest_AdsShowActivity_mayClose(JNIEnv*, jclass, jdouble held) {
    ads_show::Base* scenario = runningScenario;
    return scenario && scenario->mayClose(held) ? JNI_TRUE : JNI_FALSE;
}

int main(int argc, char** argv) {
    // под рекламой активность на паузе, а просить показ нужно и тогда
    SDL_SetHint(SDL_HINT_ANDROID_BLOCK_ON_PAUSE, "0");
    if (argc < 2 || !BWrapper::Init(SDL_INIT_VIDEO)) {
        ads_show::print("ADS RESULT FAIL no scenario or no SDL");
        return 1;
    }
    BWrapper::SetActiveWindow(BWrapper::CreateRenderWindow("ads", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 800, 600, SDL_WINDOW_RESIZABLE));

    const auto scenario = ads_show::create(argv[1], { "ca-app-pub-3940256099942544/1033173712",
        "ca-app-pub-3940256099942544/5224354917", "demo-interstitial-yandex", "demo-rewarded-yandex" });
    runningScenario = scenario.get();
    for (;;) { // после результата тоже: процесс снимает run.sh
        SDL_Event event;
        while (SDL_PollEvent(&event)) {}
        scenario->tick();
        SDL_Delay(50);
    }
}
