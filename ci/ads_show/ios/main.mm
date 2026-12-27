// Показы рекламы на симуляторе iOS (../scenario.h). Сценарий - первый аргумент запуска
#import <UIKit/UIKit.h>
#import <WebKit/WebKit.h>
#import <GoogleMobileAds/GoogleMobileAds.h>
#import <objc/runtime.h>
#include <cstdlib>
#include <memory>
#include <string>
#include "../scenario.h"

void ads_show::print(const char* line) {
    std::fprintf(stderr, "%s\n", line);
    std::fflush(stderr);
}

@interface iAdMobInterstitial : NSObject // framework/ads/admob/ios/impladmobios.mm
+ (instancetype)defaultInterstitial;
@end

static void printError(const char *where, NSError *error) {
    ads_show::print([NSString stringWithFormat:@"ADS        error, %s: %@ %ld %@", where, error.domain, (long)error.code,
        error.localizedDescription].UTF8String);
}

// Адаптеры SDK сообщают только, что показ сорвался. Тесту нужна и причина: пишем её в лог перед вызовом самого адаптера
static void logErrorOf(Class adapterClass, SEL failed, const char *where) {
    Method method = class_getInstanceMethod(adapterClass, failed);
    auto old = (void (*)(id, SEL, id, NSError *))method_getImplementation(method);
    method_setImplementation(method, imp_implementationWithBlock(^(id adapter, id ad, NSError *error) {
        printError(where, error);
        old(adapter, failed, ad, error);
    }));
}

static ads_show::Scenario *runningScenario;

static void watchLoads(Class adapterClass, const char *network) {
    const SEL load = NSSelectorFromString(@"Load");
    const std::string name = network;
    Method method = class_getInstanceMethod(adapterClass, load);
    auto old = (void (*)(id, SEL))method_getImplementation(method);
    method_setImplementation(method, imp_implementationWithBlock(^(id adapter) {
        runningScenario->onLoad(name);
        old(adapter, load);
    }));
}

// Yandex сообщает об инициализации когда угодно, на медленном телефоне - через секунды. Здесь - всегда поздно, когда
// реклама уже загружена: начатую загрузку и показ это сбивать не должно
static void delayYandexInitialization() {
    const SEL initialize = NSSelectorFromString(@"initializeSDKWithCompletionHandler:");
    Method method = class_getClassMethod(NSClassFromString(@"YMAYandexAds"), initialize);
    auto old = (void (*)(id, SEL, void (^)(void)))method_getImplementation(method);
    method_setImplementation(method, imp_implementationWithBlock(^(id sdk, void (^done)(void)) {
        old(sdk, initialize, ^{
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
                ads_show::print("ADS        Yandex is initialized");
                done();
            });
        });
    }));
}

static void logShowErrors() {
    const SEL show = NSSelectorFromString(@"Show");
    Method method = class_getInstanceMethod(iAdMobInterstitial.class, show);
    auto oldShow = (void (*)(id, SEL))method_getImplementation(method);
    method_setImplementation(method, imp_implementationWithBlock(^(NSObject *adapter) {
        GADInterstitialAd *ad = [adapter valueForKey:@"interstitial"];
        UIViewController *root = UIApplication.sharedApplication.delegate.window.rootViewController;
        NSError *error = nil;
        if (ad && ![ad canPresentFromRootViewController:root error:&error]) {
            printError("AdMob canPresent", error);
        }
        oldShow(adapter, show);
    }));

    logErrorOf(iAdMobInterstitial.class, @selector(ad:didFailToPresentFullScreenContentWithError:), "AdMob");
    logErrorOf(NSClassFromString(@"iYandexInterstitial"), NSSelectorFromString(@"interstitialAd:didFailToShowWithError:"), "Yandex");
}

// Реклама Yandex - веб-страница, и крестик, где бы он ни был нарисован, вызывает в ней mraid.close() (стандарт MRAID).
// Если просто убрать её контроллер, сеть закрытия не заметит и события не пришлёт
static void closeMraid(UIView *view) {
    if ([view isKindOfClass:WKWebView.class]) {
        [(WKWebView *)view evaluateJavaScript:@"window.mraid && mraid.close(); null" completionHandler:nil];
    }
    for (UIView *child in view.subviews) {
        closeMraid(child);
    }
}

@interface AdsShowDelegate : UIResponder <UIApplicationDelegate>
@property (strong, nonatomic) UIWindow *window;
@end

@implementation AdsShowDelegate {
    std::unique_ptr<ads_show::Scenario> scenario;
    NSDate *closeAt; // когда закрыть рекламу, которая сейчас на экране
    bool closing;    // уже закрываем
    int shown;
    UIViewController *screen; // экран рекламы на прошлом шаге
    NSDate *lastStep;
}

- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)launchOptions {
    application.idleTimerDisabled = YES;
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.window.rootViewController = [[UIViewController alloc] init];
    [self.window makeKeyAndVisible];

    NSArray<NSString *> *arguments = NSProcessInfo.processInfo.arguments;
    NSString *name = arguments.count > 1 ? arguments[1] : @"admob";
    const bool broken = [name isEqualToString:@"broken"];
    delayYandexInitialization();
    logShowErrors();
    watchLoads(iAdMobInterstitial.class, "AdMob");
    watchLoads(NSClassFromString(@"iYandexInterstitial"), "Yandex");
    scenario = std::make_unique<ads_show::Scenario>(name.UTF8String, "ca-app-pub-3940256099942544/4411468910", "demo-interstitial-yandex");
    runningScenario = scenario.get();
    [NSTimer scheduledTimerWithTimeInterval:0.05 repeats:YES block:^(NSTimer *timer) {
        if (broken) { // загруженная реклама AdMob пропадает до показа: адаптер обязан сообщить, что показ не состоялся
            [[iAdMobInterstitial defaultInterstitial] setValue:nil forKey:@"interstitial"];
        }
        [self logStep];
        if (!self->scenario->tick()) {
            std::exit(0);
        }
        [self closeAd];
    }];
    return YES;
}

// Ход показа глазами приложения: экран рекламы появился и ушёл, главный поток стоял (медленная машина)
- (void)logStep {
    const double pause = lastStep ? -lastStep.timeIntervalSinceNow : 0;
    lastStep = NSDate.date;
    if (pause > 1.5) {
        scenario->say("main thread was busy for " + std::to_string(int(pause * 10) / 10.0).substr(0, 4) + " s");
    }
    UIViewController *now = self.window.rootViewController.presentedViewController;
    if (now != screen) {
        scenario->say(now ? std::string("screen ") + NSStringFromClass(now.class).UTF8String : "screen is gone");
        screen = now;
    }
}

// Экран рекламы - контроллер сети поверх нашего. О закрытии сообщает сама сеть
- (void)closeAd {
    UIViewController *root = self.window.rootViewController;
    if (!root.presentedViewController) {
        closeAt = nil;
        closing = false;
    }
    else if (!closeAt) {
        closeAt = [NSDate dateWithTimeIntervalSinceNow:shown++ == 0 ? ads_show::firstHoldSeconds : ads_show::nextHoldSeconds];
    }
    else if (closeAt.timeIntervalSinceNow < 0 && closing) {
        scenario->cannotClose();
    }
    else if (closeAt.timeIntervalSinceNow < 0) {
        closing = true;
        scenario->say("closing");
        closeAt = [NSDate dateWithTimeIntervalSinceNow:8]; // к этому времени её на экране быть не должно
        if ([NSStringFromClass(root.presentedViewController.class) hasPrefix:@"MobileAdsCore."]) {
            closeMraid(root.presentedViewController.view);
        }
        else {
            [root dismissViewControllerAnimated:YES completion:nil];
        }
    }
}
@end

int main(int argc, char *argv[]) {
    @autoreleasepool {
        return UIApplicationMain(argc, argv, nil, NSStringFromClass(AdsShowDelegate.class));
    }
}
