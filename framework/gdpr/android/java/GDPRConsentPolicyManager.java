package org.akkord.lib;

import android.util.Log;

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

    public static final int GDPR_CONSENT_GATHERED = 0;
    public static final int PRIVACY_OPTIONS_REQUIRED = 1;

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
    public static void RequestAgain() {
        try {
            if (consentInformation == null || isMobileAdsInitializeCalled.get()) {
                return;
            }
            Log.d(TAG, "GDPRConsentPolicyManager: RequestAgain");
            private_Request();
        }
        catch(Exception e) {
            Utils.handleException(e, "RequestAgain");
        }
    }

    public static void ShowPrivacyOptionsForm() {
        try {
            org.akkord.lib.Utils.GetContext().runOnUiThread(() -> {
                try {
                    UserMessagingPlatform.showPrivacyOptionsForm(
                        org.akkord.lib.Utils.GetContext(),
                        formError -> {
                            if (formError != null) {
                                Log.d(TAG, "showPrivacyOptionsForm: error: " + formError.getMessage());
                            }
                        }
                    );
                }
                catch(Exception e) {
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
            (OnConsentInfoUpdateSuccessListener) () -> UserMessagingPlatform.loadAndShowConsentFormIfRequired(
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
            ),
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

    private static boolean isPrivacyOptionsRequired() {
        return consentInformation.getPrivacyOptionsRequirementStatus() == ConsentInformation.PrivacyOptionsRequirementStatus.REQUIRED;
    }
}