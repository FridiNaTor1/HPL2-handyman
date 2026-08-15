package com.frictionalgames.amnesia;

import android.os.Bundle;
import android.view.WindowInsets;
import android.view.WindowInsetsController;

import java.io.File;

import org.libsdl.app.SDLActivity;

public final class AmnesiaActivity extends SDLActivity {
    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        new File(getFilesDir(), "game").mkdirs();
        File externalFiles = getExternalFilesDir(null);
        if (externalFiles != null) {
            new File(externalFiles, "game").mkdirs();
        }
        enterImmersiveMode();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            enterImmersiveMode();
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
