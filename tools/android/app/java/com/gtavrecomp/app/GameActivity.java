package com.gtavrecomp.app;

import android.content.res.Configuration;
import android.os.Build;
import android.os.Bundle;
import android.util.Log;
import android.view.Display;
import android.view.View;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.util.ArrayList;

import org.libsdl.app.SDLActivity;

/**
 * SDL activity that runs the recompiled game (libmain.so, SDL_main). Game data lives in the app's
 * external files directory (adb-writable without storage permissions):
 *   files/game/disc2_files, files/game/update, files/userdata; the log goes to files/logs/gtav.log.
      * files/args.txt adds runtime flags, one per line (lines starting with # are ignored); a line
     * env:NAME=VALUE sets an environment variable for the game instead.
     *
     * POCO X7: the Mesa PanVK custom driver is selected automatically (configurePocoX7Driver).
     * POCO X7 Pro: the system ARM Vulkan driver is used.
     */
public class GameActivity extends SDLActivity {
    private static final String TAG = "GtavRecomp";

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        // SDL picks the orientation from the window it creates (the runtime's is resizable, so
        // portrait was allowed): the game is landscape only.
        try {
            android.system.Os.setenv("SDL_ORIENTATIONS", "LandscapeLeft LandscapeRight", true);
            // No accelerometer-as-joystick and no HIDAPI: both keep SDL's event loop polling (a
            // whole big core spent in joystick detection); pads come through Android's input events.
            android.system.Os.setenv("SDL_ACCELEROMETER_AS_JOYSTICK", "0", true);
            android.system.Os.setenv("SDL_JOYSTICK_HIDAPI", "0", true);
        } catch (Exception e) {
            Log.w(TAG, "setenv: " + e);
        }
        // The native renderer picks a GPU profile from the phone model: POCO X7 Pro (Mali-G720)
        // uses the ARM system driver, POCO X7 (Mali-G615) uses the Mesa PanVK custom driver.
        String deviceModel = (Build.MANUFACTURER + " " + Build.MODEL).trim();
        try {
            android.system.Os.setenv("GTAV_DEVICE_MODEL", deviceModel, true);
            if (Build.VERSION.SDK_INT >= 31 && Build.SOC_MODEL != null) {
                android.system.Os.setenv("GTAV_SOC_MODEL", Build.SOC_MODEL, true);
            }
        } catch (Exception e) {
            Log.w(TAG, "device env: " + e);
        }
        configurePocoX7Driver(deviceModel);
        // args.txt env: lines before super.onCreate loads libmain.so: its static initializers read
        // some variables (GTAV_NATIVE_FETCH_RESOLVE), and getArguments runs only after the load.
        File extra = new File(getExternalFilesDir(null), "args.txt");
        if (extra.exists()) {
            try (BufferedReader reader = new BufferedReader(new FileReader(extra))) {
                String line;
                while ((line = reader.readLine()) != null) {
                    line = line.trim();
                    if (line.startsWith("env:") && line.indexOf('=') > 4) {
                        int eq = line.indexOf('=');
                        android.system.Os.setenv(line.substring(4, eq), line.substring(eq + 1), true);
                    }
                }
            } catch (Exception e) {
                Log.w(TAG, "args.txt env: " + e);
            }
        }
        super.onCreate(savedInstanceState);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        hideSystemBars();
        requestHighestRefreshRate();
    }

    /**
     * Ask the display for its highest refresh rate at the current resolution (120 Hz on the POCO
     * X7 Pro). Android starts an app in the standard 60 Hz mode otherwise, and every presented
     * frame (the real frame and each generated one) waits for a vblank: at 60 Hz x2 caps the game
     * at 30 real frames a second even when the CPU and GPU have time to spare.
     */
    private void requestHighestRefreshRate() {
        try {
            Window window = getWindow();
            WindowManager.LayoutParams lp = window.getAttributes();
            Display display = Build.VERSION.SDK_INT >= 30 ? getDisplay()
                                                          : window.getWindowManager().getDefaultDisplay();
            if (display == null) return;
            Display.Mode current = display.getMode();
            Display.Mode best = null;
            float bestRate = current != null ? current.getRefreshRate() : 0.0f;
            for (Display.Mode m : display.getSupportedModes()) {
                // Same resolution as now: only the refresh rate changes.
                if (current != null && (m.getPhysicalWidth() != current.getPhysicalWidth() ||
                        m.getPhysicalHeight() != current.getPhysicalHeight())) continue;
                if (m.getRefreshRate() > bestRate + 0.5f) {
                    bestRate = m.getRefreshRate();
                    best = m;
                }
            }
            if (best == null) {
                Log.i(TAG, "refresh rate: already at the highest mode of this resolution ("
                        + bestRate + " Hz)");
                return;
            }
            lp.preferredDisplayModeId = best.getModeId();
            lp.preferredRefreshRate = best.getRefreshRate();
            window.setAttributes(lp);
            Log.i(TAG, "refresh rate: requested " + best.getRefreshRate() + " Hz (mode "
                    + best.getModeId() + ", was " + (current != null ? current.getRefreshRate() : 0.0f)
                    + " Hz)");
        } catch (Exception e) {
            Log.w(TAG, "refresh rate: " + e);
        }
    }

    /**
     * Fullscreen edge-to-edge with bars that only show while swiped.
     *
     * SDL only hides the bars once while it starts. If the notification shade is pulled down
     * right at launch, or the display resolution changes, the system bars can stay on screen
     * (a black strip that never goes away) and the game window stays smaller than the screen.
     * Re-applying the fullscreen flags on every focus gain and configuration change brings the
     * full screen back.
     */
    private void hideSystemBars() {
        try {
            Window window = getWindow();
            if (Build.VERSION.SDK_INT >= 30) {
                window.setDecorFitsSystemWindows(false);
                WindowInsetsController controller = window.getInsetsController();
                if (controller != null) {
                    controller.setSystemBarsBehavior(
                            WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
                    controller.hide(WindowInsets.Type.systemBars());
                }
            } else {
                window.getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN |
                        View.SYSTEM_UI_FLAG_HIDE_NAVIGATION |
                        View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY |
                        View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN |
                        View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION |
                        View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
            }
        } catch (Exception e) {
            Log.w(TAG, "hideSystemBars: " + e);
        }
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) hideSystemBars();
    }

    @Override
    public void onConfigurationChanged(Configuration newConfig) {
        super.onConfigurationChanged(newConfig);
        // Display resolution / density or screen size changed: keep the game fullscreen.
        hideSystemBars();
    }

    private static boolean isPocoX7(String model) {
        String m = model.toLowerCase(java.util.Locale.ROOT);
        return m.contains("poco x7") && !m.contains("pro");
    }

    /**
     * POCO X7 (Dimensity 7300-Ultra, Mali-G615 MC2): use the Mesa PanVK custom driver packed in the
     * APK. The system Vulkan loader only loads the vendor driver, so the APK also carries a private
     * Khronos loader (libvulkan_panvk_loader.so); GTAV_VULKAN_LOADER tells plume to open it, and
     * VK_DRIVER_FILES points that loader at libvulkan_panfrost.so. POCO X7 Pro and all other phones
     * keep their system driver. Without the two libraries the system driver is used as fallback.
     * args.txt env:GTAV_GPU_DRIVER=system also forces the system driver.
     */
    private void configurePocoX7Driver(String model) {
        if (!isPocoX7(model)) return;
        File files = getExternalFilesDir(null);
        File nativeDir = new File(getApplicationInfo().nativeLibraryDir);
        File loader = new File(nativeDir, "libvulkan_panvk_loader.so");
        File icd = new File(nativeDir, "libvulkan_panfrost.so");
        if (files == null || !loader.exists() || !icd.exists()) {
            Log.i(TAG, "POCO X7: PanVK custom driver is not in this APK, using the system Vulkan driver");
            return;
        }
        try {
            files.mkdirs();
            File json = new File(files, "panvk_icd.json");
            try (java.io.FileWriter w = new java.io.FileWriter(json)) {
                w.write("{\n  \"file_format_version\": \"1.0.0\",\n  \"ICD\": {\n" +
                        "    \"library_path\": \"" + icd.getAbsolutePath() + "\",\n" +
                        "    \"api_version\": \"1.3.0\"\n  }\n}\n");
            }
            android.system.Os.setenv("GTAV_VULKAN_LOADER", loader.getAbsolutePath(), true);
            android.system.Os.setenv("VK_DRIVER_FILES", json.getAbsolutePath(), true);
            android.system.Os.setenv("VK_ICD_FILENAMES", json.getAbsolutePath(), true);
            android.system.Os.setenv("GTAV_GPU_DRIVER", "panvk", true);
            Log.i(TAG, "POCO X7: using Mesa PanVK custom driver " + icd.getAbsolutePath());
        } catch (Exception e) {
            Log.w(TAG, "PanVK driver setup: " + e);
        }
    }

    @Override
    protected String[] getLibraries() {
        // SDL3 is linked statically into librexruntime.so; loading libmain.so pulls in its deps.
        return new String[] { "main" };
    }

    /**
     * The public APK: no game code (libmain.so is a shim; libgtav_fast.so holds ours and the
     * player's libgtav_game.so comes from their PC's Build for Android, see SetupActivity).
     */
    static boolean isReleaseLayout(android.content.Context c) {
        return new File(c.getApplicationInfo().nativeLibraryDir, "libgtav_fast.so").exists();
    }

    /** The release defaults (tools/android/args.txt): files/args.txt lines come after and win. */
    private static final String[] RELEASE_ARGS = {
        "--headless=true", "--log_level=info", "--gtav_native=on", "--gtav_fps_limit=0",
        "--gpu_skip_rendering=true", "--gpu_skip_rendering_lag_ms=4", "--vsync=false",
        "--gtav_native_vsync=true", "--vulkan_log_debug_messages=false", "--window_presenter=false",
        "--gtav_native_texture_budget_mb=384",
        "--audio_device_frames=512", "--audio_release_pacing=true",
    };

    @Override
    protected String[] getArguments() {
        File files = getExternalFilesDir(null);
        String root = files.getAbsolutePath();
        new File(files, "logs").mkdirs();
        ArrayList<String> args = new ArrayList<>();
        if (new File(files, "data/data_installed.txt").exists()) {
            // Installed by the setup screen (install.cpp RunDataInstall layout).
            new File(files, "data/user").mkdirs();
            args.add("--game_data_root=" + root + "/data/game");
            args.add("--update_data_root=" + root + "/data/update");
            args.add("--user_data_root=" + root + "/data/user");
        } else {
            // Developer layout (pushed with adb).
            new File(files, "userdata").mkdirs();
            args.add("--game_data_root=" + root + "/game/disc2_files");
            args.add("--update_data_root=" + root + "/game/update");
            args.add("--user_data_root=" + root + "/userdata");
        }
        if (isReleaseLayout(this)) {
            for (String a : RELEASE_ARGS) args.add(a);
        }
        args.add("--gpu_plugin=xenos");
        args.add("--log_file=" + root + "/logs/gtav.log");
        args.add("--log_max_file_size_mb=256");
        args.add("--log_max_files=2");
        File extra = new File(files, "args.txt");
        if (extra.exists()) {
            try (BufferedReader reader = new BufferedReader(new FileReader(extra))) {
                String line;
                while ((line = reader.readLine()) != null) {
                    line = line.trim();
                    if (!line.isEmpty() && !line.startsWith("#") && !line.startsWith("env:")) {
                        args.add(line);
                    }
                }
            } catch (Exception e) {
                Log.w(TAG, "args.txt: " + e);
            }
        }
        // One value per flag, the last one winning (files/args.txt over the defaults): the
        // command-line parser (CLI11) rejects a repeated option and then applies none of them.
        java.util.LinkedHashMap<String, String> byName = new java.util.LinkedHashMap<>();
        for (String a : args) {
            int eq = a.indexOf('=');
            String name = eq < 0 ? a : a.substring(0, eq);
            if (name.startsWith("--no-")) name = "--" + name.substring(5);
            byName.remove(name);
            byName.put(name, a);
        }
        args = new ArrayList<>(byName.values());
        Log.i(TAG, "arguments: " + String.join(" ", args));
        return args.toArray(new String[0]);
    }
}
