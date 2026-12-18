package com.gplatform.exportedgame;

import com.google.androidgamesdk.GameActivity;

/** Native game entry Activity. The native library name must match CMake and the manifest. */
public final class GPlatformGameActivity extends GameActivity {
    static {
        System.loadLibrary("gplatform_android_game");
    }
}
