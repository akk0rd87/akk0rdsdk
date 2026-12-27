#pragma once
// Показы видео за награду: video_admob, video_yandex - эта сеть одна, видео показывается дважды подряд до награды.
// Общее со сценариями Interstitial и строка результата - scenario.h

#include "scenario.h"

namespace ads_show {
    class Videos : public Base {
    public:
        Videos(std::string Name, const char* admobUnit, const char* yandexUnit) : Base(std::move(Name)) {
            const bool isYandex = name == "video_yandex";
            network = isYandex ? "Yandex" : "AdMob";
            showing = network;
            manager->SetEventListener(this);
            const std::shared_ptr<ads::Provider> provider = isYandex ?
                std::shared_ptr<ads::Provider>(ads::Yandex::createProvider(manager, ads::Format::RewardedVideo)) :
                std::shared_ptr<ads::Provider>(ads::AdMob::createProvider(manager, ads::Format::RewardedVideo));
            if (!provider) {
                finish("FAIL no provider");
                return;
            }
            provider->setRewardedVideoUnit(std::string(isYandex ? yandexUnit : admobUnit));
            manager->addProvider(provider);
            say("start " + name);
        }

        // После награды видео ещё на экране: за это время сеть успела бы загрузить следующее, а этого быть не должно
        bool mayClose(double held) override {
            const std::lock_guard<std::recursive_mutex> lock(mutex);
            return held > rewardLimit || (rewarded && now() - rewardedAt > afterRewardSeconds);
        }

        bool tick() override {
            const std::lock_guard<std::recursive_mutex> lock(mutex);
            if (finished) return false;
            const double time = now();
            if (time - lastTick < 0.5) return true;
            lastTick = time;

            manager->tryLoadRewardedVideo(); // и под видео, как игры
            if (!onScreen && !waitingAnswer && time - lastEnd > 2 && manager->isRewardedVideoLoaded()) {
                waitingAnswer = true;
                rewarded = false;
                shownAt = time;
                requested.erase(network);
                say("show");
                if (!manager->showRewardedVideoIfAvailable()) finish("FAIL the loaded video is not shown");
            }
            if (waitingAnswer && time - shownAt > answerLimit) finish("FAIL " + network + " did not answer to the show");
            if (onScreen && time - shownAt > closeLimit) finish("FAIL " + network + " did not tell it is closed");
            if (shows >= 2) finish(rewards >= 2 ? "OK" : "NOAD no reward for the video");
            if (time - start > timeLimit) finish("NOAD in time: shown " + std::to_string(shows));
            return !finished;
        }

        void onAdEvent(ads::Event event) override {
            const std::lock_guard<std::recursive_mutex> lock(mutex);
            if (finished) return;
            switch (event) {
            case ads::Event::RewardedVideoLoaded:
                say("loaded");
                if (onScreen || waitingAnswer) finish("FAIL " + network + " has loaded a new video under the one on screen");
                break;
            case ads::Event::RewardedVideoFailedToLoad: say("failed to load"); requested.clear(); break;
            case ads::Event::RewardedVideoOpened:
            case ads::Event::RewardedVideoStarted: // одни сети шлют Opened, другие Started, третьи - оба
                say(ads::Event::RewardedVideoOpened == event ? "opened" : "started");
                onScreen = true;
                waitingAnswer = false;
                break;
            case ads::Event::RewardedVideoRewarded:
                say("rewarded");
                if (rewarded) finish("FAIL " + network + " gave two rewards for one video");
                rewarded = true;
                rewardedAt = now();
                ++rewards;
                break;
            case ads::Event::RewardedVideoClosed:
                say("closed");
                if (!onScreen) finish("FAIL " + network + " is closed without Opened or Started");
                onScreen = waitingAnswer = false;
                lastEnd = now();
                ++shows;
                break;
            case ads::Event::RewardedVideoFailedToShow: finish("FAIL " + network + " failed to show"); break;
            default: break;
            }
        }

    private:
        static constexpr double afterRewardSeconds = 6;
        static constexpr double rewardLimit = 70;  // дольше награды не ждём
        static constexpr double closeLimit = 100;  // от показа до закрытия

        std::string network;
        bool rewarded = false; // за видео, которое на экране
        double rewardedAt = 0;
        int shows = 0, rewards = 0;
    };

    struct Units {
        const char *admobInterstitial, *admobVideo, *yandexInterstitial, *yandexVideo;
    };

    inline std::unique_ptr<Base> create(const std::string& name, const Units& units) {
        if (name.rfind("video", 0) == 0) return std::make_unique<Videos>(name, units.admobVideo, units.yandexVideo);
        return std::make_unique<Interstitials>(name, units.admobInterstitial, units.yandexInterstitial);
    }
}
