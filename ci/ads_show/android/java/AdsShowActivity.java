package org.popapp.citest;

import android.app.Activity;
import android.app.Application;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.util.Log;
import java.lang.reflect.Field;
import org.akkord.lib.AdMobAdapter;

// Показы рекламы на эмуляторе (ci/ads_show): передаёт сценарий в main и закрывает рекламу. В обычную сборку CI не входит
public class AdsShowActivity extends CiTestActivity implements Application.ActivityLifecycleCallbacks {
    private final Handler handler = new Handler(Looper.getMainLooper());

    private static native boolean mayClose(double heldSeconds); // main.cpp

    @Override
    protected String[] getArguments() {
        final String scenario = getIntent().getStringExtra("scenario");
        return new String[] { scenario == null ? "admob" : scenario };
    }

    @Override
    protected boolean checkUpdateOnStart() {
        return false;
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        getApplication().registerActivityLifecycleCallbacks(this);
        if ("broken".equals(getArguments()[0])) {
            loseAdMobAds();
        }
    }

    // Загруженная реклама AdMob пропадает до показа: адаптер обязан сообщить, что показ не состоялся
    private void loseAdMobAds() {
        try {
            final Field ad = AdMobAdapter.class.getDeclaredField("mInterstitialAd");
            ad.setAccessible(true);
            handler.post(new Runnable() {
                @Override
                public void run() {
                    try {
                        ad.set(null, null);
                    } catch (IllegalAccessException e) {
                        Log.e("SDL", "ADS RESULT FAIL " + e);
                    }
                    handler.postDelayed(this, 5);
                }
            });
        } catch (NoSuchFieldException e) {
            Log.e("SDL", "ADS RESULT FAIL " + e);
        }
    }

    // Экран рекламы - своя активность сети. Закрываем её, как закрыл бы крестик: сеть сообщает о закрытии сама
    @Override
    public void onActivityCreated(final Activity activity, Bundle state) {
        if (activity instanceof AdsShowActivity) {
            return;
        }
        final long opened = SystemClock.elapsedRealtime();
        handler.postDelayed(new Runnable() {
            @Override
            public void run() {
                if (activity.isFinishing()) {
                    return;
                }
                if (mayClose((SystemClock.elapsedRealtime() - opened) / 1000.0)) {
                    activity.finish();
                } else {
                    handler.postDelayed(this, 250);
                }
            }
        }, 250);
    }

    @Override public void onActivityStarted(Activity activity) {}
    @Override public void onActivityResumed(Activity activity) {}
    @Override public void onActivityPaused(Activity activity) {}
    @Override public void onActivityStopped(Activity activity) {}
    @Override public void onActivitySaveInstanceState(Activity activity, Bundle state) {}
    @Override public void onActivityDestroyed(Activity activity) {}
}
