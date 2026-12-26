package org.akkord.lib

import android.app.Activity
import android.content.pm.PackageManager
import android.os.Handler
import android.os.Looper
import android.util.Log
import com.google.android.libraries.ads.mobile.sdk.MobileAds
import com.google.android.libraries.ads.mobile.sdk.common.AdLoadCallback
import com.google.android.libraries.ads.mobile.sdk.common.AdRequest
import com.google.android.libraries.ads.mobile.sdk.common.FullScreenContentError
import com.google.android.libraries.ads.mobile.sdk.common.LoadAdError
import com.google.android.libraries.ads.mobile.sdk.common.RequestConfiguration
import com.google.android.libraries.ads.mobile.sdk.initialization.InitializationConfig
import com.google.android.libraries.ads.mobile.sdk.initialization.InitializationStatus
import com.google.android.libraries.ads.mobile.sdk.initialization.OnAdapterInitializationCompleteListener
import com.google.android.libraries.ads.mobile.sdk.interstitial.InterstitialAd
import com.google.android.libraries.ads.mobile.sdk.interstitial.InterstitialAdEventCallback
import com.google.android.libraries.ads.mobile.sdk.rewarded.OnUserEarnedRewardListener
import com.google.android.libraries.ads.mobile.sdk.rewarded.RewardItem
import com.google.android.libraries.ads.mobile.sdk.rewarded.RewardedAd
import com.google.android.libraries.ads.mobile.sdk.rewarded.RewardedAdEventCallback
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch

private external fun adCallback(eventType: Int)
private external fun initCallback(code: Int)

// AdMob на GMA Next-Gen SDK (ads-mobile-sdk). Его колбэки приходят с фоновых потоков, поэтому каждый переносится на UI-поток
// (onUiThread): и состояние адаптера, и события игре живут только там, по порядку.
class AdMobAdapter {
    private class MyInterstitialCallback : AdLoadCallback<InterstitialAd> {
        override fun onAdLoaded(ad: InterstitialAd) = onUiThread("MyInterstitialCallback.onAdLoaded") {
            mInterstitialAd = ad
            Log.d(getTag(), "AdMob: onAdLoaded")
            interstitialCallbackLocal(EVENT_INTERSTITIAL_LOADED)
        }

        override fun onAdFailedToLoad(adError: LoadAdError) = onUiThread("MyInterstitialCallback.onAdFailedToLoad") {
            // Handle the error
            mInterstitialAd = null
            Log.d(getTag(), "AdMob: onAdFailedToLoad")
            interstitialCallbackLocal(EVENT_INTERSTITIAL_FAILED_TO_LOAD)
        }
    }

    private class MyInterstitialContentCallback : InterstitialAdEventCallback {
        override fun onAdDismissedFullScreenContent() = onUiThread("MyInterstitialContentCallback.onAdDismissedFullScreenContent") {
            // Called when fullscreen content is dismissed.
            mInterstitialAd = null
            Log.d(getTag(), "AdMob: onAdDismissedFullScreenContent")
            interstitialCallbackLocal(EVENT_INTERSTITIAL_CLOSED)
        }

        override fun onAdFailedToShowFullScreenContent(fullScreenContentError: FullScreenContentError) = onUiThread("MyInterstitialContentCallback.onAdFailedToShowFullScreenContent") {
            // Called when fullscreen content failed to show.
            mInterstitialAd = null
            Log.d(getTag(), "AdMob: onAdFailedToShowFullScreenContent")
            interstitialCallbackLocal(EVENT_INTERSTITIAL_FAILED_TO_SHOW)
        }

        override fun onAdShowedFullScreenContent() = onUiThread("MyInterstitialContentCallback.onAdShowedFullScreenContent") {
            // Called when fullscreen content is shown.
            // Make sure to set your reference to null so you don't
            // show it a second time.
            mInterstitialAd = null
            // Opened, не Closed: реклама на экране, игра должна знать, что её не видно (пауза, звук).
            // Следующая грузится после onAdDismissedFullScreenContent (Closed).
            interstitialCallbackLocal(EVENT_INTERSTITIAL_OPENED)
            Log.d(getTag(), "AdMob: onAdShowedFullScreenContent")
        }
    }

    private class MyRewardedCallback : AdLoadCallback<RewardedAd>, OnUserEarnedRewardListener {
        override fun onAdFailedToLoad(adError: LoadAdError) = onUiThread("MyRewardedCallback.onAdFailedToLoad") {
            // Handle the error.
            Log.d(getTag(), "AdMob: onAdFailedToLoad: ${adError.message}")
            mRewardedAd = null
            rewardedVideoCallbackLocal(EVENT_REWARDEDVIDEO_FAILED_TO_LOAD)
        }

        override fun onAdLoaded(ad: RewardedAd) = onUiThread("MyRewardedCallback.onAdLoaded") {
            mRewardedAd = ad
            Log.d(getTag(), "AdMob: onAdLoaded")
            rewardedVideoCallbackLocal(EVENT_REWARDEDVIDEO_LOADED)
        }

        //
        // OnUserEarnedRewardListener Callback
        //
        override fun onUserEarnedReward(reward: RewardItem) = onUiThread("MyRewardedCallback.onUserEarnedReward") {
            Log.d(getTag(), "AdMob: onUserEarnedReward")
            Utils.logFirebaseRewardedVideoRewarded(ADS_SOURCE, RewardedVideoUnitID)
            rewardedVideoCallbackLocal(EVENT_REWARDEDVIDEO_REWARDED)
            mRewardedAd = null
        }
    }

    private class MyRewardedContentCallback : RewardedAdEventCallback {
        override fun onAdShowedFullScreenContent() = onUiThread("MyRewardedContentCallback.onAdShowedFullScreenContent") {
            Log.d(getTag(), "AdMob: onAdShowedFullScreenContent")
            mRewardedAd = null
            rewardedVideoCallbackLocal(EVENT_REWARDEDVIDEO_STARTED)
        }

        override fun onAdFailedToShowFullScreenContent(fullScreenContentError: FullScreenContentError) = onUiThread("MyRewardedContentCallback.onAdFailedToShowFullScreenContent") {
            // Called when ad fails to show.
            Log.d(getTag(), "AdMob: onAdFailedToShowFullScreenContent")
            mRewardedAd = null
            rewardedVideoCallbackLocal(EVENT_REWARDEDVIDEO_FAILED_TO_SHOW)
        }

        override fun onAdDismissedFullScreenContent() = onUiThread("MyRewardedContentCallback.onAdDismissedFullScreenContent") {
            // Called when ad is dismissed.
            // Don't forget to set the ad reference to null so you
            // don't show the ad a second time.
            mRewardedAd = null
            Log.d(getTag(), "AdMob: onAdDismissedFullScreenContent")
            rewardedVideoCallbackLocal(EVENT_REWARDEDVIDEO_CLOSED)
        }
    }

    companion object : OnAdapterInitializationCompleteListener {
        private const val ADS_SOURCE = "ads_admob"
        private const val APPLICATION_ID_META = "com.google.android.gms.ads.APPLICATION_ID"

        private val mInterstitialCallbackListener: MyInterstitialCallback by lazy { MyInterstitialCallback() }
        private val mInterstitialContentCallback: MyInterstitialContentCallback by lazy { MyInterstitialContentCallback() }
        private val mRewardedCallback: MyRewardedCallback by lazy { MyRewardedCallback() }
        private val mRewardedContentCallback: MyRewardedContentCallback by lazy { MyRewardedContentCallback() }

        private const val INIT_SUCCESS = 0
        private const val INIT_ERROR = 1

        private var mInterstitialAd: InterstitialAd? = null
        private var mRewardedAd: RewardedAd? = null

        private var InterstitialUnitID: String? = null
        private var RewardedVideoUnitID: String? = null

        // пишет фоновый поток инициализации, читает поток игры
        @Volatile
        private var mAdMobInitializationCompleted = false

        // Настройки запросов (возрастной рейтинг и т.п.): задать до создания ads::AdMob, они уходят в SDK вместе с
        // инициализацией. MobileAds.setRequestConfiguration до неё звать нельзя - бросит исключение.
        @JvmStatic
        @Volatile
        var requestConfiguration: RequestConfiguration? = null

        private val uiHandler: Handler by lazy { Handler(Looper.getMainLooper()) }

        private fun onUiThread(where: String, block: () -> Unit) {
            uiHandler.post {
                try {
                    block()
                } catch (e: Exception) {
                    Utils.handleException(e, where)
                }
            }
        }

        // Инициализация закончена, адаптеры медиации отчитались. Готовность не выводится из adapterStatusMap: сам SDK к
        // этому моменту уже работает, а карта говорит об адаптерах - без медиации она может быть и пустой.
        override fun onAdapterInitializationComplete(status: InitializationStatus) =
            onUiThread("onAdapterInitializationComplete") {
                for ((name, adapter) in status.adapterStatusMap) {
                    Log.d(getTag(), "AdMob: adapter $name: ${adapter.initializationState} ${adapter.description}")
                }
                Log.d(getTag(), "AdMob: onAdapterInitializationComplete")
                mAdMobInitializationCompleted = true
                initCallbackLocal(INIT_SUCCESS)
            }

        private fun adCallbackLocal(eventType: Int, format: AdFormat) {
            try {
                adCallback(eventType)
            } catch (e: Exception) {
                Utils.handleException(e, "adCallbackLocal")
            } catch (e: UnsatisfiedLinkError) {
                Utils.handleException(e, "adCallbackLocal")
            }
            try {
                AdsEventsListener.onAdEvent?.invoke(format, eventType)
            } catch (e: Exception) {
                Utils.handleException(e, "adCallbackLocal onAdEvent")
            } catch (e: UnsatisfiedLinkError) {
                Utils.handleException(e, "adCallbackLocal onAdEvent")
            }
        }

        private fun interstitialCallbackLocal(eventType: Int) = adCallbackLocal(eventType, AdFormat.Interstitial)
        private fun rewardedVideoCallbackLocal(eventType: Int) = adCallbackLocal(eventType, AdFormat.RewardedVideo)

        private fun initCallbackLocal(code: Int) {
            try {
                initCallback(code)
            } catch (e: Exception) {
                Utils.handleException(e, "initCallbackLocal")
            } catch (e: UnsatisfiedLinkError) {
                Utils.handleException(e, "initCallbackLocal")
            }
        }

        @JvmStatic
        fun initialize() {
            try {
                Log.d(getTag(), "AdMob: initialize")
                val initializationListener = this
                mAdMobInitializationCompleted = false
                CoroutineScope(Dispatchers.IO).launch {
                    try {
                        val config = InitializationConfig.Builder(getApplicationId())
                        requestConfiguration?.let { config.setRequestConfiguration(it) }
                        MobileAds.initialize(getContext(), config.build(), initializationListener)
                    } catch (e: Exception) {
                        Utils.handleException(e, "initialize: background")
                        initCallbackLocal(INIT_ERROR)
                    }
                }
            } catch (e: Exception) {
                Utils.handleException(e, "initialize")
                initCallbackLocal(INIT_ERROR)
            }
        }

        @JvmStatic
        fun interstitialSetUnitId(id: String) {
            try {
                Log.d(getTag(), "AdMob: interstitialSetUnitId")
                InterstitialUnitID = id
            } catch (e: Exception) {
                Utils.handleException(e, "interstitialSetUnitId")
            }
        }

        @JvmStatic
        fun rewardedVideoSetUnitId(id: String) {
            try {
                Log.d(getTag(), "AdMob: rewardedVideoSetUnitId")
                RewardedVideoUnitID = id
            } catch (e: Exception) {
                Utils.handleException(e, "rewardedVideoSetUnitId")
            }
        }

        @JvmStatic
        fun interstitialLoad() {
            try {
                Log.d(getTag(), "AdMob: interstitialLoad")
                mInterstitialAd = null

                if (mAdMobInitializationCompleted) {
                    getContext().runOnUiThread(Runnable {
                        try {
                            InterstitialUnitID?.let { unitId ->
                                InterstitialAd.load(
                                    AdRequest.Builder(unitId).build(),
                                    mInterstitialCallbackListener
                                )
                            }
                        } catch (e: Exception) {
                            Utils.handleException(e, "interstitialLoad: runOnUiThread")
                            interstitialCallbackLocal(EVENT_INTERSTITIAL_FAILED_TO_LOAD)
                        }
                    })
                } else {
                    // если SDK не проинициализировано, имитируем, как будто загрузка прошла неуспешно
                    interstitialCallbackLocal(EVENT_INTERSTITIAL_FAILED_TO_LOAD)
                }
            } catch (e: Exception) {
                Utils.handleException(e, "interstitialLoad")
                interstitialCallbackLocal(EVENT_INTERSTITIAL_FAILED_TO_LOAD)
            }
        }

        @JvmStatic
        fun rewardedVideoLoad() {
            try {
                Log.d(getTag(), "AdMob: rewardedVideoLoad")
                mRewardedAd = null

                if (mAdMobInitializationCompleted) {
                    getContext().runOnUiThread(Runnable {
                        try {
                            RewardedVideoUnitID?.let { unitId ->
                                RewardedAd.load(
                                    AdRequest.Builder(unitId).build(),
                                    mRewardedCallback
                                )
                            }
                        } catch (e: Exception) {
                            Utils.handleException(e, "rewardedVideoLoad: runOnUiThread")
                            rewardedVideoCallbackLocal(EVENT_REWARDEDVIDEO_FAILED_TO_LOAD)
                        }
                    })
                } else {
                    // если SDK не проинициализировано, имитурем, как будто загрузка прошла неуспешно
                    rewardedVideoCallbackLocal(EVENT_REWARDEDVIDEO_FAILED_TO_LOAD)
                }
            } catch (e: Exception) {
                Utils.handleException(e, "rewardedVideoLoad")
                rewardedVideoCallbackLocal(EVENT_REWARDEDVIDEO_FAILED_TO_LOAD)
            }
        }

        // Любой несостоявшийся показ - FAILED_TO_SHOW: без события сеть до перезапуска остаётся в статусе Showing и не грузит
        @JvmStatic
        fun interstitialShow(): Int {
            try {
                Log.d(getTag(), "AdMob: interstitialShow")
                Utils.logFirebaseInterstitialShow(ADS_SOURCE, InterstitialUnitID)
                getContext().runOnUiThread(Runnable {
                    try {
                        val ad = checkNotNull(mInterstitialAd) { "no interstitial to show" }
                        ad.adEventCallback = mInterstitialContentCallback
                        ad.show(getContext())
                    } catch (e: Exception) {
                        Utils.handleException(e, "interstitialShow: runOnUiThread")
                        mInterstitialAd = null
                        interstitialCallbackLocal(EVENT_INTERSTITIAL_FAILED_TO_SHOW)
                    }
                })

                return 0
            } catch (e: Exception) {
                Utils.handleException(e, "interstitialShow")
                interstitialCallbackLocal(EVENT_INTERSTITIAL_FAILED_TO_SHOW)
                return -1
            }
        }

        @JvmStatic
        fun rewardedVideoShow(): Int {
            try {
                Log.d(getTag(), "AdMob: rewardedVideoShow")
                Utils.logFirebaseRewardedVideoShow(ADS_SOURCE, RewardedVideoUnitID)
                getContext().runOnUiThread(Runnable {
                    try {
                        val ad = checkNotNull(mRewardedAd) { "no rewarded video to show" }
                        ad.adEventCallback = mRewardedContentCallback
                        ad.show(getContext(), mRewardedCallback)
                    } catch (e: Exception) {
                        Utils.handleException(e, "rewardedVideoShow: runOnUiThread")
                        mRewardedAd = null
                        rewardedVideoCallbackLocal(EVENT_REWARDEDVIDEO_FAILED_TO_SHOW)
                    }
                })

                return 0
            } catch (e: Exception) {
                Utils.handleException(e, "rewardedVideoShow")
                rewardedVideoCallbackLocal(EVENT_REWARDEDVIDEO_FAILED_TO_SHOW)
                return -1
            }
        }

        // Идентификатор приложения AdMob остаётся в манифесте игры: оттуда же его берёт UMP
        private fun getApplicationId(): String {
            val context = getContext()
            val info = context.packageManager.getApplicationInfo(context.packageName, PackageManager.GET_META_DATA)
            return requireNotNull(info.metaData?.getString(APPLICATION_ID_META)) { "$APPLICATION_ID_META is not in the manifest" }
        }

        private fun getContext(): Activity = org.akkord.lib.Utils.GetContext()
        private fun getTag(): String = org.akkord.lib.Utils.TAG
    }
}