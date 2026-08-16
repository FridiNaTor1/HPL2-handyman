package com.frictionalgames.amnesia;

import android.app.Activity;
import android.content.ContentResolver;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.database.Cursor;
import android.graphics.Color;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import android.view.Gravity;
import android.view.View;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InterruptedIOException;
import java.nio.file.AtomicMoveNotSupportedException;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.StandardCopyOption;
import java.util.HashSet;
import java.util.Set;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicLong;

/**
 * Verifies or imports the user's retail data before entering SDLActivity.
 * A selected archive is securely unpacked once into app-private storage; the
 * application never requests broad storage access.
 */
public final class LauncherActivity extends Activity {
    public static final String EXTRA_PREPARE_ONLY = "hpl2.prepare_only";

    private static final int REQUEST_RETAIL_ARCHIVE = 1001;
    private static final long PROGRESS_INTERVAL_NANOS = 200_000_000L;

    private static final String GAME_DIRECTORY = "game";
    private static final String LEGACY_STAGING_DIRECTORY = "game.importing";
    private static final String LEGACY_READY_DIRECTORY = "game.ready";
    private static final String STAGING_DIRECTORY_PREFIX = "game.importing.";
    private static final String READY_DIRECTORY_PREFIX = "game.ready.";
    private static final String BACKUP_DIRECTORY = "game.previous";

    private static final Object PROMOTION_LOCK = new Object();
    private static final Set<String> ACTIVE_IMPORT_DIRECTORIES = new HashSet<>();
    private static final AtomicLong NEXT_IMPORT_GENERATION = new AtomicLong();

    private static final String[] ARCHIVE_MIME_TYPES = {
        "application/zip",
        "application/x-zip",
        "application/x-zip-compressed",
        "application/tar",
        "application/x-tar",
        "application/gzip",
        "application/x-gzip",
        "application/x-compressed-tar",
        "application/x-gtar",
        "application/x-tgz",
        "application/octet-stream"
    };

    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private final ExecutorService importExecutor = Executors.newSingleThreadExecutor();

    private TextView statusView;
    private ProgressBar progressView;
    private Button chooseButton;
    private boolean importRunning;
    private long lastProgressUpdateNanos;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        // Materialize the app-owned external directory for the optional adb
        // deployment fallback. Retail data imported through SAF remains private.
        final File externalFilesDirectory = getExternalFilesDir(null);

        if (getIntent().getBooleanExtra(EXTRA_PREPARE_ONLY, false)) {
            finish();
            return;
        }

        final File filesDirectory = getFilesDir();
        final File gameDirectory = new File(filesDirectory, GAME_DIRECTORY);
        final File backupDirectory = new File(filesDirectory, BACKUP_DIRECTORY);

        final boolean hasValidPrivateData;
        synchronized (PROMOTION_LOCK) {
            recoverInterruptedPromotion(gameDirectory, backupDirectory);
            hasValidPrivateData =
                GameDataImportPolicy.isValidRetailDirectory(gameDirectory);
        }
        if (hasValidPrivateData) {
            importExecutor.execute(() -> {
                synchronized (PROMOTION_LOCK) {
                    deleteInactiveImportDirectories(filesDirectory);
                    deleteRecursively(backupDirectory);
                    deleteDiscardedDirectories(filesDirectory);
                }
            });
            launchGame();
            return;
        }

        // Some debug-only device images disable run-as but still let adb write
        // the app-specific external directory. Keep that development fallback;
        // production builds always require the canonical private import above.
        if (isDebuggable() && externalFilesDirectory != null
            && GameDataImportPolicy.isValidRetailDirectory(new File(externalFilesDirectory,
                GAME_DIRECTORY))) {
            launchGame();
            return;
        }

        createImportView();
    }

    private boolean isDebuggable() {
        return (getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0;
    }

    @Override
    protected void onDestroy() {
        importExecutor.shutdownNow();
        super.onDestroy();
    }

    @Override
    public void onBackPressed() {
        if (!importRunning) {
            super.onBackPressed();
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQUEST_RETAIL_ARCHIVE) {
            return;
        }

        if (resultCode != RESULT_OK || data == null || data.getData() == null) {
            showError(getString(R.string.import_no_archive));
            return;
        }

        beginImport(data.getData(), queryDisplayName(data.getData()));
    }

    private void createImportView() {
        final float density = getResources().getDisplayMetrics().density;
        final int pagePadding = Math.round(32.0f * density);
        final int itemSpacing = Math.round(16.0f * density);

        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setGravity(Gravity.CENTER);
        page.setPadding(pagePadding, pagePadding, pagePadding, pagePadding);
        page.setBackgroundColor(Color.rgb(12, 13, 16));

        TextView title = new TextView(this);
        title.setText(R.string.import_title);
        title.setTextColor(Color.WHITE);
        title.setTextSize(24.0f);
        title.setGravity(Gravity.CENTER);
        page.addView(title, matchWrapParameters());

        statusView = new TextView(this);
        statusView.setText(R.string.import_instructions);
        statusView.setTextColor(Color.rgb(220, 220, 224));
        statusView.setTextSize(16.0f);
        statusView.setGravity(Gravity.CENTER);
        LinearLayout.LayoutParams statusParameters = matchWrapParameters();
        statusParameters.setMargins(0, itemSpacing, 0, itemSpacing);
        page.addView(statusView, statusParameters);

        progressView = new ProgressBar(this);
        progressView.setIndeterminate(true);
        progressView.setVisibility(View.GONE);
        page.addView(progressView, wrapParameters());

        chooseButton = new Button(this);
        chooseButton.setText(R.string.import_choose_button);
        chooseButton.setOnClickListener(view -> requestRetailArchive());
        LinearLayout.LayoutParams buttonParameters = wrapParameters();
        buttonParameters.setMargins(0, itemSpacing, 0, 0);
        page.addView(chooseButton, buttonParameters);

        setContentView(page);
    }

    private static LinearLayout.LayoutParams matchWrapParameters() {
        return new LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT,
            LinearLayout.LayoutParams.WRAP_CONTENT);
    }

    private static LinearLayout.LayoutParams wrapParameters() {
        return new LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.WRAP_CONTENT,
            LinearLayout.LayoutParams.WRAP_CONTENT);
    }

    private void requestRetailArchive() {
        if (importRunning) {
            return;
        }

        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        intent.putExtra(Intent.EXTRA_MIME_TYPES, ARCHIVE_MIME_TYPES);
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        try {
            startActivityForResult(intent, REQUEST_RETAIL_ARCHIVE);
        } catch (RuntimeException exception) {
            showError(getString(R.string.import_picker_unavailable));
        }
    }

    private void beginImport(Uri archiveUri, String displayName) {
        if (importRunning) {
            return;
        }

        importRunning = true;
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        progressView.setVisibility(View.VISIBLE);
        chooseButton.setEnabled(false);
        statusView.setText(R.string.import_validating);

        importExecutor.execute(() -> importRetailArchive(archiveUri, displayName));
    }

    private void importRetailArchive(Uri archiveUri, String displayName) {
        final File filesDirectory = getFilesDir();
        final File gameDirectory = new File(filesDirectory, GAME_DIRECTORY);
        final File backupDirectory = new File(filesDirectory, BACKUP_DIRECTORY);
        final String generation = Long.toUnsignedString(System.nanoTime()) + "."
            + Long.toUnsignedString(NEXT_IMPORT_GENERATION.incrementAndGet());
        final File stagingDirectory = new File(filesDirectory,
            STAGING_DIRECTORY_PREFIX + generation);
        final File readyDirectory = new File(filesDirectory,
            READY_DIRECTORY_PREFIX + generation);
        boolean registered = false;

        try {
            checkImportInterrupted();
            synchronized (PROMOTION_LOCK) {
                ACTIVE_IMPORT_DIRECTORIES.add(stagingDirectory.getName());
                ACTIVE_IMPORT_DIRECTORIES.add(readyDirectory.getName());
                registered = true;
                deleteInactiveImportDirectories(filesDirectory);
                deleteDiscardedDirectories(filesDirectory);
            }
            if (!stagingDirectory.mkdir()) {
                throw new IOException("Could not create the private staging directory.");
            }

            final GameDataArchiveExtractor.Result progress;
            ContentResolver resolver = getContentResolver();
            ParcelFileDescriptor descriptor = resolver.openFileDescriptor(
                archiveUri, "r");
            if (descriptor == null) {
                throw new IOException("The selected archive could not be opened.");
            }
            try (FileInputStream input =
                     new ParcelFileDescriptor.AutoCloseInputStream(descriptor)) {
                progress = GameDataArchiveExtractor.extract(input.getChannel(), displayName,
                    stagingDirectory, this::postImportProgress);
            }

            File retailRoot = GameDataImportPolicy.locateRetailRoot(stagingDirectory);
            checkImportInterrupted();
            atomicMove(retailRoot, readyDirectory);
            if (!retailRoot.equals(stagingDirectory)) {
                deleteRecursively(stagingDirectory);
            }
            GameDataImportPolicy.validateRetailDirectory(readyDirectory);

            checkImportInterrupted();
            synchronized (PROMOTION_LOCK) {
                checkImportInterrupted();
                recoverInterruptedPromotion(gameDirectory, backupDirectory);
                if (GameDataImportPolicy.isValidRetailDirectory(gameDirectory)) {
                    // A previous Activity's import completed while this archive
                    // was unpacking. Preserve that valid install.
                    deleteRecursively(readyDirectory);
                } else {
                    promoteStagingDirectory(readyDirectory, gameDirectory,
                        backupDirectory);
                    deleteRecursively(backupDirectory);
                }
            }

            mainHandler.post(() -> {
                if (isFinishing() || isDestroyed()) {
                    return;
                }
                statusView.setText(getString(R.string.import_complete,
                    progress.fileCount, formatMegabytes(progress.byteCount)));
                launchGame();
            });
        } catch (Exception exception) {
            deleteRecursively(stagingDirectory);
            deleteRecursively(readyDirectory);
            final String detail = exception.getMessage() == null
                ? exception.getClass().getSimpleName() : exception.getMessage();
            mainHandler.post(() -> showError(detail));
        } finally {
            if (registered) {
                synchronized (PROMOTION_LOCK) {
                    ACTIVE_IMPORT_DIRECTORIES.remove(stagingDirectory.getName());
                    ACTIVE_IMPORT_DIRECTORIES.remove(readyDirectory.getName());
                }
            }
            try {
                revokeUriPermission(archiveUri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
            } catch (RuntimeException ignored) {
                // The provider may already have withdrawn its transient grant.
            }
        }
    }

    private String queryDisplayName(Uri archiveUri) {
        try (Cursor cursor = getContentResolver().query(archiveUri,
            new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null)) {
            if (cursor != null && cursor.moveToFirst()) {
                String displayName = cursor.getString(0);
                if (displayName != null && !displayName.isEmpty()) {
                    return displayName;
                }
            }
        } catch (RuntimeException ignored) {
            // Format detection primarily uses the file signature. A display
            // name is only needed for legacy TAR files without a ustar marker.
        }
        return "selected archive";
    }

    private void postImportProgress(long fileCount, long byteCount,
        String currentName) {
        long now = System.nanoTime();
        if (now - lastProgressUpdateNanos < PROGRESS_INTERVAL_NANOS) {
            return;
        }
        lastProgressUpdateNanos = now;
        final double megabytes = formatMegabytes(byteCount);
        mainHandler.post(() -> {
            if (!isFinishing() && !isDestroyed() && statusView != null) {
                statusView.setText(getString(R.string.import_progress,
                    fileCount, megabytes, currentName));
            }
        });
    }

    private static double formatMegabytes(long bytes) {
        return bytes / (1024.0 * 1024.0);
    }

    private static void checkImportInterrupted() throws InterruptedIOException {
        if (Thread.currentThread().isInterrupted()) {
            throw new InterruptedIOException("Import was interrupted.");
        }
    }

    private static void recoverInterruptedPromotion(File gameDirectory,
        File backupDirectory) {
        if (GameDataImportPolicy.isValidRetailDirectory(gameDirectory)) {
            return;
        }

        if (GameDataImportPolicy.isValidRetailDirectory(backupDirectory)) {
            File discardedDirectory = null;
            try {
                if (gameDirectory.exists()) {
                    discardedDirectory = uniqueDiscardedDirectory(gameDirectory);
                    atomicMove(gameDirectory, discardedDirectory);
                }
                atomicMove(backupDirectory, gameDirectory);
            } catch (IOException exception) {
                if (discardedDirectory != null && discardedDirectory.exists()
                    && !gameDirectory.exists()) {
                    try {
                        atomicMove(discardedDirectory, gameDirectory);
                    } catch (IOException rollbackIgnored) {
                        // Keep both directories for the next recovery attempt.
                    }
                }
            }
            return;
        }

        if (!gameDirectory.exists() && backupDirectory.exists()) {
            try {
                atomicMove(backupDirectory, gameDirectory);
            } catch (IOException ignored) {
                // A new import can replace the incomplete directory and remove
                // the backup after it has been staged successfully.
            }
        }
        // Staging and ready trees are never promoted after process death. They
        // are removed on the next import or successful-launch cleanup rather
        // than blocking the UI thread.
    }

    private static void promoteStagingDirectory(File stagingDirectory,
        File gameDirectory, File backupDirectory) throws IOException {
        File displacedDirectory = null;
        boolean oldGameIsBackup = false;
        if (gameDirectory.exists()) {
            if (backupDirectory.exists()) {
                displacedDirectory = uniqueDiscardedDirectory(gameDirectory);
                atomicMove(gameDirectory, displacedDirectory);
            } else {
                atomicMove(gameDirectory, backupDirectory);
                oldGameIsBackup = true;
            }
        }

        try {
            atomicMove(stagingDirectory, gameDirectory);
        } catch (IOException exception) {
            if (!gameDirectory.exists()) {
                try {
                    if (oldGameIsBackup) {
                        atomicMove(backupDirectory, gameDirectory);
                    } else if (displacedDirectory != null) {
                        atomicMove(displacedDirectory, gameDirectory);
                    }
                } catch (IOException rollbackException) {
                    exception.addSuppressed(rollbackException);
                }
            }
            throw exception;
        }

        deleteRecursively(backupDirectory);
        deleteRecursively(displacedDirectory);
    }

    private static File uniqueDiscardedDirectory(File gameDirectory) {
        return new File(gameDirectory.getParentFile(), "game.discarded."
            + Long.toUnsignedString(System.nanoTime()));
    }

    private static void deleteDiscardedDirectories(File filesDirectory) {
        File[] children = filesDirectory.listFiles();
        if (children == null) {
            return;
        }
        for (File child : children) {
            if (child.getName().startsWith("game.discarded.")) {
                deleteRecursively(child);
            }
        }
    }

    private static void deleteInactiveImportDirectories(File filesDirectory) {
        File[] children = filesDirectory.listFiles();
        if (children == null) {
            return;
        }
        for (File child : children) {
            String name = child.getName();
            boolean isImportDirectory = LEGACY_STAGING_DIRECTORY.equals(name)
                || LEGACY_READY_DIRECTORY.equals(name)
                || name.startsWith(STAGING_DIRECTORY_PREFIX)
                || name.startsWith(READY_DIRECTORY_PREFIX);
            if (isImportDirectory && !ACTIVE_IMPORT_DIRECTORIES.contains(name)) {
                deleteRecursively(child);
            }
        }
    }

    private static void atomicMove(File source, File destination)
        throws IOException {
        try {
            Files.move(source.toPath(), destination.toPath(),
                StandardCopyOption.ATOMIC_MOVE);
        } catch (AtomicMoveNotSupportedException exception) {
            throw new IOException("Private storage does not support atomic installation.",
                exception);
        }
    }

    private static void deleteRecursively(File target) {
        if (target == null || !target.exists()) {
            return;
        }
        if (Files.isDirectory(target.toPath(), LinkOption.NOFOLLOW_LINKS)) {
            File[] children = target.listFiles();
            if (children != null) {
                for (File child : children) {
                    deleteRecursively(child);
                }
            }
        }
        target.delete();
    }

    private void showError(String detail) {
        importRunning = false;
        if (isFinishing() || isDestroyed() || statusView == null) {
            return;
        }
        progressView.setVisibility(View.GONE);
        getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        statusView.setText(getString(R.string.import_failed, detail));
        chooseButton.setText(R.string.import_retry_button);
        chooseButton.setEnabled(true);
    }

    private void launchGame() {
        getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        Intent intent = new Intent(this, AmnesiaActivity.class);
        intent.addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP);
        startActivity(intent);
        finish();
    }

}
