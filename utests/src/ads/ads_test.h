#ifndef __AKK0RD_SDK_ADS_TEST_H__
#define __AKK0RD_SDK_ADS_TEST_H__

// Общая логика рекламы (ads::Format, ads::Provider, ads::Manager) без рекламных SDK: вместо сети — FakeProvider,
// который запоминает вызовы, а события отправляет по команде теста.
// Время: Provider получает его параметром, у Manager его переводит тест (ClockManager) либо «показ разрешён / ещё рано»
// задаётся задержкой SetIntersitialShowDelay (0 — можно сразу, час — рано)

#include <chrono>
#include <memory>
#include <string>
#include <vector>
#include "gtest/gtest.h"
#include "ads/admanager.h"

namespace ads_test {
    constexpr ads::timeMS hour = 3600;

    class FakeProvider : public ads::Provider {
    public:
        explicit FakeProvider(std::weak_ptr<ads::ProviderCallback> Callback, ads::timeMS LoadDelay = 1) :
            FakeProvider(std::move(Callback), LoadDelay, LoadDelay) {}
        FakeProvider(std::weak_ptr<ads::ProviderCallback> Callback, ads::timeMS IntLoadDelay, ads::timeMS RewLoadDelay) :
            ads::Provider(std::move(Callback), IntLoadDelay, RewLoadDelay) {
            interstitialStatus = ads::InterstitialStatus::ReadyToLoad;
            rewardedVideoStatus = ads::RewardedVideoStatus::ReadyToLoad;
        }

        void Send(ads::Event Event) { eventCallback(Event); }
        ads::InterstitialStatus Interstitial() const { return interstitialStatus; }
        ads::RewardedVideoStatus Rewarded() const { return rewardedVideoStatus; }

        using ads::Provider::setRewardedVideoUnit; // иначе вариант со std::string скрыт переопределением
        void setRewardedVideoUnit(const char* Unit) override { rewUnits.emplace_back(Unit); }
        void preCheckInterstitialLoadStatus(ads::timeMS CurrentTime) override { ++intPreChecks; intPreCheckTime = CurrentTime; }
        void preCheckRewardedVideoLoadStatus(ads::timeMS CurrentTime) override { ++rewPreChecks; rewPreCheckTime = CurrentTime; }

        bool inited = true;
        int intLoads = 0, rewLoads = 0, intShows = 0, rewShows = 0, intPreChecks = 0, rewPreChecks = 0;
        ads::timeMS intPreCheckTime = 0, rewPreCheckTime = 0;
        std::vector<std::string> loadedUnits; // какой блок был задан в момент каждой загрузки Interstitial
        std::vector<std::string> unitIds; // все вызовы InterstitialSetUnitId по порядку
        std::vector<std::string> rewUnits; // все вызовы setRewardedVideoUnit по порядку

    protected:
        bool isInited() const override { return inited; }
        void v_tryLoadInterstitial() override { ++intLoads; loadedUnits.push_back(unitIds.empty() ? "" : unitIds.back()); }
        void v_tryLoadRewardedVideo() override { ++rewLoads; }
        void v_showInterstitial() override { ++intShows; }
        void v_showRewardedVideo() override { ++rewShows; }
        void InterstitialSetUnitId(const std::string& UnitId) override { unitIds.push_back(UnitId); }
    };

    // интервалы загрузки — по умолчанию из самого ads::Provider
    class DefaultDelayProvider : public ads::Provider {
    public:
        DefaultDelayProvider() : ads::Provider({}) {
            interstitialStatus = ads::InterstitialStatus::ReadyToLoad;
            rewardedVideoStatus = ads::RewardedVideoStatus::ReadyToLoad;
        }
        void Send(ads::Event Event) { eventCallback(Event); }
        int intLoads = 0, rewLoads = 0;

    protected:
        bool isInited() const override { return true; }
        void v_tryLoadInterstitial() override { ++intLoads; }
        void v_tryLoadRewardedVideo() override { ++rewLoads; }
    };

    class FakeListener : public ads::EventListener {
    public:
        void onAdEvent(ads::Event Event) override { events.push_back(Event); }
        std::vector<ads::Event> events;
    };

    // часы менеджера переводит тест; начальный отсчёт показа — по системным (его ставит конструктор Manager)
    class ClockManager : public ads::Manager {
    public:
        ClockManager() : now(ads::Manager::GetSeconds()) {}
        ads::timeMS now;

    protected:
        ads::timeMS GetSeconds() const override { return now; }
    };

    inline std::shared_ptr<FakeProvider> AddProvider(const std::shared_ptr<ads::Manager>& Manager) {
        auto provider = std::make_shared<FakeProvider>(Manager);
        provider->addInterstitialUnit("unit", 0);
        Manager->addProvider(provider);
        return provider;
    }

    inline FakeProvider ProviderWithUnits() { // порядок — по возрастанию времени, как требует Provider
        FakeProvider provider({}, 0);
        provider.addInterstitialUnit("low", 30);
        provider.addInterstitialUnit("mid", 60);
        provider.addInterstitialUnit("high", 120);
        return provider;
    }
}

TEST(TestSDK, AdsFormat_Flags) {
    using ads::Format;
    const auto both = Format::Interstitial | Format::RewardedVideo;
    EXPECT_EQ(static_cast<int>(both), 3);
    EXPECT_TRUE((both & Format::Interstitial) == Format::Interstitial);
    EXPECT_TRUE((both & Format::RewardedVideo) == Format::RewardedVideo);
    EXPECT_FALSE(both == Format::Interstitial);
    EXPECT_FALSE(!both);
    EXPECT_TRUE(!(Format::Interstitial & Format::RewardedVideo));
}

// без наследника, который выставит ReadyToLoad, ничего не грузится и не показывается
TEST(TestSDK, AdsProvider_NotInitedByDefault) {
    ads::Provider provider({});
    provider.addInterstitialUnit("unit", 0);
    provider.tryLoadInterstitial(1000, 1000);
    provider.tryLoadRewardedVideo(1000);
    provider.showInterstitial();
    provider.showRewardedVideo();
    EXPECT_FALSE(provider.isInterstitialLoaded());
    EXPECT_FALSE(provider.isRewardedVideoLoaded());
}

TEST(TestSDK, AdsProvider_InterstitialCycle) {
    ads_test::FakeProvider provider({});
    provider.addInterstitialUnit(std::string("unit"), 0);

    provider.showInterstitial(); // не загружена
    EXPECT_EQ(provider.intShows, 0);

    provider.tryLoadInterstitial(1000, 1000);
    EXPECT_EQ(provider.Interstitial(), ads::InterstitialStatus::Loading);
    provider.tryLoadInterstitial(2000, 2000); // уже грузится
    EXPECT_EQ(provider.intLoads, 1);

    provider.Send(ads::Event::InterstitialLoaded);
    EXPECT_TRUE(provider.isInterstitialLoaded());
    EXPECT_FALSE(provider.isRewardedVideoLoaded());
    provider.tryLoadInterstitial(3000, 3000); // уже загружена
    EXPECT_EQ(provider.intLoads, 1);

    provider.showInterstitial();
    provider.showInterstitial(); // уже на экране
    EXPECT_EQ(provider.intShows, 1);
    EXPECT_EQ(provider.Interstitial(), ads::InterstitialStatus::Showing);

    provider.Send(ads::Event::InterstitialClosed);
    provider.tryLoadInterstitial(4000, 4000);
    EXPECT_EQ(provider.intLoads, 2);
    EXPECT_EQ(provider.rewLoads, 0);
}

TEST(TestSDK, AdsProvider_RewardedVideoCycle) {
    ads_test::FakeProvider provider({});

    provider.showRewardedVideo(); // не загружена
    EXPECT_EQ(provider.rewShows, 0);

    provider.tryLoadRewardedVideo(1000);
    EXPECT_EQ(provider.Rewarded(), ads::RewardedVideoStatus::Loading);
    provider.tryLoadRewardedVideo(2000); // уже грузится
    EXPECT_EQ(provider.rewLoads, 1);

    provider.Send(ads::Event::RewardedVideoLoaded);
    EXPECT_TRUE(provider.isRewardedVideoLoaded());
    EXPECT_FALSE(provider.isInterstitialLoaded());
    provider.tryLoadRewardedVideo(2500); // уже загружена
    EXPECT_EQ(provider.rewLoads, 1);

    provider.showRewardedVideo();
    provider.showRewardedVideo(); // уже на экране
    EXPECT_EQ(provider.rewShows, 1);
    EXPECT_EQ(provider.Rewarded(), ads::RewardedVideoStatus::Showing);

    provider.Send(ads::Event::RewardedVideoClosed);
    provider.tryLoadRewardedVideo(3000);
    EXPECT_EQ(provider.rewLoads, 2);
    EXPECT_EQ(provider.intLoads, 0);
}

// награда приходит, пока видео ещё на экране: следующее грузится только после Closed, иначе заменило бы показываемое
TEST(TestSDK, AdsProvider_RewardDoesNotStartLoadUnderTheVideo) {
    for (const auto event : { ads::Event::RewardedVideoRewarded, ads::Event::RewardedVideoCompleted }) {
        ads_test::FakeProvider provider({});
        provider.tryLoadRewardedVideo(1000);
        provider.Send(ads::Event::RewardedVideoLoaded);
        provider.showRewardedVideo();
        provider.Send(ads::Event::RewardedVideoOpened);

        provider.Send(event);
        EXPECT_EQ(provider.Rewarded(), ads::RewardedVideoStatus::Showing);
        provider.tryLoadRewardedVideo(2000);
        EXPECT_EQ(provider.rewLoads, 1);

        provider.Send(ads::Event::RewardedVideoClosed);
        provider.tryLoadRewardedVideo(3000);
        EXPECT_EQ(provider.rewLoads, 2);
    }
}

// награда после Closed: следующее видео уже грузится или готово, второй раз его не просят
TEST(TestSDK, AdsProvider_LateRewardDoesNotRepeatLoad) {
    for (const auto event : { ads::Event::RewardedVideoRewarded, ads::Event::RewardedVideoCompleted }) {
        ads_test::FakeProvider provider({});
        provider.tryLoadRewardedVideo(1000);
        provider.Send(ads::Event::RewardedVideoLoaded);
        provider.showRewardedVideo();
        provider.Send(ads::Event::RewardedVideoClosed);
        provider.tryLoadRewardedVideo(2000);
        EXPECT_EQ(provider.rewLoads, 2);

        provider.Send(event); // грузится
        provider.tryLoadRewardedVideo(3000);
        EXPECT_EQ(provider.rewLoads, 2);

        provider.Send(ads::Event::RewardedVideoLoaded);
        provider.Send(event); // готово
        EXPECT_TRUE(provider.isRewardedVideoLoaded());
        provider.tryLoadRewardedVideo(4000);
        EXPECT_EQ(provider.rewLoads, 2);
    }
}

TEST(TestSDK, AdsProvider_LoadNeedsUnitsAndInit) {
    ads_test::FakeProvider provider({});
    provider.tryLoadInterstitial(1000, 1000); // нет блоков
    EXPECT_EQ(provider.intLoads, 0);

    provider.addInterstitialUnit("unit", 0);
    provider.inited = false;
    provider.tryLoadInterstitial(1000, 1000);
    provider.tryLoadRewardedVideo(1000);
    EXPECT_EQ(provider.intLoads, 0);
    EXPECT_EQ(provider.rewLoads, 0);

    provider.inited = true; // неудачные попытки время загрузки не сдвинули
    provider.tryLoadInterstitial(1000, 1000);
    provider.tryLoadRewardedVideo(1000);
    EXPECT_EQ(provider.intLoads, 1);
    EXPECT_EQ(provider.rewLoads, 1);
}

// повторный запрос — только когда после прошлого прошло больше LoadDelay секунд
TEST(TestSDK, AdsProvider_LoadDelay) {
    ads_test::FakeProvider provider({}, 10);
    provider.addInterstitialUnit("unit", 0);
    provider.tryLoadInterstitial(1000, 1000);
    provider.tryLoadRewardedVideo(1000);
    provider.Send(ads::Event::InterstitialFailedToLoad);
    provider.Send(ads::Event::RewardedVideoFailedToLoad);

    provider.tryLoadInterstitial(1010, 1010);
    provider.tryLoadRewardedVideo(1010);
    EXPECT_EQ(provider.intLoads, 1);
    EXPECT_EQ(provider.rewLoads, 1);

    provider.tryLoadInterstitial(1011, 1011);
    provider.tryLoadRewardedVideo(1011);
    EXPECT_EQ(provider.intLoads, 2);
    EXPECT_EQ(provider.rewLoads, 2);
}

// интервал по умолчанию — 1 секунда: через секунду ещё рано, через две можно
TEST(TestSDK, AdsProvider_DefaultLoadDelay) {
    ads_test::DefaultDelayProvider provider;
    provider.addInterstitialUnit("unit", 0);
    const struct { ads::timeMS now; int totalLoads; } cases[] = { { 1000, 1 }, { 1001, 1 }, { 1002, 2 } };
    for (const auto& c : cases) {
        provider.tryLoadInterstitial(c.now, c.now);
        provider.tryLoadRewardedVideo(c.now);
        provider.Send(ads::Event::InterstitialFailedToLoad);
        provider.Send(ads::Event::RewardedVideoFailedToLoad);
        EXPECT_EQ(provider.intLoads, c.totalLoads) << "now = " << c.now;
        EXPECT_EQ(provider.rewLoads, c.totalLoads) << "now = " << c.now;
    }
}

// у Interstitial и видео за награду интервалы свои
TEST(TestSDK, AdsProvider_LoadDelayPerFormat) {
    ads_test::FakeProvider provider({}, 10, 20);
    provider.addInterstitialUnit("unit", 0);
    const struct { ads::timeMS now; int totalIntLoads; int totalRewLoads; } cases[] = { // загрузок всего с начала теста
        { 1000, 1, 1 },
        { 1011, 2, 1 }, // прошло 11: Interstitial можно, видео рано
        { 1020, 2, 1 },
        { 1021, 2, 2 }, // от прошлого Interstitial прошло 10 — рано, от видео 21 — можно
        { 1022, 3, 2 }, // от Interstitial прошло 11 — можно
    };
    for (const auto& c : cases) {
        provider.tryLoadInterstitial(c.now, c.now);
        provider.tryLoadRewardedVideo(c.now);
        provider.Send(ads::Event::InterstitialFailedToLoad);
        provider.Send(ads::Event::RewardedVideoFailedToLoad);
        EXPECT_EQ(provider.intLoads, c.totalIntLoads) << "now = " << c.now;
        EXPECT_EQ(provider.rewLoads, c.totalRewLoads) << "now = " << c.now;
    }
}

// оба варианта (std::string и const char*) доходят до переопределения рекламной сети
TEST(TestSDK, AdsProvider_SetRewardedVideoUnit) {
    ads_test::FakeProvider fake({});
    ads::Provider& provider = fake;
    provider.setRewardedVideoUnit(std::string("from-string"));
    provider.setRewardedVideoUnit("from-chars");
    EXPECT_EQ(fake.rewUnits, (std::vector<std::string>{ "from-string", "from-chars" }));
    EXPECT_TRUE(fake.unitIds.empty());
}

// блок выбирается по времени, оставшемуся до показа
TEST(TestSDK, AdsProvider_ChooseUnit) {
    const struct { ads::timeMS nextShow; const char* unit; } cases[] = {
        { 900, "low" },   // показ просрочен
        { 1000, "low" },  // показ сейчас
        { 1030, "low" },  // граница включительно
        { 1031, "mid" },
        { 1060, "mid" },
        { 1061, "high" },
        { 1120, "high" },
        { 5000, "high" }, // дальше всех — последний
    };
    for (const auto& c : cases) {
        auto provider = ads_test::ProviderWithUnits();
        provider.tryLoadInterstitial(1000, c.nextShow);
        EXPECT_EQ(provider.unitIds, std::vector<std::string>{ c.unit }) << "nextShow = " << c.nextShow;
    }
}

// id блока передаётся сети только при смене блока
TEST(TestSDK, AdsProvider_UnitIdOnlyOnChange) {
    auto provider = ads_test::ProviderWithUnits();
    const ads::timeMS nextShow = 1100;
    for (const ads::timeMS now : { 1000, 1010, 1050, 1200 }) { // осталось 100, 90, 50, просрочен
        provider.tryLoadInterstitial(now, nextShow);
        provider.Send(ads::Event::InterstitialFailedToLoad);
    }
    EXPECT_EQ(provider.intLoads, 4);
    EXPECT_EQ(provider.unitIds, (std::vector<std::string>{ "high", "mid", "low" }));
    // id задан до загрузки, а не после неё
    EXPECT_EQ(provider.loadedUnits, (std::vector<std::string>{ "high", "high", "mid", "low" }));
}

TEST(TestSDK, AdsProvider_InterstitialEventStatus) {
    using ads::Event;
    using Status = ads::InterstitialStatus;
    const struct { Event event; Status status; } cases[] = {
        { Event::InterstitialLoaded, Status::Loaded },
        { Event::InterstitialOpened, Status::Showing },
        { Event::InterstitialClosed, Status::ReadyToLoad },
        { Event::InterstitialFailedToLoad, Status::ReadyToLoad },
        { Event::InterstitialFailedToShow, Status::ReadyToLoad },
        { Event::InterstitialLeftApplication, Status::ReadyToLoad },
    };
    for (const auto& c : cases) {
        ads_test::FakeProvider provider({});
        // исходный статус отличается от ожидаемого
        provider.Send(c.status == Status::Loaded ? Event::InterstitialOpened : Event::InterstitialLoaded);
        provider.Send(c.event);
        EXPECT_EQ(provider.Interstitial(), c.status) << "event = " << static_cast<int>(c.event);
        EXPECT_EQ(provider.Rewarded(), ads::RewardedVideoStatus::ReadyToLoad);
    }
}

TEST(TestSDK, AdsProvider_RewardedVideoEventStatus) {
    using ads::Event;
    using Status = ads::RewardedVideoStatus;
    const struct { Event event; Status status; } cases[] = {
        { Event::RewardedVideoLoaded, Status::Loaded },
        { Event::RewardedVideoOpened, Status::Showing },
        { Event::RewardedVideoStarted, Status::Showing },
        { Event::RewardedVideoClosed, Status::ReadyToLoad },
        { Event::RewardedVideoFailedToLoad, Status::ReadyToLoad },
        { Event::RewardedVideoFailedToShow, Status::ReadyToLoad },
        { Event::RewardedVideoLeftApplication, Status::ReadyToLoad },
    };
    for (const auto& c : cases) {
        ads_test::FakeProvider provider({});
        provider.Send(c.status == Status::Loaded ? Event::RewardedVideoOpened : Event::RewardedVideoLoaded);
        provider.Send(c.event);
        EXPECT_EQ(provider.Rewarded(), c.status) << "event = " << static_cast<int>(c.event);
        EXPECT_EQ(provider.Interstitial(), ads::InterstitialStatus::ReadyToLoad);
    }
}

// без провайдеров (реклама отключена, пустой указатель от createProvider) менеджер безопасен
TEST(TestSDK, AdsManager_NoProviders) {
    ads::Manager manager;
    manager.SetIntersitialShowDelay(0);
    manager.addProvider(nullptr);
    manager.tryLoadInterstitial();
    manager.tryLoadRewardedVideo();
    EXPECT_FALSE(manager.isInterstitialLoaded());
    EXPECT_FALSE(manager.isRewardedVideoLoaded());
    EXPECT_FALSE(manager.isReadyShowInterstitial());
    EXPECT_FALSE(manager.showInterstitialIfAvailable());
    EXPECT_FALSE(manager.showRewardedVideoIfAvailable());
}

TEST(TestSDK, AdsManager_DefaultShowDelay) {
    const auto seconds = [] {
        return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    };
    const auto before = seconds();
    const ads::Manager manager;
    const auto after = seconds();
    EXPECT_GE(manager.GetInterstitialNextShowTime(), before + 180);
    EXPECT_LE(manager.GetInterstitialNextShowTime(), after + 180);
}

// показ разрешён ровно с наступления времени, секундой раньше — нет
TEST(TestSDK, AdsManager_ShowTimeBoundary) {
    auto manager = std::make_shared<ads_test::ClockManager>();
    auto provider = ads_test::AddProvider(manager);
    provider->Send(ads::Event::InterstitialLoaded);
    manager->now = manager->GetInterstitialNextShowTime() - 1;
    EXPECT_FALSE(manager->isReadyShowInterstitial());
    EXPECT_FALSE(manager->showInterstitialIfAvailable());
    ++manager->now;
    EXPECT_TRUE(manager->isReadyShowInterstitial());
    EXPECT_TRUE(manager->showInterstitialIfAvailable());
}

// загруженная реклама раньше времени не показывается; на видео за награду задержка не действует
TEST(TestSDK, AdsManager_ShowDelay) {
    auto manager = std::make_shared<ads::Manager>();
    auto provider = ads_test::AddProvider(manager);
    provider->Send(ads::Event::InterstitialLoaded);
    provider->Send(ads::Event::RewardedVideoLoaded);

    manager->SetIntersitialShowDelay(ads_test::hour);
    EXPECT_TRUE(manager->isInterstitialLoaded());
    EXPECT_FALSE(manager->isReadyShowInterstitial());
    EXPECT_FALSE(manager->showInterstitialIfAvailable());
    EXPECT_EQ(provider->intShows, 0);
    EXPECT_TRUE(manager->showRewardedVideoIfAvailable());
    EXPECT_EQ(provider->rewShows, 1);

    manager->SetIntersitialShowDelay(0);
    EXPECT_TRUE(manager->isReadyShowInterstitial());
    EXPECT_TRUE(manager->showInterstitialIfAvailable());
    EXPECT_EQ(provider->intShows, 1);
    EXPECT_FALSE(manager->showInterstitialIfAvailable()); // уже показана
    EXPECT_EQ(provider->intShows, 1);
}

// пока никто не загрузил — запрос идёт всем; провайдеры после загрузившего не опрашиваются, но preCheck — у всех
TEST(TestSDK, AdsManager_LoadOrder) {
    auto manager = std::make_shared<ads::Manager>();
    manager->reserveProviders(3);
    auto first = ads_test::AddProvider(manager);
    auto second = ads_test::AddProvider(manager);
    auto third = ads_test::AddProvider(manager);
    second->Send(ads::Event::InterstitialLoaded);
    second->Send(ads::Event::RewardedVideoLoaded);

    manager->tryLoadInterstitial();
    EXPECT_EQ(first->intLoads, 1);
    EXPECT_EQ(second->intLoads, 0);
    EXPECT_EQ(third->intLoads, 0);

    manager->tryLoadRewardedVideo();
    EXPECT_EQ(first->rewLoads, 1);
    EXPECT_EQ(second->rewLoads, 0);
    EXPECT_EQ(third->rewLoads, 0);

    for (const auto& provider : { first, second, third }) {
        EXPECT_EQ(provider->intPreChecks, 1);
        EXPECT_EQ(provider->rewPreChecks, 1);
    }

    second->Send(ads::Event::InterstitialClosed);
    second->Send(ads::Event::RewardedVideoClosed);
    manager->tryLoadInterstitial();
    manager->tryLoadRewardedVideo();
    EXPECT_EQ(second->intLoads, 1);
    EXPECT_EQ(third->intLoads, 1);
    EXPECT_EQ(second->rewLoads, 1);
    EXPECT_EQ(third->rewLoads, 1);
}

// показывает первый по порядку добавления из загруженных, и только он
TEST(TestSDK, AdsManager_ShowOrder) {
    auto manager = std::make_shared<ads::Manager>();
    manager->SetIntersitialShowDelay(0);
    auto first = ads_test::AddProvider(manager);
    auto second = ads_test::AddProvider(manager);
    auto third = ads_test::AddProvider(manager);
    for (const auto& provider : { second, third }) {
        provider->Send(ads::Event::InterstitialLoaded);
        provider->Send(ads::Event::RewardedVideoLoaded);
    }

    EXPECT_TRUE(manager->showInterstitialIfAvailable());
    EXPECT_TRUE(manager->showRewardedVideoIfAvailable());
    EXPECT_EQ(first->intShows + first->rewShows, 0);
    EXPECT_EQ(second->intShows, 1);
    EXPECT_EQ(second->rewShows, 1);
    EXPECT_EQ(third->intShows + third->rewShows, 0);
}

// менеджер передаёт провайдеру время следующего показа: от него зависит выбор блока
TEST(TestSDK, AdsManager_NextShowTimeChoosesUnit) {
    auto manager = std::make_shared<ads::Manager>();
    auto provider = std::make_shared<ads_test::FakeProvider>(manager);
    provider->addInterstitialUnit("low", 60);
    provider->addInterstitialUnit("high", 2 * ads_test::hour);
    manager->addProvider(provider);
    manager->SetIntersitialShowDelay(ads_test::hour);
    manager->tryLoadInterstitial();
    EXPECT_EQ(provider->unitIds, std::vector<std::string>{ "high" });
}

TEST(TestSDK, AdsManager_EventListener) {
    using ads::Event;
    ads_test::FakeListener first, second;
    auto manager = std::make_shared<ads::Manager>(&first);
    auto provider = ads_test::AddProvider(manager);
    provider->Send(Event::InterstitialLoaded);
    provider->Send(Event::RewardedVideoRewarded);
    manager->SetEventListener(&second);
    provider->Send(Event::InterstitialClosed);
    manager->SetEventListener(nullptr);
    provider->Send(Event::InterstitialLoaded);
    EXPECT_EQ(first.events, (std::vector<Event>{ Event::InterstitialLoaded, Event::RewardedVideoRewarded }));
    EXPECT_EQ(second.events, std::vector<Event>{ Event::InterstitialClosed });
}

// событие сети после удаления менеджера (провайдер держит weak_ptr)
TEST(TestSDK, AdsManager_EventAfterManagerDestroyed) {
    ads_test::FakeListener listener;
    auto manager = std::make_shared<ads::Manager>(&listener);
    auto provider = ads_test::AddProvider(manager);
    manager.reset();
    provider->Send(ads::Event::InterstitialLoaded);
    EXPECT_TRUE(provider->isInterstitialLoaded());
    EXPECT_TRUE(listener.events.empty());
}

// отсчёт до следующего показа начинают заново показ Interstitial и награда за видео, остальные события — нет
TEST(TestSDK, AdsManager_ShowAndRewardRestartDelay) {
    auto manager = std::make_shared<ads_test::ClockManager>();
    manager->SetIntersitialShowDelay(100);
    auto provider = ads_test::AddProvider(manager);

    const auto firstShow = manager->GetInterstitialNextShowTime();
    manager->now = firstShow + 5;
    provider->Send(ads::Event::InterstitialLoaded);
    provider->Send(ads::Event::RewardedVideoClosed);
    EXPECT_EQ(manager->GetInterstitialNextShowTime(), firstShow);

    EXPECT_TRUE(manager->showInterstitialIfAvailable());
    EXPECT_EQ(manager->GetInterstitialNextShowTime(), firstShow); // только запрошен
    manager->now += 2;
    provider->Send(ads::Event::InterstitialOpened);
    EXPECT_EQ(manager->GetInterstitialNextShowTime(), manager->now + 100);
    manager->now += 50;
    provider->Send(ads::Event::InterstitialClosed); // пауза - от закрытия, а не от начала показа
    EXPECT_EQ(manager->GetInterstitialNextShowTime(), manager->now + 100);
    manager->now += 10;
    provider->Send(ads::Event::RewardedVideoRewarded);
    EXPECT_EQ(manager->GetInterstitialNextShowTime(), manager->now + 100);
}

// провайдеру уходит время самого менеджера: и в проверку статусов, и в загрузку (от него считается интервал)
TEST(TestSDK, AdsManager_PassesItsTime) {
    auto manager = std::make_shared<ads_test::ClockManager>();
    auto provider = ads_test::AddProvider(manager);
    manager->tryLoadInterstitial();
    manager->tryLoadRewardedVideo();
    EXPECT_EQ(provider->intPreCheckTime, manager->now);
    EXPECT_EQ(provider->rewPreCheckTime, manager->now);

    provider->Send(ads::Event::InterstitialFailedToLoad);
    provider->Send(ads::Event::RewardedVideoFailedToLoad);
    provider->tryLoadInterstitial(manager->now + 1, manager->now); // интервал ещё не прошёл
    provider->tryLoadRewardedVideo(manager->now + 1);
    EXPECT_EQ(provider->intLoads, 1);
    EXPECT_EQ(provider->rewLoads, 1);
    provider->tryLoadInterstitial(manager->now + 2, manager->now);
    provider->tryLoadRewardedVideo(manager->now + 2);
    EXPECT_EQ(provider->intLoads, 2);
    EXPECT_EQ(provider->rewLoads, 2);
}

// «загружена» — если загружена хотя бы у одного, на любом месте в списке; форматы независимы
TEST(TestSDK, AdsManager_LoadedAtAnyProvider) {
    for (std::size_t loaded = 0; loaded < 3; ++loaded) {
        auto manager = std::make_shared<ads::Manager>();
        manager->SetIntersitialShowDelay(0);
        std::vector<std::shared_ptr<ads_test::FakeProvider>> providers;
        for (int i = 0; i < 3; ++i) providers.push_back(ads_test::AddProvider(manager));
        EXPECT_FALSE(manager->isInterstitialLoaded());
        EXPECT_FALSE(manager->isRewardedVideoLoaded());

        providers[loaded]->Send(ads::Event::RewardedVideoLoaded);
        EXPECT_TRUE(manager->isRewardedVideoLoaded()) << "loaded = " << loaded;
        EXPECT_FALSE(manager->isInterstitialLoaded());
        EXPECT_FALSE(manager->isReadyShowInterstitial());

        providers[loaded]->Send(ads::Event::InterstitialLoaded);
        EXPECT_TRUE(manager->isInterstitialLoaded()) << "loaded = " << loaded;
        EXPECT_TRUE(manager->isReadyShowInterstitial());

        EXPECT_TRUE(manager->showRewardedVideoIfAvailable()); // видео на экране — уже не «загружена»
        EXPECT_FALSE(manager->isRewardedVideoLoaded());
        EXPECT_TRUE(manager->isInterstitialLoaded());
    }
}

// показы подряд: первый провайдер, потом второй, а когда первый загрузит снова — опять первый
TEST(TestSDK, AdsManager_ShowsInTurn) {
    auto manager = std::make_shared<ads_test::ClockManager>();
    manager->SetIntersitialShowDelay(100);
    auto first = ads_test::AddProvider(manager);
    auto second = ads_test::AddProvider(manager);
    const auto shows = [&] { return std::vector<int>{ first->intShows, second->intShows, first->rewShows, second->rewShows }; };
    const auto show = [&] {
        manager->now = manager->GetInterstitialNextShowTime();
        const bool interstitial = manager->showInterstitialIfAvailable();
        return manager->showRewardedVideoIfAvailable() && interstitial;
    };
    for (const auto& provider : { first, second }) {
        provider->Send(ads::Event::InterstitialLoaded);
        provider->Send(ads::Event::RewardedVideoLoaded);
    }

    EXPECT_TRUE(show());
    EXPECT_EQ(shows(), (std::vector<int>{ 1, 0, 1, 0 }));
    first->Send(ads::Event::InterstitialClosed);
    first->Send(ads::Event::RewardedVideoClosed);
    EXPECT_TRUE(show());
    EXPECT_EQ(shows(), (std::vector<int>{ 1, 1, 1, 1 }));
    second->Send(ads::Event::InterstitialClosed);
    second->Send(ads::Event::RewardedVideoClosed);
    EXPECT_FALSE(show()); // загруженных не осталось
    EXPECT_EQ(shows(), (std::vector<int>{ 1, 1, 1, 1 }));

    first->Send(ads::Event::InterstitialLoaded);
    first->Send(ads::Event::RewardedVideoLoaded);
    EXPECT_TRUE(show());
    EXPECT_EQ(shows(), (std::vector<int>{ 2, 1, 2, 1 }));
}

// Interstitial загружена у одной сети, видео — у другой: каждый формат показывает и догружает своя
TEST(TestSDK, AdsManager_FormatsAtDifferentProviders) {
    auto manager = std::make_shared<ads::Manager>();
    manager->SetIntersitialShowDelay(0);
    auto first = ads_test::AddProvider(manager);
    auto second = ads_test::AddProvider(manager);
    first->Send(ads::Event::RewardedVideoLoaded);
    second->Send(ads::Event::InterstitialLoaded);

    manager->tryLoadInterstitial();
    manager->tryLoadRewardedVideo();
    EXPECT_EQ(first->intLoads, 1);
    EXPECT_EQ(first->rewLoads, 0);
    EXPECT_EQ(second->intLoads, 0);
    EXPECT_EQ(second->rewLoads, 0);

    EXPECT_TRUE(manager->showInterstitialIfAvailable());
    EXPECT_TRUE(manager->showRewardedVideoIfAvailable());
    EXPECT_EQ(first->intShows, 0);
    EXPECT_EQ(first->rewShows, 1);
    EXPECT_EQ(second->intShows, 1);
    EXPECT_EQ(second->rewShows, 0);
}

// одна сеть не инициализировалась, другая никогда не загружает — третья грузит и показывает
TEST(TestSDK, AdsManager_BrokenProvidersDoNotStopTheNext) {
    auto manager = std::make_shared<ads_test::ClockManager>();
    manager->SetIntersitialShowDelay(0);
    auto notInited = ads_test::AddProvider(manager);
    auto failing = ads_test::AddProvider(manager);
    auto working = ads_test::AddProvider(manager);
    notInited->inited = false;

    for (int round = 1; round <= 3; ++round) {
        manager->now += 10;
        manager->tryLoadInterstitial();
        manager->tryLoadRewardedVideo();
        failing->Send(ads::Event::InterstitialFailedToLoad);
        failing->Send(ads::Event::RewardedVideoFailedToLoad);
        working->Send(ads::Event::InterstitialLoaded);
        working->Send(ads::Event::RewardedVideoLoaded);
        EXPECT_TRUE(manager->showInterstitialIfAvailable());
        EXPECT_TRUE(manager->showRewardedVideoIfAvailable());
        working->Send(ads::Event::InterstitialClosed);
        working->Send(ads::Event::RewardedVideoClosed);
        EXPECT_EQ(working->intShows, round);
        EXPECT_EQ(working->rewShows, round);
        EXPECT_EQ(failing->intLoads, round); // неудача не мешает пробовать снова
        EXPECT_EQ(failing->rewLoads, round);
    }
    EXPECT_EQ(notInited->intLoads + notInited->rewLoads + notInited->intShows + notInited->rewShows, 0);
    EXPECT_EQ(failing->intShows + failing->rewShows, 0);
}

// награда от любого провайдера, не только первого; слушатель не обязателен. Остальные события видео отсчёт не трогают
TEST(TestSDK, AdsManager_RewardOfAnyProviderRestartsDelay) {
    auto manager = std::make_shared<ads_test::ClockManager>();
    manager->SetIntersitialShowDelay(100);
    ads_test::AddProvider(manager);
    auto second = ads_test::AddProvider(manager);
    const auto nextShow = manager->GetInterstitialNextShowTime();
    manager->now = nextShow + 5;
    for (const auto event : { ads::Event::RewardedVideoLoaded, ads::Event::RewardedVideoOpened, ads::Event::RewardedVideoStarted,
        ads::Event::RewardedVideoCompleted, ads::Event::RewardedVideoClosed, ads::Event::RewardedVideoFailedToLoad,
        ads::Event::RewardedVideoFailedToShow, ads::Event::RewardedVideoLeftApplication }) {
        second->Send(event);
        EXPECT_EQ(manager->GetInterstitialNextShowTime(), nextShow) << "event = " << static_cast<int>(event);
    }
    second->Send(ads::Event::RewardedVideoRewarded);
    EXPECT_EQ(manager->GetInterstitialNextShowTime(), manager->now + 100);
}

// показ сорвался - пауза не начинается, и следующая попытка сразу показывает рекламу другой сети
TEST(TestSDK, AdsManager_FailedShowGoesToNextProvider) {
    auto manager = std::make_shared<ads_test::ClockManager>();
    manager->SetIntersitialShowDelay(100);
    auto first = ads_test::AddProvider(manager);
    auto second = ads_test::AddProvider(manager);
    first->Send(ads::Event::InterstitialLoaded);
    second->Send(ads::Event::InterstitialLoaded);
    const auto nextShow = manager->GetInterstitialNextShowTime();
    manager->now = nextShow + 5;

    EXPECT_TRUE(manager->showInterstitialIfAvailable());
    EXPECT_FALSE(manager->isReadyShowInterstitial()); // судьба первого показа ещё неизвестна
    EXPECT_FALSE(manager->showInterstitialIfAvailable());
    first->Send(ads::Event::InterstitialFailedToShow);
    EXPECT_EQ(manager->GetInterstitialNextShowTime(), nextShow);
    EXPECT_EQ(second->intShows, 0); // сам менеджер ничего не показывает: момент выбирает игра

    manager->now += 3;
    EXPECT_TRUE(manager->showInterstitialIfAvailable());
    EXPECT_EQ(first->intShows, 1);
    EXPECT_EQ(second->intShows, 1);
    second->Send(ads::Event::InterstitialOpened);
    EXPECT_EQ(manager->GetInterstitialNextShowTime(), manager->now + 100);
}

// показ состоялся (сеть сообщила об открытии или только о закрытии) - пауза от этого события, поздний срыв её не отменяет
TEST(TestSDK, AdsManager_ConfirmedShowKeepsDelay) {
    for (const auto confirm : { ads::Event::InterstitialOpened, ads::Event::InterstitialClosed }) {
        auto manager = std::make_shared<ads_test::ClockManager>();
        manager->SetIntersitialShowDelay(100);
        auto provider = ads_test::AddProvider(manager);
        provider->Send(ads::Event::InterstitialLoaded);
        manager->now = manager->GetInterstitialNextShowTime();
        EXPECT_TRUE(manager->showInterstitialIfAvailable());
        manager->now += 7;
        const auto nextShow = manager->now + 100;
        provider->Send(confirm);
        manager->now += 7;
        EXPECT_EQ(manager->GetInterstitialNextShowTime(), nextShow) << "confirm = " << static_cast<int>(confirm);
        provider->Send(ads::Event::InterstitialFailedToShow);
        EXPECT_EQ(manager->GetInterstitialNextShowTime(), nextShow) << "confirm = " << static_cast<int>(confirm);
    }
}

// срыв без показа (до первого показа) ничего не меняет, а отсчёт от награды не теряется
TEST(TestSDK, AdsManager_FailedShowKeepsOtherDelays) {
    auto manager = std::make_shared<ads_test::ClockManager>();
    manager->SetIntersitialShowDelay(100);
    auto provider = ads_test::AddProvider(manager);
    const auto nextShow = manager->GetInterstitialNextShowTime();
    manager->now += 50;
    provider->Send(ads::Event::InterstitialFailedToShow);
    EXPECT_EQ(manager->GetInterstitialNextShowTime(), nextShow);

    provider->Send(ads::Event::RewardedVideoRewarded);
    const auto afterReward = manager->now + 100;
    provider->Send(ads::Event::InterstitialLoaded);
    manager->now = afterReward;
    EXPECT_TRUE(manager->showInterstitialIfAvailable());
    provider->Send(ads::Event::InterstitialFailedToShow);
    EXPECT_EQ(manager->GetInterstitialNextShowTime(), afterReward);
}

// слушатель, получив срыв, уже может показать рекламу другой сети
TEST(TestSDK, AdsManager_ListenerMayShowNextOnFailure) {
    class Retry : public ads::EventListener {
    public:
        ads::Manager* manager = nullptr;
        bool shown = false;
        void onAdEvent(ads::Event Event) override {
            if (ads::Event::InterstitialFailedToShow == Event) shown = manager->showInterstitialIfAvailable();
        }
    } listener;
    auto manager = std::make_shared<ads_test::ClockManager>();
    listener.manager = manager.get();
    manager->SetEventListener(&listener);
    auto first = ads_test::AddProvider(manager);
    auto second = ads_test::AddProvider(manager);
    first->Send(ads::Event::InterstitialLoaded);
    second->Send(ads::Event::InterstitialLoaded);
    manager->now = manager->GetInterstitialNextShowTime();
    EXPECT_TRUE(manager->showInterstitialIfAvailable());
    first->Send(ads::Event::InterstitialFailedToShow);
    EXPECT_TRUE(listener.shown);
    EXPECT_EQ(second->intShows, 1);
}

// Пока показ не закончился, вторая реклама не открывается, даже если паузы между показами нет: ни до ответа сети, ни
// после Opened. Закрытие запрет снимает
TEST(TestSDK, AdsManager_NoSecondShowUntilTheFirstEnds) {
    auto manager = std::make_shared<ads_test::ClockManager>();
    manager->SetIntersitialShowDelay(0);
    auto first = ads_test::AddProvider(manager);
    auto second = ads_test::AddProvider(manager);
    first->Send(ads::Event::InterstitialLoaded);
    second->Send(ads::Event::InterstitialLoaded);
    const auto refused = [&] { return !manager->isReadyShowInterstitial() && !manager->showInterstitialIfAvailable(); };

    EXPECT_TRUE(manager->showInterstitialIfAvailable());
    EXPECT_TRUE(refused());
    manager->now += 10;
    EXPECT_TRUE(refused());
    first->Send(ads::Event::InterstitialOpened);
    EXPECT_TRUE(refused());
    manager->now += 60;
    EXPECT_TRUE(refused());
    EXPECT_EQ(second->intShows, 0);

    first->Send(ads::Event::InterstitialClosed);
    EXPECT_TRUE(manager->showInterstitialIfAvailable());
    EXPECT_EQ(first->intShows, 1);
    EXPECT_EQ(second->intShows, 1);
}

// сеть промолчала о показе - через 15 секунд, а после Opened через 3 минуты рекламу показывает другая
TEST(TestSDK, AdsManager_SilentNetworkDoesNotStopAds) {
    for (const bool opened : { false, true }) {
        for (const ads::timeMS delay : { 0, 10 }) { // от паузы приложения срок не зависит
            auto manager = std::make_shared<ads_test::ClockManager>();
            manager->SetIntersitialShowDelay(delay);
            auto silent = ads_test::AddProvider(manager);
            auto working = ads_test::AddProvider(manager);
            silent->Send(ads::Event::InterstitialLoaded);
            working->Send(ads::Event::InterstitialLoaded);
            manager->now = manager->GetInterstitialNextShowTime();
            EXPECT_TRUE(manager->showInterstitialIfAvailable());
            manager->now += 14;
            EXPECT_FALSE(manager->showInterstitialIfAvailable());
            if (opened) {
                silent->Send(ads::Event::InterstitialOpened);
                manager->now += 179;
                EXPECT_FALSE(manager->showInterstitialIfAvailable()) << "delay = " << delay;
            }
            ++manager->now;
            EXPECT_TRUE(manager->isReadyShowInterstitial()) << "opened = " << opened << ", delay = " << delay;
            EXPECT_TRUE(manager->showInterstitialIfAvailable()) << "opened = " << opened << ", delay = " << delay;
            EXPECT_EQ(silent->intShows, 1);
            EXPECT_EQ(working->intShows, 1);

            // её молчание следующим показам не мешает: запрет снимает закрытие второй рекламы
            working->Send(ads::Event::InterstitialClosed);
            working->Send(ads::Event::InterstitialLoaded);
            manager->now += delay;
            EXPECT_TRUE(manager->showInterstitialIfAvailable()) << "opened = " << opened << ", delay = " << delay;
            EXPECT_EQ(working->intShows, 2);
        }
    }
}

// ответ пришёл позже срока - реклама всё же на экране, вторая не открывается; Opened после закрытия запрета не ставит
TEST(TestSDK, AdsManager_LateOpened) {
    auto manager = std::make_shared<ads_test::ClockManager>();
    manager->SetIntersitialShowDelay(0);
    auto first = ads_test::AddProvider(manager);
    auto second = ads_test::AddProvider(manager);
    first->Send(ads::Event::InterstitialLoaded);
    second->Send(ads::Event::InterstitialLoaded);
    EXPECT_TRUE(manager->showInterstitialIfAvailable());
    manager->now += 20;
    first->Send(ads::Event::InterstitialOpened);
    EXPECT_FALSE(manager->showInterstitialIfAvailable());
    first->Send(ads::Event::InterstitialClosed);
    first->Send(ads::Event::InterstitialOpened);
    EXPECT_TRUE(manager->showInterstitialIfAvailable());
    EXPECT_EQ(second->intShows, 1);
}

// остальные события запрет не снимают: загрузка у другой сети, видео за награду
TEST(TestSDK, AdsManager_OtherEventsDoNotEndTheShow) {
    auto manager = std::make_shared<ads_test::ClockManager>();
    manager->SetIntersitialShowDelay(0);
    auto first = ads_test::AddProvider(manager);
    auto second = ads_test::AddProvider(manager);
    first->Send(ads::Event::InterstitialLoaded);
    EXPECT_TRUE(manager->showInterstitialIfAvailable());
    for (const auto event : { ads::Event::InterstitialFailedToLoad, ads::Event::RewardedVideoLoaded, ads::Event::RewardedVideoOpened,
        ads::Event::RewardedVideoRewarded, ads::Event::RewardedVideoClosed, ads::Event::RewardedVideoFailedToShow,
        ads::Event::InterstitialLoaded }) {
        second->Send(event);
        EXPECT_FALSE(manager->showInterstitialIfAvailable()) << "event = " << static_cast<int>(event);
    }
    first->Send(ads::Event::InterstitialClosed);
    EXPECT_TRUE(manager->showInterstitialIfAvailable());
    EXPECT_EQ(second->intShows, 1);
}

// сеть отвечает прямо из вызова показа (так бывает на Android и iOS): ответ не теряется
TEST(TestSDK, AdsManager_AnswerInsideTheShow) {
    class Failing : public ads_test::FakeProvider {
    public:
        using ads_test::FakeProvider::FakeProvider;
    protected:
        void v_showInterstitial() override { ++intShows; eventCallback(ads::Event::InterstitialFailedToShow); }
    };
    auto manager = std::make_shared<ads_test::ClockManager>();
    auto failing = std::make_shared<Failing>(manager);
    manager->addProvider(failing);
    auto working = ads_test::AddProvider(manager);
    failing->Send(ads::Event::InterstitialLoaded);
    working->Send(ads::Event::InterstitialLoaded);
    manager->now = manager->GetInterstitialNextShowTime();
    EXPECT_TRUE(manager->showInterstitialIfAvailable());
    EXPECT_TRUE(manager->showInterstitialIfAvailable());
    EXPECT_EQ(failing->intShows, 1);
    EXPECT_EQ(working->intShows, 1);
}

// Во время показа другая сеть грузит блок под следующий показ - через паузу, а не «показ просрочен» (самый дешёвый)
TEST(TestSDK, AdsManager_LoadDuringTheShowChoosesTheUnitOfTheNext) {
    auto manager = std::make_shared<ads_test::ClockManager>();
    manager->SetIntersitialShowDelay(100);
    auto showing = ads_test::AddProvider(manager);
    auto other = std::make_shared<ads_test::FakeProvider>(manager);
    other->addInterstitialUnit("low", 60);
    other->addInterstitialUnit("high", 120);
    manager->addProvider(other);
    showing->Send(ads::Event::InterstitialLoaded);
    manager->now = manager->GetInterstitialNextShowTime() + 5;
    EXPECT_TRUE(manager->showInterstitialIfAvailable());
    manager->tryLoadInterstitial();
    EXPECT_EQ(other->loadedUnits, std::vector<std::string>{ "high" });
}

#endif // __AKK0RD_SDK_ADS_TEST_H__
