package com.frictionalgames.amnesia;

import android.content.Context;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.os.Bundle;
import android.util.Log;
import android.view.WindowInsets;
import android.view.WindowInsetsController;

import java.io.File;

import org.libsdl.app.SDLActivity;

public final class AmnesiaActivity extends SDLActivity implements SensorEventListener {
    private static final String TAG = "AmnesiaLean";
    private static final int LEAN_SENSOR_NONE = 0;
    private static final int LEAN_SENSOR_GRAVITY = 1;
    private static final int LEAN_SENSOR_ACCELEROMETER = 2;

    private SensorManager leanSensorManager;
    private Sensor leanSensor;
    private int leanSensorKind = LEAN_SENSOR_NONE;
    private boolean leanSensorRegistered;

    private static native void nativeSetLeanSensorKind(int sensorKind);
    private static native void nativeOnLeanSensorSample(
        float x, float y, float z, long timestampNanoseconds);

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        new File(getFilesDir(), "game").mkdirs();
        File externalFiles = getExternalFilesDir(null);
        if (externalFiles != null) {
            new File(externalFiles, "game").mkdirs();
        }
        leanSensorManager = (SensorManager)getSystemService(Context.SENSOR_SERVICE);
        selectLeanSensor();
        enterImmersiveMode();
    }

    @Override
    protected void onResume() {
        super.onResume();
        startLeanSensor();
    }

    @Override
    protected void onPause() {
        stopLeanSensor();
        super.onPause();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            enterImmersiveMode();
        }
    }

    @Override
    public void onSensorChanged(SensorEvent event) {
        if (!leanSensorRegistered || event.sensor != leanSensor ||
            event.values.length < 3) {
            return;
        }
        nativeOnLeanSensorSample(
            event.values[0], event.values[1], event.values[2], event.timestamp);
    }

    @Override
    public void onAccuracyChanged(Sensor sensor, int accuracy) {
        // Gravity magnitude, stability and stale-sample checks live in native code.
    }

    private void selectLeanSensor() {
        if (leanSensorManager == null) {
            return;
        }

        // Android's gravity sensor is the drift-free fused tilt reference. A
        // raw gyroscope alone would accumulate error and eventually lean while
        // the phone is stationary.
        leanSensor = leanSensorManager.getDefaultSensor(Sensor.TYPE_GRAVITY);
        if (leanSensor != null) {
            leanSensorKind = LEAN_SENSOR_GRAVITY;
            return;
        }

        leanSensor = leanSensorManager.getDefaultSensor(Sensor.TYPE_ACCELEROMETER);
        if (leanSensor != null) {
            leanSensorKind = LEAN_SENSOR_ACCELEROMETER;
        }
    }

    private void startLeanSensor() {
        if (SDLActivity.mBrokenLibraries) {
            return;
        }
        if (leanSensorManager == null || leanSensor == null) {
            nativeSetLeanSensorKind(LEAN_SENSOR_NONE);
            Log.i(TAG, "No gravity or accelerometer sensor; tilt lean is disabled");
            return;
        }

        leanSensorRegistered = leanSensorManager.registerListener(
            this, leanSensor, SensorManager.SENSOR_DELAY_GAME);
        if (!leanSensorRegistered) {
            nativeSetLeanSensorKind(LEAN_SENSOR_NONE);
            Log.i(TAG, "Sensor registration failed; tilt lean is disabled");
            return;
        }

        nativeSetLeanSensorKind(leanSensorKind);
        Log.i(TAG, leanSensorKind == LEAN_SENSOR_GRAVITY
            ? "Gravity sensor active; tilt lean will calibrate in gameplay"
            : "Accelerometer fallback active; tilt lean will calibrate in gameplay");
    }

    private void stopLeanSensor() {
        if (leanSensorManager != null && leanSensorRegistered) {
            leanSensorManager.unregisterListener(this, leanSensor);
        }
        leanSensorRegistered = false;
        if (!SDLActivity.mBrokenLibraries) {
            nativeSetLeanSensorKind(LEAN_SENSOR_NONE);
        }
    }

    private void enterImmersiveMode() {
        WindowInsetsController controller = getWindow().getInsetsController();
        if (controller == null) {
            return;
        }
        controller.hide(WindowInsets.Type.systemBars());
        controller.setSystemBarsBehavior(
            WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
    }
}
