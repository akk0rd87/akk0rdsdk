#ifndef __AKK0RD_SDK_GDPR_POLICYMANAGER_H__
#define __AKK0RD_SDK_GDPR_POLICYMANAGER_H__

#include <functional>

namespace GDPRConsentPolicy {
    class Manager {
    public:
        void initialize(
            std::function<void(void)> consentGatheredCallback,
            std::function<void(void)> privacyOptionsRequiredCallback
        ) {
            consentGatheredFunc = std::move(consentGatheredCallback);
            privacyOptionsRequiredFunc = std::move(privacyOptionsRequiredCallback);
            requestConsent();
        }

        virtual void showPrivacyOptionsForm() = 0;

        // Спросить согласие ещё раз, если ответа так и не было (первый запрос при старте не дошёл - не было сети -,
        // формы не было, реклама не запущена): те же колбэки, что дал initialize. Если согласие уже пришло или
        // initialize не вызывали - ничего не делает. Новое (2026-12-14, Pixel Tanks): кто не зовёт - всё как раньше.
        virtual void requestConsentAgain() {}

        // Придержать форму согласия (hold = true): ответ сервера «нужна форма», пришедший, пока форма придержана, не
        // показывает её, а запоминается; снято (hold = false) - запомненная форма показывается сразу, один раз. Нужно
        // игре, чтобы окно не открылось посреди боя (запрос асинхронный: при медленной сети ответ приходит, когда бой
        // уже идёт). Уже показанную форму не прячет. Ответ «формы не нужно» (согласие уже есть, закон не требует) не
        // ждёт: колбэки initialize приходят как раньше. Можно звать с любого потока, до initialize и после. Новое
        // (2026-12-14, Pixel Tanks): кто не зовёт - всё как раньше.
        //
        // Кто позвал holdConsentForm хоть раз (с любым значением), у того форма грузится отдельно от показа (2026-12-15,
        // Pixel Tanks): форма, загруженная по сети, пока она придержана, не показывается, а ждёт снятия удержания и
        // показывается тогда сразу, без сети. Без этого форма, которую начали грузить в меню, показывалась бы поверх
        // боя, начатого за время загрузки. Кто не зовёт - форма грузится и показывается одним вызовом UMP, как раньше.
        // requestConsentAgain ничего не делает, пока форма грузится, ждёт снятия удержания или на экране: второй
        // запрос не открывает вторую форму поверх первой.
        //
        // iOS: кто позвал holdConsentForm хоть раз, у того удержание держит и окно App Tracking Transparency (2026-12-16,
        // Pixel Tanks): запрос ATT, пришедший при удержании (после формы или сразу по согласию из кэша), ждёт снятия
        // удержания и идёт тогда; пока системное окно ATT на экране, consentFormOnScreen - true. Колбэк согласия, как и
        // раньше, приходит после ответа на ATT. Кто не зовёт - ATT как раньше, сразу.
        virtual void holdConsentForm(bool hold) { (void)hold; }

        // Форма согласия или окно настроек конфиденциальности (showPrivacyOptionsForm) на экране: от показа до
        // закрытия игроком (или ошибки показа); на iOS у того, кто держит форму (holdConsentForm), - и окно ATT. Игре - стоять и молчать под ним, как под рекламой: на iOS форма -
        // контроллер поверх окна SDL, клавиатура и геймпад под ней доходят до игры. Можно спрашивать с любого потока
        // каждый кадр (флаг, без вызова платформы). Где формы нет (Windows) - всегда false. Новое (2026-12-15, Pixel
        // Tanks): кто не спрашивает - всё как раньше.
        virtual bool consentFormOnScreen() { return false; }
    protected:
        Manager() {}
        void onGDPRConsentGathered() {
            consentGatheredFunc();
        }

        void setPrivacyOptionsRequired() {
            privacyOptionsRequiredFunc();
        }

        virtual void requestConsent() = 0;
    private:
        std::function<void(void)> consentGatheredFunc = {};
        std::function<void(void)> privacyOptionsRequiredFunc = {};
        Manager(const Manager& rhs) = delete; // Копирующий: конструктор
        Manager(Manager&& rhs) = delete; // Перемещающий: конструктор
        Manager& operator= (const Manager& rhs) = delete; // Оператор копирующего присваивания
        Manager& operator= (Manager&& rhs) = delete; // Оператор перемещающего присваивания
    };

    Manager& getManagerInstance();
}


#endif