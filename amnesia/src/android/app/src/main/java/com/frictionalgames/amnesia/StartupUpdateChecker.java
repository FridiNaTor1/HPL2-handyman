package com.frictionalgames.amnesia;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.net.ConnectivityManager;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.net.Uri;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;

import java.io.IOException;
import java.util.concurrent.Executors;
import java.util.concurrent.ScheduledExecutorService;
import java.util.concurrent.TimeUnit;

/** Performs the optional update check without delaying SDL/game startup. */
final class StartupUpdateChecker {
    private static final String TAG = "AmnesiaUpdate";
    private static final String PREFERENCES_NAME = "startup_update_check";
    private static final String SKIPPED_VERSION_KEY = "skipped_version";
    private static final long START_DELAY_MILLIS = 1500L;

    private final Activity activity;
    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private final ScheduledExecutorService executor =
        Executors.newSingleThreadScheduledExecutor(runnable -> {
            Thread thread = new Thread(runnable, "AmnesiaUpdateCheck");
            thread.setDaemon(true);
            return thread;
        });

    private boolean resumed;
    private volatile boolean closed;
    private boolean promptShown;
    private GitHubReleaseClient.Release pendingRelease;
    private AlertDialog prompt;

    StartupUpdateChecker(Activity activity) {
        this.activity = activity;
    }

    void start() {
        executor.schedule(this::checkInBackground, START_DELAY_MILLIS,
            TimeUnit.MILLISECONDS);
    }

    void onActivityResumed() {
        resumed = true;
        maybeShowPrompt();
    }

    void onActivityPaused() {
        resumed = false;
    }

    void close() {
        closed = true;
        resumed = false;
        pendingRelease = null;
        if (prompt != null) {
            prompt.dismiss();
            prompt = null;
        }
        executor.shutdownNow();
        mainHandler.removeCallbacksAndMessages(null);
    }

    private void checkInBackground() {
        if (closed || Thread.currentThread().isInterrupted()) {
            return;
        }
        if (!hasValidatedInternet()) {
            return;
        }

        try {
            GitHubReleaseClient.Release release =
                GitHubReleaseClient.fetchLatest(Build.SUPPORTED_ABIS);
            if (release == null || closed) {
                return;
            }

            SharedPreferences preferences = activity.getSharedPreferences(
                PREFERENCES_NAME, Context.MODE_PRIVATE);
            String skippedVersion = preferences.getString(SKIPPED_VERSION_KEY, "");
            if (!UpdateCheckPolicy.shouldOffer(installedVersion(),
                    release.tagName, release.draft, release.preRelease,
                    skippedVersion)) {
                return;
            }

            mainHandler.post(() -> {
                if (closed) {
                    return;
                }
                pendingRelease = release;
                maybeShowPrompt();
            });
        } catch (IOException | RuntimeException exception) {
            // Update availability must never prevent or interrupt offline play.
            Log.d(TAG, "Startup update check was unavailable", exception);
        }
    }

    private void maybeShowPrompt() {
        if (closed || !resumed || promptShown || pendingRelease == null
                || activity.isFinishing() || activity.isDestroyed()) {
            return;
        }

        final GitHubReleaseClient.Release release = pendingRelease;
        pendingRelease = null;
        promptShown = true;
        final boolean hasDirectDownload =
            UpdateCheckPolicy.isTrustedAndroidDownload(release.androidDownloadUrl);
        final String destination = hasDirectDownload
            ? release.androidDownloadUrl : release.releasePageUrl;
        if (!UpdateCheckPolicy.isTrustedReleasePage(destination)
                && !UpdateCheckPolicy.isTrustedAndroidDownload(destination)) {
            return;
        }

        int message = hasDirectDownload
            ? R.string.update_available_message
            : R.string.update_available_page_message;
        int positiveButton = hasDirectDownload
            ? R.string.update_download_button
            : R.string.update_view_release_button;

        prompt = new AlertDialog.Builder(activity)
            .setTitle(R.string.update_available_title)
            .setMessage(activity.getString(message, release.tagName))
            .setNegativeButton(R.string.update_skip_button, (dialog, which) -> {
                activity.getSharedPreferences(PREFERENCES_NAME, Context.MODE_PRIVATE)
                    .edit()
                    .putString(SKIPPED_VERSION_KEY,
                        UpdateCheckPolicy.canonicalVersion(release.tagName))
                    .apply();
                prompt = null;
            })
            .setPositiveButton(positiveButton, (dialog, which) -> {
                openTrustedUrl(destination, release.releasePageUrl);
                prompt = null;
            })
            .setCancelable(false)
            .create();
        prompt.show();
    }

    private void openTrustedUrl(String destination, String fallback) {
        if (!openUrl(destination) && !destination.equals(fallback)) {
            openUrl(fallback);
        }
    }

    private boolean openUrl(String url) {
        if (!UpdateCheckPolicy.isTrustedReleasePage(url)
                && !UpdateCheckPolicy.isTrustedAndroidDownload(url)) {
            return false;
        }

        Intent intent = new Intent(Intent.ACTION_VIEW, Uri.parse(url));
        intent.addCategory(Intent.CATEGORY_BROWSABLE);
        try {
            activity.startActivity(intent);
            return true;
        } catch (ActivityNotFoundException | SecurityException exception) {
            Log.w(TAG, "No safe handler was available for the update link", exception);
            return false;
        }
    }

    private boolean hasValidatedInternet() {
        try {
            ConnectivityManager manager = (ConnectivityManager)activity
                .getSystemService(Context.CONNECTIVITY_SERVICE);
            if (manager == null) {
                return false;
            }
            Network network = manager.getActiveNetwork();
            NetworkCapabilities capabilities = manager.getNetworkCapabilities(network);
            return capabilities != null
                && capabilities.hasCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET)
                && capabilities.hasCapability(NetworkCapabilities.NET_CAPABILITY_VALIDATED);
        } catch (RuntimeException exception) {
            return false;
        }
    }

    private String installedVersion() {
        try {
            @SuppressWarnings("deprecation")
            PackageInfo packageInfo = activity.getPackageManager().getPackageInfo(
                activity.getPackageName(), 0);
            return packageInfo.versionName == null ? "" : packageInfo.versionName;
        } catch (PackageManager.NameNotFoundException | RuntimeException exception) {
            return "";
        }
    }
}
