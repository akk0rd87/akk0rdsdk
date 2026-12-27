package org.akkord.lib

import android.app.Activity
import com.yandex.mobile.ads.interstitial.InterstitialAd
import com.yandex.mobile.ads.interstitial.InterstitialAdLoadListener
import com.yandex.mobile.ads.rewarded.RewardedAd
import java.lang.reflect.Proxy
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Before
import org.junit.Test

// Адаптеры рекламы AdMob и Yandex: о каждом несостоявшемся показе и о каждой сорвавшейся загрузке ядро
// (ads::Provider) узнаёт ровно одним событием. Без события сеть до перезапуска остаётся в статусе Showing или Loading
// и больше ничего не грузит, а пауза между показами не возвращается. Сами сети здесь не участвуют.
// Запуск: ci/proj.android, gradlew :app:testGooglePlayDebugUnitTest
class AdsAdaptersTest {

    private val events = mutableListOf<Int>()

    // Очередь главного потока выполняется сразу. Метод final только при компиляции: на JVM тест идёт с заглушками
    // android.jar, где final снят
    private class UiActivity : Activity() {
        @Suppress("OVERRIDING_FINAL_MEMBER")
        override fun runOnUiThread(action: Runnable) = action.run()
    }

    @Before
    fun setUp() {
        Utils.activity = UiActivity()
        Utils.errors.clear()
        AdsEventsListener.onAdEvent = { _, event -> events += event }
    }

    @After
    fun tearDown() {
        AdsEventsListener.onAdEvent = null
        Utils.activity = null
        setAdMobInited(false)
        setYandexAd("intManager", null)
        setYandexAd("rvManager", null)
    }

    // ---- показывать нечего ----

    @Test
    fun admob_interstitial_without_an_ad_fails_to_show() {
        AdMobAdapter.interstitialShow()
        assertEquals(listOf(EVENT_INTERSTITIAL_FAILED_TO_SHOW), events)
    }

    @Test
    fun admob_rewarded_video_without_an_ad_fails_to_show() {
        AdMobAdapter.rewardedVideoShow()
        assertEquals(listOf(EVENT_REWARDEDVIDEO_FAILED_TO_SHOW), events)
    }

    @Test
    fun yandex_interstitial_without_an_ad_fails_to_show() {
        YandexAdsAdapter.interstitialShow()
        assertEquals(listOf(EVENT_INTERSTITIAL_FAILED_TO_SHOW), events)
    }

    @Test
    fun yandex_rewarded_video_without_an_ad_fails_to_show() {
        YandexAdsAdapter.rewardedVideoShow()
        assertEquals(listOf(EVENT_REWARDEDVIDEO_FAILED_TO_SHOW), events)
    }

    // ---- исключение до очереди главного потока: активности нет ----

    @Test
    fun admob_without_an_activity_fails_to_show() {
        Utils.activity = null
        AdMobAdapter.interstitialShow()
        AdMobAdapter.rewardedVideoShow()
        assertEquals(listOf(EVENT_INTERSTITIAL_FAILED_TO_SHOW, EVENT_REWARDEDVIDEO_FAILED_TO_SHOW), events)
    }

    @Test
    fun admob_without_an_activity_fails_to_load() {
        setAdMobInited(true)
        Utils.activity = null
        AdMobAdapter.interstitialLoad()
        AdMobAdapter.rewardedVideoLoad()
        assertEquals(listOf(EVENT_INTERSTITIAL_FAILED_TO_LOAD, EVENT_REWARDEDVIDEO_FAILED_TO_LOAD), events)
    }

    // ---- исключение бросает сама сеть ----

    // На JVM загрузка AdMob бросает исключение сама: главного потока нет
    @Test
    fun admob_load_that_throws_fails_to_load() {
        setAdMobInited(true)
        AdMobAdapter.interstitialSetUnitId("unit")
        AdMobAdapter.rewardedVideoSetUnitId("unit")
        AdMobAdapter.interstitialLoad()
        AdMobAdapter.rewardedVideoLoad()
        assertEquals(Utils.errors.toString(), listOf(EVENT_INTERSTITIAL_FAILED_TO_LOAD, EVENT_REWARDEDVIDEO_FAILED_TO_LOAD), events)
    }

    // То же у Yandex
    @Test
    fun yandex_load_that_throws_fails_to_load() {
        YandexAdsAdapter.interstitialSetUnitId("unit")
        YandexAdsAdapter.rewardedVideoSetUnitId("unit")
        YandexAdsAdapter.interstitialLoad()
        YandexAdsAdapter.rewardedVideoLoad()
        assertEquals(Utils.errors.toString(), listOf(EVENT_INTERSTITIAL_FAILED_TO_LOAD, EVENT_REWARDEDVIDEO_FAILED_TO_LOAD), events)
    }

    @Test
    fun yandex_show_that_throws_fails_to_show() {
        setYandexAd("intManager", ad(InterstitialAd::class.java) { throw IllegalStateException("show") })
        setYandexAd("rvManager", ad(RewardedAd::class.java) { throw IllegalStateException("show") })
        YandexAdsAdapter.interstitialShow()
        YandexAdsAdapter.rewardedVideoShow()
        assertEquals(listOf(EVENT_INTERSTITIAL_FAILED_TO_SHOW, EVENT_REWARDEDVIDEO_FAILED_TO_SHOW), events)
    }

    // ---- показ начался: о судьбе рекламы скажет сама сеть ----

    @Test
    fun yandex_show_that_starts_reports_nothing_itself() {
        var shown = 0
        setYandexAd("intManager", ad(InterstitialAd::class.java) { shown++ })
        setYandexAd("rvManager", ad(RewardedAd::class.java) { shown++ })
        YandexAdsAdapter.interstitialShow()
        YandexAdsAdapter.rewardedVideoShow()
        assertEquals(2, shown)
        assertEquals(emptyList<Int>(), events)
        assertEquals(emptyList<String>(), Utils.errors)
    }

    private fun <T> ad(type: Class<T>, show: () -> Unit): T = type.cast(
        Proxy.newProxyInstance(type.classLoader, arrayOf(type)) { _, method, _ ->
            if (method.name == "show") show()
            null
        }
    )!!

    private fun setAdMobInited(inited: Boolean) =
        AdMobAdapter::class.java.getDeclaredField("mAdMobInitializationCompleted").apply { isAccessible = true }.setBoolean(null, inited)

    // Реклама приходит менеджеру формата в его поле: через onAdLoaded пришло бы и событие Loaded
    private fun setYandexAd(managerField: String, ad: Any?) {
        val lazyManager = YandexAdsAdapter::class.java.getDeclaredField("$managerField\$delegate").apply { isAccessible = true }.get(null) as Lazy<*>
        val manager = lazyManager.value!!
        val adField = if (manager is InterstitialAdLoadListener) "mInterstitialAd" else "mRewardedAd"
        manager.javaClass.getDeclaredField(adField).apply { isAccessible = true }.set(manager, ad)
    }
}
