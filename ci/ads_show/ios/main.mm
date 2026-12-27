// Показы рекламы на симуляторе iOS (../scenario.h). Сценарий - первый аргумент запуска
#import <UIKit/UIKit.h>
#import <WebKit/WebKit.h>
#include <cstdlib>
#include <memory>
#include "../scenario.h"

void ads_show::print(const char* line) {
    std::fprintf(stderr, "%s\n", line);
    std::fflush(stderr);
}

@interface iAdMobInterstitial : NSObject // framework/ads/admob/ios/impladmobios.mm
+ (instancetype)defaultInterstitial;
@end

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
}

- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)launchOptions {
    application.idleTimerDisabled = YES;
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.window.rootViewController = [[UIViewController alloc] init];
    [self.window makeKeyAndVisible];

    NSArray<NSString *> *arguments = NSProcessInfo.processInfo.arguments;
    NSString *name = arguments.count > 1 ? arguments[1] : @"admob";
    const bool broken = [name isEqualToString:@"broken"];
    scenario = std::make_unique<ads_show::Scenario>(name.UTF8String, "ca-app-pub-3940256099942544/4411468910", "demo-interstitial-yandex");
    [NSTimer scheduledTimerWithTimeInterval:0.05 repeats:YES block:^(NSTimer *timer) {
        if (broken) { // загруженная реклама AdMob пропадает до показа: адаптер обязан сообщить, что показ не состоялся
            [[iAdMobInterstitial defaultInterstitial] setValue:nil forKey:@"interstitial"];
        }
        if (!self->scenario->tick()) {
            std::exit(0);
        }
        [self closeAd];
    }];
    return YES;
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
