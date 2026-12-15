#include "basewrapper.h"
#include <atomic>
#include <jni.h>
#include "../gdpr_consentpolicymanager.h"
#include "core/platformwrapper/android/android_wrapper.h"
#include "core/platformwrapper/android/android_jni_ref.h"

namespace GDPRConsentPolicy {
    class AndroidGDPRManager : public GDPRConsentPolicy::Manager {
    public:
        void onGDPRConsentGatheredFromJava() {
            onGDPRConsentGathered();
        }

        void setPrivacyOptionsRequiredFromJava() {
            setPrivacyOptionsRequired();
        }

        // The form (or the privacy options') shown or gone: Java tells it on the UI thread, the game asks on its own
        void formOnScreenFromJava(bool on) { formOnScreen.store(on); }

        virtual bool consentFormOnScreen() override { return formOnScreen.load(); }
    private:
        std::atomic<bool> formOnScreen{false};

        JNIEnv* getJNIEnv() {
            return AndroidWrapper::GetJNIEnv();
        }

        // A static method of GDPRConsentPolicyManager: the class's reference freed after the call (it was left at every
        // call before), a failed lookup's Java exception cleared (a JNI call with one pending aborts a debug build)
        void callStatic(const char* method) { callStaticWith(method, "()V"); }

        // The same with the arguments of the method's JNI signature (HoldForm: "(Z)V", a jboolean)
        template <class... Args>
        void callStaticWith(const char* method, const char* signature, Args... args) {
            auto env = getJNIEnv();
            const AndroidLocalRef<jclass> gdprManager(env, env->FindClass("org/akkord/lib/GDPRConsentPolicyManager"));
            if (!gdprManager) {
                env->ExceptionClear();
                logError("gdprManager not Found");
                return;
            }
            jmethodID id = env->GetStaticMethodID(gdprManager.get(), method, signature);
            if (!id) {
                env->ExceptionClear();
                logError("%s Java method not Found", method);
                return;
            }
            env->CallStaticVoidMethod(gdprManager.get(), id, args...);
            if (AndroidJavaExceptionCleared(env)) {
                logError("GDPRConsentPolicyManager.%s threw an exception", method);
            }
        }

        virtual void requestConsent() override { callStatic("Initialize"); }

        virtual void showPrivacyOptionsForm() override { callStatic("ShowPrivacyOptionsForm"); }

        virtual void requestConsentAgain() override { callStatic("RequestAgain"); }

        virtual void holdConsentForm(bool hold) override {
            callStaticWith("HoldForm", "(Z)V", static_cast<jboolean>(hold ? JNI_TRUE : JNI_FALSE));
        }
    };
}

static GDPRConsentPolicy::AndroidGDPRManager androidGDPRManager;

GDPRConsentPolicy::Manager& GDPRConsentPolicy::getManagerInstance() {
    return androidGDPRManager;
}

extern "C" {
    JNIEXPORT void JNICALL Java_org_akkord_lib_GDPRConsentPolicyManager_GDPRCallback(JNIEnv*, jclass, jint Code) {
        switch (Code) {
        case 0: androidGDPRManager.onGDPRConsentGatheredFromJava(); break;
        case 1: androidGDPRManager.setPrivacyOptionsRequiredFromJava(); break;
        case 2: androidGDPRManager.formOnScreenFromJava(true); break;   // FORM_SHOWN
        case 3: androidGDPRManager.formOnScreenFromJava(false); break;  // FORM_GONE
        default:
            break;
        }
    }
}