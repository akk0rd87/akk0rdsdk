#ifndef __AKK0RD_SDK_ADS_MANAGER_H__
#define __AKK0RD_SDK_ADS_MANAGER_H__

#include <vector>
#include <memory>
#include "adprovider.h"
#include "adeventlistener.h"

namespace ads {
    class Manager : public ProviderCallback {
    public:
        Manager(EventListener* EventListener = nullptr) :
            lastShowed(ProviderCallback::GetSeconds()), // явно: из конструктора переопределение наследника не вызывается
            showPendingUntil(0),
            showDelay(3 * 60),// 3 минуты в секундах
            eventListener(EventListener)
        { }

        virtual timeMS GetInterstitialNextShowTime() const {
            return lastShowed + showDelay;
        };

        void SetIntersitialShowDelay(timeMS DelaySeconds) {
            showDelay = DelaySeconds;
        }

        void tryLoadInterstitial() {
            const auto currentTime = GetSeconds();
            // пока идёт показ, следующий будет не раньше чем через showDelay: от этого зависит выбор блока
            const auto nextTime = isInterstitialShowPending() ? currentTime + showDelay : GetInterstitialNextShowTime();
            bool needToLoad = true;
            for (auto& v : providers) {
                if (v) {
                    v->preCheckInterstitialLoadStatus(currentTime); // опциональная проверка/восстановление статусов
                    if (needToLoad) {
                        if (v->isInterstitialLoaded()) { // если какой-то провайдер готов показать рекламу, остальные не опрашиваем
                            needToLoad = false;
                            continue;
                        }
                        v->tryLoadInterstitial(currentTime, nextTime);
                    }
                }
            }
        }

        void tryLoadRewardedVideo() {
            const auto currentTime = GetSeconds();
            bool needToLoad = true;
            for (auto& v : providers) {
                if (v) {
                    v->preCheckRewardedVideoLoadStatus(currentTime); // опциональная проверка/восстановление статусов
                    if (needToLoad) {
                        if (v->isRewardedVideoLoaded()) { // если какой-то провайдер готов показать рекламу, остальные не опрашиваем
                            needToLoad = false;
                            continue;
                        }
                        v->tryLoadRewardedVideo(currentTime);
                    }
                }
            }
        }

        // функция проверяет 2 факта:
        // - допустим ли показ: по времени, и не идёт ли уже другой
        // - загружена ли реклама
        bool isReadyShowInterstitial() const {
            return isInterstitialShowPossible() && isInterstitialLoaded();
        }

        bool isInterstitialLoaded() const {
            for (const auto& v : providers) {
                if (v) {
                    if (v->isInterstitialLoaded()) {
                        return true;
                    }
                }
            }
            return false;
        }

        bool isRewardedVideoLoaded() const {
            for (const auto& v : providers) {
                if (v) {
                    if (v->isRewardedVideoLoaded()) {
                        return true;
                    }
                }
            }
            return false;
        }

        bool showInterstitialIfAvailable() {
            if (isInterstitialShowPossible()) { // проверка на допустимость показа
                for (auto& v : providers) {
                    if (v) {
                        if (v->isInterstitialLoaded()) {
                            // до показа: сеть может ответить сразу, прямо из него
                            showPendingUntil = GetSeconds() + showAnswerLimit;
                            v->showInterstitial();
                            return true;
                        }
                    }
                }
            }
            return false;
        }

        bool showRewardedVideoIfAvailable() {
            for (auto& v : providers) {
                if (v) {
                    if (v->isRewardedVideoLoaded()) {
                        v->showRewardedVideo();
                        return true;
                    }
                }
            }
            return false;
        }

        void reserveProviders(std::size_t count) { providers.reserve(count); }

        void addProvider(const std::shared_ptr<Provider>& provider) {
            if (provider) {
                providers.emplace_back(provider);
            }
        }

        void SetEventListener(EventListener* listener) { eventListener = listener; }

    private:
        // Пока показ не закончился (Closed или FailedToShow), второй не начинается. Сроки - на случай, если сеть
        // промолчит: без них рекламы не было бы ни от одной сети до перезапуска. Приложение их не меняет: пауза между
        // показами у него может быть и нулевой, а вторая реклама поверх первой не нужна никому
        static constexpr timeMS showAnswerLimit = 15;     // секунды от запроса показа до первого ответа сети
        static constexpr timeMS showOpenedLimit = 3 * 60; // секунды от Opened до Closed: видео бывает длинным

        // показ запрошен, и сеть ещё не сообщила, что он закончился или сорвался
        bool isInterstitialShowPending() const {
            return GetSeconds() < showPendingUntil;
        }

        // функция определяет только допустимость показа, без проверки, загружена ли реклама
        bool isInterstitialShowPossible() const {
            return !isInterstitialShowPending() && GetSeconds() >= GetInterstitialNextShowTime();
        }

        virtual void eventCallback(ads::Event Event/*, Provider From*/) const {
            // до слушателя: он может сразу попробовать показать рекламу другой сети
            if (ads::Event::InterstitialOpened == Event || ads::Event::InterstitialClosed == Event) {
                lastShowed = GetSeconds(); // показ состоялся; пауза до следующего - от закрытия
            }
            if (ads::Event::InterstitialClosed == Event || ads::Event::InterstitialFailedToShow == Event) {
                showPendingUntil = 0;
            }
            else if (ads::Event::InterstitialOpened == Event && showPendingUntil) { // Opened после Closed - запоздалый
                showPendingUntil = GetSeconds() + showOpenedLimit;
            }

            if (eventListener) {
                eventListener->onAdEvent(Event);
            }

            if(ads::Event::RewardedVideoRewarded == Event) {
                // при получении награды от видеорекламы сдвигаем время показа следующей Interstitial рекламы, чтобы не показывать Interstitial рекламу сразу после получения награды
                lastShowed = GetSeconds();
            }
        };

        std::vector<std::shared_ptr<Provider>> providers;
        mutable timeMS lastShowed; // от него отсчитывается пауза: последний состоявшийся показ Interstitial или награда за видео
        mutable timeMS showPendingUntil; // до этого времени ждём конца показа Interstitial; 0 - показ не идёт
        timeMS showDelay;
        EventListener* eventListener;
    };
};
#endif