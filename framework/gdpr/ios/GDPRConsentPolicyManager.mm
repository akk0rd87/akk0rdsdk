#include <atomic>
#include <UserMessagingPlatform/UserMessagingPlatform.h>
#import <AppTrackingTransparency/AppTrackingTransparency.h>
#include "../gdpr_consentpolicymanager.h"
#include "core/platformwrapper/ios/ios_rootviewcontroller.h"

namespace GDPRConsentPolicy {
    class iOSGDPRManager : public GDPRConsentPolicy::Manager {
    private:
        std::atomic<bool> callBackSent;

        void sendCallback() {
            if(!callBackSent.exchange(true)) {
                onGDPRConsentGathered();
            }
        }

        // Окно ATT показывается до инициализации рекламы (до сбора данных для трекинга).
        // Запрос, сделанный не в активном состоянии приложения (например, во время запуска или пока
        // закрывается форма UMP), система молча отбрасывает: окна нет, ответ сразу NotDetermined.
        // Поэтому ждём UIApplicationStateActive и повторяем запрос, если окно так и не появилось.
        void requestTrackingAuthorizationIfNeeded(void (^completion)(void), int attemptsLeft = 3) {
            if (!completion) {
                return;
            }

            if (@available(iOS 14, *)) {
                dispatch_async(dispatch_get_main_queue(), ^{
                    if (ATTrackingManager.trackingAuthorizationStatus != ATTrackingManagerAuthorizationStatusNotDetermined
                        || attemptsLeft <= 0) {
                        completion();
                        return;
                    }

                    // Удержание формы держит и ATT (holdConsentForm звали - holdUsed): системное окно не встаёт посреди
                    // боя; запрос ждёт снятия удержания (releaseHeldTracking)
                    if (holdUsed.load() && formHeld.load()) {
                        NSLog(@"GDPR: App Tracking Transparency is held with the consent form, asked when released");
                        keepTracking(completion, attemptsLeft);
                        return;
                    }

                    if (UIApplication.sharedApplication.applicationState != UIApplicationStateActive) {
                        __block id observer = [NSNotificationCenter.defaultCenter
                            addObserverForName:UIApplicationDidBecomeActiveNotification
                                        object:nil
                                         queue:NSOperationQueue.mainQueue
                                    usingBlock:^(__unused NSNotification *note) {
                                        [NSNotificationCenter.defaultCenter removeObserver:observer];
                                        requestTrackingAuthorizationIfNeeded(completion, attemptsLeft);
                                    }];
                        return;
                    }

                    // Окно ATT на экране - как форма (consentFormOnScreen): игре стоять и молчать под ним. Только у тех, кто
                    // держит форму (holdUsed): у остальных флаг значит то же, что раньше
                    if (holdUsed.load()) {
                        formOnScreen.store(true);
                    }
                    [ATTrackingManager requestTrackingAuthorizationWithCompletionHandler:^(ATTrackingManagerAuthorizationStatus status) {
                        if (holdUsed.load()) {
                            formOnScreen.store(false);
                        }
                        if (status == ATTrackingManagerAuthorizationStatusNotDetermined) {
                            // окно не показалось — повторим чуть позже
                            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
                                requestTrackingAuthorizationIfNeeded(completion, attemptsLeft - 1);
                            });
                            return;
                        }
                        completion();
                    }];
                });
                return;
            }

            completion();
        }

        virtual void requestConsent() override {
            callBackSent.store(false);
            request();
        }

        // Ещё раз, если согласие так и не пришло (запрос при старте не дошёл - не было сети): тот же путь, колбэк -
        // один раз, как после initialize. Пришло - ничего; пришло и ждёт ответа на ATT (canRequestAds) - тоже.
        // Пока форма грузится, ждёт снятия удержания или на экране (formBusy) - тоже ничего: второй ответ открыл бы
        // вторую форму поверх первой.
        virtual void requestConsentAgain() override {
            if (!requestedOnce.load() || callBackSent.load() || UMPConsentInformation.sharedInstance.canRequestAds) {
                return;
            }
            if (formBusy.load()) {
                NSLog(@"GDPR: a consent form is on its way or on screen - not asked again");
                return;
            }
            request();
        }

        std::atomic<bool> requestedOnce{false};

        void request() {
            requestedOnce.store(true);
            // Create a UMPRequestParameters object.
            UMPRequestParameters *parameters = [[UMPRequestParameters alloc] init];
            // Set tag for under age of consent. NO means users are not under age of consent.
            parameters.tagForUnderAgeOfConsent = NO;

#if defined(DEBUG)
            // Проверка формы согласия на устройстве не из ЕЭЗ (только в отладочной сборке), аргументами запуска:
            //   -UMPDebugTestDeviceId <id>  — устройство считается находящимся в ЕЭЗ; id печатает в журнал сам UMP
            //                                 («To enable debug mode for this device, set: ...»)
            //   -UMPResetConsent YES        — забыть прежний ответ, чтобы форма показалась снова
            NSUserDefaults *arguments = NSUserDefaults.standardUserDefaults;
            NSString *testDeviceId = [arguments stringForKey:@"UMPDebugTestDeviceId"];
            if (testDeviceId.length > 0) {
                UMPDebugSettings *debugSettings = [[UMPDebugSettings alloc] init];
                debugSettings.testDeviceIdentifiers = @[testDeviceId];
                debugSettings.geography = UMPDebugGeographyEEA;
                parameters.debugSettings = debugSettings;
            }
            if ([arguments boolForKey:@"UMPResetConsent"]) {
                [UMPConsentInformation.sharedInstance reset];
            }
#endif

            // Request an update for the consent information.
            [UMPConsentInformation.sharedInstance
                requestConsentInfoUpdateWithParameters:parameters
                    completionHandler:^(NSError *_Nullable requestConsentError) {
                        if (requestConsentError) {
                            // Consent gathering failed.
                            NSLog(@"Error: %@", requestConsentError.localizedDescription);
                            return;
                        }

                        if (!holdUsed.load()) {
                            presentFormIfRequired();  // как было всегда: holdConsentForm не звали
                            return;
                        }
                        // holdConsentForm звали: форма грузится отдельно от показа, решается на главной очереди, где
                        // удержание снимают. Форма не нужна - колбэки сразу, как всегда.
                        dispatch_async(dispatch_get_main_queue(), ^{
                            if (UMPConsentInformation.sharedInstance.consentStatus != UMPConsentStatusRequired) {
                                presentFormIfRequired();
                                return;
                            }
                            loadForm();
                        });
                    }];

            // Согласие уже получено при прошлом запуске: реклама не ждёт сети (и работает без неё),
            // но всё равно только после ответа на ATT.
            if (UMPConsentInformation.sharedInstance.canRequestAds) {
                requestTrackingAuthorizationIfNeeded(^{
                    sendCallback();
                });
            }
        }

        // Удержание формы (holdConsentForm): флаг - с любого потока. Позвали хоть раз (holdUsed) - форма грузится
        // отдельно от показа; загруженная при удержании ждёт его снятия (formLoaded - только на главной очереди;
        // держится keepForm/takeForm: файл собирают и без ARC - шаблон AkkordSDLApp, Pixel Tanks).
        std::atomic<bool> formHeld{false};
        std::atomic<bool> holdUsed{false};
        UMPConsentForm *formLoaded = nil;

        void keepForm(UMPConsentForm *form) {
#if __has_feature(objc_arc)
            formLoaded = form;
#else
            [formLoaded release];
            formLoaded = [form retain];
#endif
        }

        // Запомненная форма, отданная вызывающему (без ARC - autorelease: живёт до конца прохода главной очереди)
        UMPConsentForm *takeForm() {
            UMPConsentForm *form = formLoaded;
            formLoaded = nil;
#if __has_feature(objc_arc)
            return form;
#else
            return [form autorelease];
#endif
        }

        // Форма грузится, ждёт снятия удержания или на экране (путь holdUsed): requestConsentAgain не спрашивает
        std::atomic<bool> formBusy{false};
        // Форма согласия или настроек конфиденциальности на экране (consentFormOnScreen)
        std::atomic<bool> formOnScreen{false};

        virtual bool consentFormOnScreen() override { return formOnScreen.load(); }

        virtual void holdConsentForm(bool hold) override {
            holdUsed.store(true);
            formHeld.store(hold);  // сразу: ответ или загрузка, что уже в пути, его увидят (и проверят на главной очереди)
            dispatch_async(dispatch_get_main_queue(), ^{
                if (formHeld.load()) {
                    return;
                }
                if (formLoaded == nil) {
                    releaseHeldTracking();  // формы нет - отложенный запрос ATT, если он ждёт
                    return;
                }
                UMPConsentForm *form = takeForm();
                NSLog(@"GDPR: the held consent form is shown");
                presentForm(form);  // ATT, если нужен, - после неё (afterFormHandling)
            });
        }

        // Запрос ATT, отложенный удержанием (только главная очередь): блок завершения и оставшиеся попытки. Без ARC блок
        // копируется и отпускается руками (как форма в keepForm)
        void (^trackingHeld)(void) = nil;
        int trackingHeldAttempts = 0;

        void keepTracking(void (^completion)(void), int attemptsLeft) {
#if __has_feature(objc_arc)
            trackingHeld = completion;
#else
            if (trackingHeld) {
                Block_release(trackingHeld);
            }
            trackingHeld = Block_copy(completion);
#endif
            trackingHeldAttempts = attemptsLeft;
        }

        // Удержание снято: отложенный запрос ATT идёт теперь (главная очередь)
        void releaseHeldTracking() {
            if (!trackingHeld) {
                return;
            }
            void (^completion)(void) = trackingHeld;
            trackingHeld = nil;
            NSLog(@"GDPR: the held App Tracking Transparency request is asked");
            requestTrackingAuthorizationIfNeeded(completion, trackingHeldAttempts);
#if !__has_feature(objc_arc)
            Block_release(completion);  // requestTrackingAuthorizationIfNeeded скопировал его в свои блоки
#endif
        }

        // Путь holdUsed (главная очередь): загрузить форму; удержана к концу загрузки - запомнить до снятия удержания,
        // иначе показать сразу. Ошибка загрузки - как ошибка loadAndPresentIfRequired: в журнал, колбэков нет.
        void loadForm() {
            if (formBusy.exchange(true)) {
                NSLog(@"GDPR: a consent form is on its way or on screen already");
                return;
            }
            [UMPConsentForm loadWithCompletionHandler:^(UMPConsentForm *_Nullable form, NSError *_Nullable loadError) {
                dispatch_async(dispatch_get_main_queue(), ^{
                    if (loadError || !form) {
                        formBusy.store(false);
                        NSLog(@"Error: %@", loadError.localizedDescription);
                        return;
                    }
                    if (formHeld.load()) {
                        NSLog(@"GDPR: the consent form is held, shown when released");
                        keepForm(form);
                        return;
                    }
                    presentForm(form);
                });
            }];
        }

        // Загруженная форма - на экран (главная очередь); после неё - то же, что после loadAndPresentIfRequired
        void presentForm(UMPConsentForm *form) {
            UIViewController *rootController = akkordRootViewController();
            if (!rootController) {
                formBusy.store(false);
                afterFormHandling();
                return;
            }
            formOnScreen.store(true);
            [form presentFromViewController:rootController
                completionHandler:^(NSError *_Nullable dismissError) {
                    (void)form;  // блок держит форму, пока она на экране (с ARC и без)
                    formOnScreen.store(false);
                    formBusy.store(false);
                    if (dismissError) {
                        NSLog(@"Error: %@", dismissError.localizedDescription);
                        return;
                    }
                    afterFormHandling();
                }];
        }

        // После формы (или без неё): ATT и колбэк согласия, если рекламу уже можно; кнопка настроек, если нужна
        void afterFormHandling() {
            if (UMPConsentInformation.sharedInstance.canRequestAds) {
                requestTrackingAuthorizationIfNeeded(^{
                    sendCallback();
                });
            }

            if(isPrivacyOptionsRequired()) {
                setPrivacyOptionsRequired();
            }
        }

        // Форма, где ответ её требует, затем колбэки (формы не нужно - сразу)
        void presentFormIfRequired() {
            // Looked up here (not captured when requestConsent() was called) because
            // this completion fires after a network round trip; on SwiftUI's
            // scene-based lifecycle, requestConsent() typically runs from
            // application(_:didFinishLaunchingWithOptions:), before any window
            // exists, so a value captured up front would still be nil here.
            UIViewController *rootController = akkordRootViewController();
            if (!rootController) {
                // No form to present without a root view controller, but ads can
                // still be unlocked if one isn't actually required.
                afterFormHandling();
                return;
            }

            [UMPConsentForm loadAndPresentIfRequiredFromViewController:rootController
                completionHandler:^(NSError *loadAndPresentError) {
                    if (loadAndPresentError) {
                        // Consent gathering failed.
                        NSLog(@"Error: %@", loadAndPresentError.localizedDescription);
                        return;
                    }

                    afterFormHandling();
                }];
        }

        virtual void showPrivacyOptionsForm() override {
            auto *rootController = akkordRootViewController();
            formOnScreen.store(true);
            [UMPConsentForm presentPrivacyOptionsFormFromViewController:rootController
                completionHandler:^(NSError *_Nullable formError) {
                    formOnScreen.store(false);
                    if (formError) {
                        // Handle the error.
                        NSLog(@"Error: %@", formError.localizedDescription);
                    }
                }
            ];
        }

        bool isPrivacyOptionsRequired() {
            return UMPPrivacyOptionsRequirementStatusRequired == UMPConsentInformation.sharedInstance.privacyOptionsRequirementStatus;
        }
    };
}

static GDPRConsentPolicy::iOSGDPRManager iosGDPRManager;

GDPRConsentPolicy::Manager& GDPRConsentPolicy::getManagerInstance() {
    return iosGDPRManager;
}