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
        virtual void holdConsentForm(bool hold) { (void)hold; }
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