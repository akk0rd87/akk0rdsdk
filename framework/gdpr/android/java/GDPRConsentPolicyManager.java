package org.akkord.lib;

import android.util.Log;

import com.google.android.ump.ConsentForm;
import com.google.android.ump.ConsentInformation;
import com.google.android.ump.ConsentInformation.OnConsentInfoUpdateSuccessListener;
import com.google.android.ump.ConsentInformation.OnConsentInfoUpdateFailureListener;
import com.google.android.ump.ConsentRequestParameters;
import com.google.android.ump.ConsentForm.OnConsentFormDismissedListener;
import com.google.android.ump.UserMessagingPlatform;
import java.util.concurrent.atomic.AtomicBoolean;

public class GDPRConsentPolicyManager {
    private static final AtomicBoolean isMobileAdsInitializeCalled = new AtomicBoolean(false);
    private static final String TAG = "SDL";
    private static org.akkord.lib.GDPRConsentPolicyObserver gdprConsentPolicyObserver = null;
    private static ConsentInformation consentInformation = null;
    private static native void GDPRCallback(int Code);
    // HoldForm: the form held back (written on any thread); once it has been called (holdUsed), the form is loaded apart
    // from its show, and one loaded while held is kept (formLoaded, the UI thread only) till the hold is let go
    private static volatile boolean formHeld = false;
    private static volatile boolean holdUsed = false;
    private static ConsentForm formLoaded = null;
    // A form loading, kept or on screen (the split way only): RequestAgain asks nothing meanwhile
    private static volatile boolean formBusy = false;

    public static final int GDPR_CONSENT_GATHERED = 0;
    public static final int PRIVACY_OPTIONS_REQUIRED = 1;
    // The consent's form or the privacy options' on screen, and gone (Manager::consentFormOnScreen)
    public static final int FORM_SHOWN = 2;
    public static final int FORM_GONE = 3;

    private static void private_GDPRConsentReceived() {
        try {
            if (isMobileAdsInitializeCalled.getAndSet(true)) {
                return;
            }

            try {
                GDPRCallback(GDPR_CONSENT_GATHERED);
            } catch (UnsatisfiedLinkError e) {
                Utils.handleException(e, "private_GDPRConsentReceived: GDPRCallback");
            }

            if(null != gdprConsentPolicyObserver) {
                gdprConsentPolicyObserver.onGDPRConsentGathered();
            }
        }
        catch(Exception e) {
            Utils.handleException(e, "private_GDPRConsentReceived");
        }
    }

    private static void private_SetPrivacyOptionsRequired() {
        try {
            try {
                GDPRCallback(PRIVACY_OPTIONS_REQUIRED);
            } catch (UnsatisfiedLinkError e) {
                Utils.handleException(e, "private_SetPrivacyOptionsRequired: GDPRCallback");
            }

            if(null != gdprConsentPolicyObserver) {
                gdprConsentPolicyObserver.setPrivacyOptionsRequired();
            }
        }
        catch(Exception e) {
            Utils.handleException(e, "private_SetPrivacyOptionsRequired");
        }
    }

    public static void setObserver(org.akkord.lib.GDPRConsentPolicyObserver observer) {
        gdprConsentPolicyObserver = observer;
    }

    public static void Initialize() {
        try {
            private_Initialize();
        }
        catch(Exception e) {
            Utils.handleException(e, "Initialize");
        }
    }

    // Asks again if the consent has not come since Initialize (its request found no network): nothing once it has come
    // (the ads are started) or before Initialize. The same callbacks: GDPR_CONSENT_GATHERED once, as after Initialize.
    // Nor while a form is loading, waits for the hold to go or is on screen: a second answer would open a second form.
    public static void RequestAgain() {
        try {
            if (consentInformation == null || isMobileAdsInitializeCalled.get()) {
                return;
            }
            if (formBusy) {
                Log.d(TAG, "GDPRConsentPolicyManager: RequestAgain - a form is on its way or on screen, not asked");
                return;
            }
            Log.d(TAG, "GDPRConsentPolicyManager: RequestAgain");
            private_Request();
        }
        catch(Exception e) {
            Utils.handleException(e, "RequestAgain");
        }
    }

    // Holds the consent form back (hold = true): a "form needed" answer that comes meanwhile does not show it but is
    // kept; released (hold = false), the kept form is shown at once, once. A game keeps the window out of a battle with
    // it (the request is asynchronous: on a slow network its answer comes when the battle is already on). A form already
    // shown stays; an answer that needs no form (the consent there, no law asking) does not wait - the callbacks come as
    // before. Any thread, before Initialize and after. New (2026-12-14, Pixel Tanks): nothing changes for who never calls it.
    // Called once (either way), the form is loaded apart from its show (2026-12-15): one whose load ends while held is
    // kept too and shown when released, at once - a form begun in a menu does not come up over a battle begun meanwhile.
    public static void HoldForm(final boolean hold) {
        try {
            holdUsed = true;
            formHeld = hold;  // at once: an answer or a load on its way sees it (and checks it again on the UI thread)
            org.akkord.lib.Utils.GetContext().runOnUiThread(() -> {
                try {
                    if (formHeld || formLoaded == null) {
                        return;
                    }
                    final ConsentForm form = formLoaded;
                    formLoaded = null;
                    Log.d(TAG, "GDPRConsentPolicyManager: the held form is shown");
                    private_ShowForm(form);
                }
                catch(Exception e) {
                    formBusy = false;
                    private_TellForm(FORM_GONE);
                    Utils.handleException(e, "HoldForm: runOnUiThread");
                }
            });
        }
        catch(Exception e) {
            Utils.handleException(e, "HoldForm");
        }
    }

    public static void ShowPrivacyOptionsForm() {
        try {
            org.akkord.lib.Utils.GetContext().runOnUiThread(() -> {
                try {
                    private_TellForm(FORM_SHOWN);
                    UserMessagingPlatform.showPrivacyOptionsForm(
                        org.akkord.lib.Utils.GetContext(),
                        formError -> {
                            private_TellForm(FORM_GONE);
                            if (formError != null) {
                                Log.d(TAG, "showPrivacyOptionsForm: error: " + formError.getMessage());
                            }
                        }
                    );
                }
                catch(Exception e) {
                    private_TellForm(FORM_GONE);
                    Utils.handleException(e, "ShowPrivacyOptionsForm: runOnUiThread");
                }
            });
        }
        catch(Exception e) {
            Utils.handleException(e, "ShowPrivacyOptionsForm");
        }
    }

    private static void private_Initialize() {
        Log.d(TAG, "GDPRConsentPolicyManager: Initialize");
        isMobileAdsInitializeCalled.set(false);
        private_Request();
    }

    private static void private_Request() {
        //ConsentDebugSettings debugSettings = new ConsentDebugSettings.Builder(org.akkord.lib.Utils.GetContext())
        //    .setDebugGeography(ConsentDebugSettings.DebugGeography.DEBUG_GEOGRAPHY_EEA)
        //    .addTestDeviceHashedId("42C1FEAB41C4B5C89BEA61FD2014F48B")
        //    .build();


        // Set tag for under age of consent. false means users are not under age
        // of consent.
        ConsentRequestParameters params = new ConsentRequestParameters
            .Builder()
            .setTagForUnderAgeOfConsent(false)
            //.setConsentDebugSettings(debugSettings)
            .build();

        consentInformation = UserMessagingPlatform.getConsentInformation(org.akkord.lib.Utils.GetContext());
        consentInformation.requestConsentInfoUpdate(
            org.akkord.lib.Utils.GetContext(),
            params,
            (OnConsentInfoUpdateSuccessListener) () -> {
                if (!holdUsed) {
                    private_LoadAndShowForm();  // as it always was: HoldForm never called
                    return;
                }
                // HoldForm called: the form loaded apart from its show, decided on the UI thread, where the hold is released
                org.akkord.lib.Utils.GetContext().runOnUiThread(() -> {
                    try {
                        if (consentInformation.getConsentStatus() != ConsentInformation.ConsentStatus.REQUIRED) {
                            private_LoadAndShowForm();  // no form to show: the callbacks at once, as always
                            return;
                        }
                        private_LoadForm();
                    }
                    catch(Exception e) {
                        formBusy = false;
                        Utils.handleException(e, "requestConsentInfoUpdate: held");
                    }
                });
            },
            (OnConsentInfoUpdateFailureListener) requestConsentError -> {
            // Consent gathering failed.
            Log.w(TAG, String.format("%s: %s",
                requestConsentError.getErrorCode(),
                requestConsentError.getMessage()));
            });

        if (consentInformation.canRequestAds()) {
            private_GDPRConsentReceived();
            Log.d(TAG, "GDPR: consentInformation.canRequestAds returned true");
        } else {
            Log.d(TAG, "GDPR: consentInformation.canRequestAds returned false");
        }
    }

    // The form where the answer wants it, then the callbacks (the dismissed listener comes at once without a form)
    private static void private_LoadAndShowForm() {
        UserMessagingPlatform.loadAndShowConsentFormIfRequired(
            org.akkord.lib.Utils.GetContext(),
            (OnConsentFormDismissedListener) loadAndShowError -> {
                if (loadAndShowError != null) {
                    // Consent gathering failed.
                    Log.w(TAG, String.format("%s: %s",
                        loadAndShowError.getErrorCode(),
                        loadAndShowError.getMessage()));
                }

                // Consent has been gathered.
                if (consentInformation.canRequestAds()) {
                    Log.d(TAG, "GDPR: Consent has been gathered from callback function");
                    private_GDPRConsentReceived();
                }

                if (isPrivacyOptionsRequired()) {
                    private_SetPrivacyOptionsRequired();
                }
            }
        );
    }

    // The split way (HoldForm called; the UI thread): the form loaded; held when the load ends - kept for HoldForm(false),
    // otherwise shown at once
    private static void private_LoadForm() {
        if (formBusy) {
            Log.d(TAG, "GDPR: a consent form is on its way or on screen already");
            return;
        }
        formBusy = true;
        UserMessagingPlatform.loadConsentForm(
            org.akkord.lib.Utils.GetContext(),
            form -> {
                try {
                    if (formHeld) {
                        Log.d(TAG, "GDPR: the consent form is held, shown when released");
                        formLoaded = form;
                        return;
                    }
                    private_ShowForm(form);
                }
                catch(Exception e) {
                    formBusy = false;
                    private_TellForm(FORM_GONE);
                    Utils.handleException(e, "loadConsentForm");
                }
            },
            loadError -> {
                formBusy = false;
                private_FormDone(loadError.getErrorCode(), loadError.getMessage());
            }
        );
    }

    // A loaded form shown (the UI thread); the same callbacks after it as private_LoadAndShowForm's
    private static void private_ShowForm(ConsentForm form) {
        private_TellForm(FORM_SHOWN);
        form.show(
            org.akkord.lib.Utils.GetContext(),
            (OnConsentFormDismissedListener) showError -> {
                formBusy = false;
                private_TellForm(FORM_GONE);
                if (showError != null) {
                    private_FormDone(showError.getErrorCode(), showError.getMessage());
                } else {
                    private_FormDone(0, null);
                }
            }
        );
    }

    // After a form of the split way: what private_LoadAndShowForm's listener does (message null: no error)
    private static void private_FormDone(int errorCode, String message) {
        if (message != null) {
            Log.w(TAG, String.format("%s: %s", errorCode, message));
        }
        if (consentInformation.canRequestAds()) {
            Log.d(TAG, "GDPR: Consent has been gathered from callback function");
            private_GDPRConsentReceived();
        }
        if (isPrivacyOptionsRequired()) {
            private_SetPrivacyOptionsRequired();
        }
    }

    private static void private_TellForm(int code) {
        try {
            GDPRCallback(code);
        } catch (UnsatisfiedLinkError e) {
            Utils.handleException(e, "private_TellForm: GDPRCallback");
        }
    }

    private static boolean isPrivacyOptionsRequired() {
        return consentInformation.getPrivacyOptionsRequirementStatus() == ConsentInformation.PrivacyOptionsRequirementStatus.REQUIRED;
    }
}