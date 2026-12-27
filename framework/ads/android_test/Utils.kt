package org.akkord.lib

import android.app.Activity

// Подмена org.akkord.lib.Utils для юнит-тестов (в пути классов тестов стоит раньше настоящего): тот пишет ошибки в
// Crashlytics, а Firebase на JVM не запущен. Активность задаёт тест, ошибки складываются в список
class Utils {
    companion object {
        const val TAG = "SDL"

        var activity: Activity? = null
        val errors = mutableListOf<String>()

        @JvmStatic
        fun GetContext(): Activity? = activity

        @JvmStatic
        fun handleException(e: Throwable?, details: String) { errors += "$details: $e" }

        @JvmStatic
        fun logFirebaseInterstitialShow(providerName: String, interstitialId: String?) {}

        @JvmStatic
        fun logFirebaseRewardedVideoShow(providerName: String, rewardedVideoId: String?) {}

        @JvmStatic
        fun logFirebaseRewardedVideoRewarded(providerName: String, rewardedVideoId: String?) {}
    }
}
