#pragma once
// Показы рекламы на эмуляторе Android и симуляторе iOS: настоящие AdMob и Yandex с их тестовыми блоками под
// ads::Manager. Каждые полсекунды просит показ, в том числе поверх идущей рекламы, и сам решает, всё ли верно.
// Приложение вокруг: android/main.cpp, ios/main.mm; рекламу закрывает оно (касаний в CI нет), событие шлёт сеть.
//
// Сценарии видео за награду - video.h. Сценарии Interstitial: admob, yandex - эта сеть первая в списке и показывается дважды подряд; broken - первая AdMob, но её
// реклама перед показом пропадает: показ срывается, и следующая попытка показывает Yandex.
//
// Последняя строка вывода: «ADS RESULT OK», «ADS RESULT FAIL <что не так>» (ошибка SDK) либо «ADS RESULT NOAD <...>»
// (проверить нечего: сеть не дала рекламу за отведённое время или дала такую, которую тест не умеет закрыть - вид
// рекламы сети меняют; запуск повторяют)

#include <chrono>
#include <cstdio>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include "ads/admanager.h"
#include "ads/admob/admobfactory.h"
#include "ads/yandex/yandexadsfactory.h"

namespace ads_show {
    void print(const char* line); // приложение: одна строка в лог

    // Общее у сценариев Interstitial и видео
    class Base : public ads::EventListener {
    public:
        explicit Base(std::string Name) : name(std::move(Name)), start(now()) {}

        // звать часто; false - сценарий закончен
        virtual bool tick() = 0;

        // пора ли закрыть рекламу, которая на экране уже столько секунд
        virtual bool mayClose(double held) = 0;

        // Адаптер просит у сети рекламу. Второй раз до показа первой - ошибка: новая заменила бы ту, что ждёт или уже на
        // экране, и события показанной потерялись бы
        void onLoad(const std::string& network) {
            const std::lock_guard<std::recursive_mutex> lock(mutex);
            if (!requested.insert(network).second) finish("FAIL " + network + " is loaded again before its ad is shown");
        }

        // реклама осталась на экране, хотя приложение её закрывало
        void cannotClose() {
            const std::lock_guard<std::recursive_mutex> lock(mutex);
            finish("NOAD the test does not know how to close this ad of " + showing);
        }

        void say(const std::string& text) const {
            char time[32];
            std::snprintf(time, sizeof(time), "ADS %6.1f ", now() - start);
            print((time + text).c_str());
        }

    protected:
        static constexpr double timeLimit = 220;   // на весь сценарий
        // от показа до ответа сети: чуть меньше срока, после которого менеджер перестаёт её ждать (15 с) и показывает
        // другую
        static constexpr double answerLimit = 13.5;

        static double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

        void finish(const std::string& result) {
            if (finished) return;
            finished = true;
            print(("ADS RESULT " + result).c_str());
        }

        const std::string name;
        const double start;
        std::recursive_mutex mutex; // события сети приходят и из других потоков
        std::shared_ptr<ads::Manager> manager = std::make_shared<ads::Manager>();
        std::set<std::string> requested; // у кого реклама запрошена и ещё не показана (onLoad)
        std::string showing = "none"; // чей показ запрошен последним
        double lastTick = 0, shownAt = 0, lastEnd = -1000;
        bool onScreen = false, waitingAnswer = false, finished = false;
    };

    class Interstitials : public Base {
    public:
        Interstitials(std::string Name, const char* admobUnit, const char* yandexUnit) :
            Base(std::move(Name)), first(name == "yandex" ? "Yandex" : "AdMob")
        {
            manager->SetEventListener(this);
            manager->SetIntersitialShowDelay(showDelay);
            admob = ads::AdMob::createProvider(manager, ads::Format::Interstitial);
            yandex = ads::Yandex::createProvider(manager, ads::Format::Interstitial);
            if (!admob || !yandex) {
                finish("FAIL no provider");
                return;
            }
            admob->addInterstitialUnit(admobUnit, 0);
            yandex->addInterstitialUnit(yandexUnit, 0);
            manager->addProvider(first == "Yandex" ? yandex : admob);
            manager->addProvider(first == "Yandex" ? admob : yandex);
            say("start " + name);
        }

        // Первую держим дольше срока, за который сеть должна ответить менеджеру (15 с): открытая реклама не должна
        // пускать вторую и после него
        bool mayClose(double held) override {
            const std::lock_guard<std::recursive_mutex> lock(mutex);
            return held > (admobShows + yandexShows == 0 ? 18 : 4);
        }

        bool tick() override {
            const std::lock_guard<std::recursive_mutex> lock(mutex);
            if (finished) return false;
            const double time = now();
            if (time - lastTick < 0.5) return true;
            lastTick = time;

            if (waitingAnswer && time - shownAt > answerLimit) {
                finish("FAIL " + showing + " did not answer to the show");
                return false;
            }
            manager->tryLoadInterstitial();
            const std::string next = loadedNetwork();
            const bool busy = onScreen || waitingAnswer;
            const double sinceEnd = time - lastEnd;
            const std::string previous = showing;
            showing = next;       // события могут прийти прямо из вызова показа
            waitingAnswer = true;
            if (manager->showInterstitialIfAvailable()) {
                shownAt = time;
                say("show " + next);
                requested.erase(next);
                if (busy) finish("FAIL " + next + " is shown over " + previous);
                else if (sinceEnd < showDelay - 1) finish("FAIL " + next + " is shown before the delay is over"); // секунды у менеджера целые
            }
            else {
                showing = previous;
                waitingAnswer = busy && !onScreen;
                if (onScreen && next != "none") ++refused;
                // сорванный показ паузу не начинает: готовую рекламу другой сети менеджер отдаёт сразу
                if (afterFailure && !busy && next != "none" && ++skipped > 3) finish("FAIL " + next + " is ready but not shown after the failed show");
            }
            if (!finished) check(time);
            return !finished;
        }

        void onAdEvent(ads::Event event) override {
            const std::lock_guard<std::recursive_mutex> lock(mutex);
            if (finished) return;
            switch (event) {
            case ads::Event::InterstitialLoaded: say("loaded"); break;
            case ads::Event::InterstitialFailedToLoad: say("failed to load"); requested.clear(); break; // чья загрузка, событие не говорит
            case ads::Event::InterstitialOpened:
                say("opened " + showing);
                onScreen = true;
                waitingAnswer = afterFailure = false;
                break;
            case ads::Event::InterstitialClosed:
                say("closed " + showing);
                if (!onScreen) finish("FAIL " + showing + " is closed without Opened");
                if (showing == "AdMob") ++admobShows; else ++yandexShows;
                onScreen = waitingAnswer = false;
                lastEnd = now();
                break;
            case ads::Event::InterstitialFailedToShow:
                say("failed to show " + showing);
                if (name != "broken" || showing != "AdMob") finish("FAIL " + showing + " failed to show");
                ++failures;
                afterFailure = true;
                skipped = 0;
                onScreen = waitingAnswer = false;
                break;
            default: break;
            }
        }

    private:
        static constexpr int showDelay = 5;        // секунды: пауза между показами в этом приложении
        static constexpr double closeLimit = 90;   // от показа до закрытия

        // кого покажет менеджер: первого по порядку, у кого есть реклама
        std::string loadedNetwork() const {
            const bool admobLoaded = admob->isInterstitialLoaded(), yandexLoaded = yandex->isInterstitialLoaded();
            if (admobLoaded && yandexLoaded) return first;
            return admobLoaded ? "AdMob" : yandexLoaded ? "Yandex" : "none";
        }

        void check(double time) {
            if (onScreen && time - shownAt > closeLimit) return finish("FAIL " + showing + " did not tell it is closed");
            const bool done = name == "broken" ? failures > 0 && yandexAfterFailure() : (first == "Yandex" ? yandexShows : admobShows) >= 2;
            if (done) return finish(refused > 0 ? "OK" : "NOAD no second ad was ready while the first was on screen");
            if (time - start > timeLimit) finish("NOAD in time: AdMob shown " + std::to_string(admobShows) + ", Yandex shown " + std::to_string(yandexShows) + ", failures " + std::to_string(failures));
        }

        bool yandexAfterFailure() {
            if (yandexBeforeFailure < 0) yandexBeforeFailure = yandexShows;
            return yandexShows > yandexBeforeFailure;
        }

        const std::string first;
        std::shared_ptr<ads::Provider> admob, yandex;
        int admobShows = 0, yandexShows = 0, yandexBeforeFailure = -1, failures = 0;
        bool afterFailure = false; // последний показ сорвался, новый ещё не открылся
        int skipped = 0; // сколько раз подряд после этого готовая реклама не показана
        int refused = 0; // просьбы показать, отклонённые поверх идущей рекламы, хотя другая была готова
    };
}
