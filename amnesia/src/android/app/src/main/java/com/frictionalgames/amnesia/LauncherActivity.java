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
import android.provider.DocumentsContract;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;

import java.io.BufferedInputStream;
import java.io.BufferedOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InterruptedIOException;
import java.nio.file.AtomicMoveNotSupportedException;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * Verifies or imports the user's retail data before entering SDLActivity.
 * The selected document tree is read once and copied into app-private storage;
 * the application never requests broad storage access.
 */
public final class LauncherActivity extends Activity {
    public static final String EXTRA_PREPARE_ONLY = "hpl2.prepare_only";

    private static final int REQUEST_RETAIL_TREE = 1001;
    private static final int COPY_BUFFER_SIZE = 128 * 1024;
    private static final int MAX_TREE_DEPTH = 64;
    private static final long PROGRESS_INTERVAL_NANOS = 200_000_000L;

    private static final String GAME_DIRECTORY = "game";
    private static final String STAGING_DIRECTORY = "game.importing";
    private static final String BACKUP_DIRECTORY = "game.previous";

    private static final String[] CHILD_PROJECTION = {
        DocumentsContract.Document.COLUMN_DOCUMENT_ID,
        DocumentsContract.Document.COLUMN_DISPLAY_NAME,
        DocumentsContract.Document.COLUMN_MIME_TYPE
    };

    private static final String[] SKIPPED_FILE_SUFFIXES = {
        ".exe", ".dll", ".so", ".dylib", ".bin", ".a", ".pdb",
        ".pdf", ".zip", ".rar", ".7z", ".tar", ".gz", ".bz2",
        ".xz", ".appimage", ".bat", ".sh"
    };

    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private final ExecutorService importExecutor = Executors.newSingleThreadExecutor();

    private TextView statusView;
    private ProgressBar progressView;
    private Button chooseButton;
    private boolean importRunning;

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
        final File stagingDirectory = new File(filesDirectory, STAGING_DIRECTORY);
        final File backupDirectory = new File(filesDirectory, BACKUP_DIRECTORY);

        recoverInterruptedPromotion(gameDirectory, backupDirectory);
        if (isValidRetailDirectory(gameDirectory)) {
            importExecutor.execute(() -> {
                deleteRecursively(stagingDirectory);
                deleteRecursively(backupDirectory);
                deleteDiscardedDirectories(filesDirectory);
            });
            launchGame();
            return;
        }

        // Some debug-only device images disable run-as but still let adb write
        // the app-specific external directory. Keep that development fallback;
        // production builds always require the canonical private import above.
        if (isDebuggable() && externalFilesDirectory != null
            && isValidRetailDirectory(new File(externalFilesDirectory,
                GAME_DIRECTORY))) {
            launchGame();
            return;
        }

        createImportView();
        if (savedInstanceState == null) {
            mainHandler.post(this::requestRetailTree);
        }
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
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQUEST_RETAIL_TREE) {
            return;
        }

        if (resultCode != RESULT_OK || data == null || data.getData() == null) {
            showError(getString(R.string.import_no_folder));
            return;
        }

        beginImport(data.getData());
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
        chooseButton.setOnClickListener(view -> requestRetailTree());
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

    private void requestRetailTree() {
        if (importRunning) {
            return;
        }

        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION
            | Intent.FLAG_GRANT_PREFIX_URI_PERMISSION);
        try {
            startActivityForResult(intent, REQUEST_RETAIL_TREE);
        } catch (RuntimeException exception) {
            showError(getString(R.string.import_picker_unavailable));
        }
    }

    private void beginImport(Uri treeUri) {
        if (importRunning) {
            return;
        }

        importRunning = true;
        progressView.setVisibility(View.VISIBLE);
        chooseButton.setEnabled(false);
        statusView.setText(R.string.import_validating);

        importExecutor.execute(() -> importRetailTree(treeUri));
    }

    private void importRetailTree(Uri treeUri) {
        final File filesDirectory = getFilesDir();
        final File gameDirectory = new File(filesDirectory, GAME_DIRECTORY);
        final File stagingDirectory = new File(filesDirectory, STAGING_DIRECTORY);
        final File backupDirectory = new File(filesDirectory, BACKUP_DIRECTORY);

        try {
            Uri rootUri = buildRootDocumentUri(treeUri);
            validateSelectedRetailRoot(treeUri, rootUri);

            deleteDiscardedDirectories(filesDirectory);
            deleteRecursively(stagingDirectory);
            if (!stagingDirectory.mkdir()) {
                throw new IOException("Could not create the private staging directory.");
            }

            CopyProgress progress = new CopyProgress();
            Set<String> visitedDocuments = new HashSet<>();
            copyDirectory(treeUri, rootUri, stagingDirectory, visitedDocuments,
                progress, 0);

            if (!isValidRetailDirectory(stagingDirectory)) {
                throw new IOException("The copied folder is missing required game files.");
            }

            promoteStagingDirectory(stagingDirectory, gameDirectory,
                backupDirectory);
            deleteRecursively(backupDirectory);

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
            final String detail = exception.getMessage() == null
                ? exception.getClass().getSimpleName() : exception.getMessage();
            mainHandler.post(() -> showError(detail));
        } finally {
            try {
                revokeUriPermission(treeUri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
            } catch (RuntimeException ignored) {
                // The provider may already have withdrawn its transient grant.
            }
        }
    }

    private Uri buildRootDocumentUri(Uri treeUri) throws IOException {
        try {
            String rootDocumentId = DocumentsContract.getTreeDocumentId(treeUri);
            return DocumentsContract.buildDocumentUriUsingTree(treeUri,
                rootDocumentId);
        } catch (RuntimeException exception) {
            throw new IOException("The selected provider returned an invalid folder.",
                exception);
        }
    }

    private void validateSelectedRetailRoot(Uri treeUri, Uri rootUri)
        throws IOException {
        List<DocumentEntry> rootEntries = listChildren(treeUri, rootUri);
        DocumentEntry resources = findChild(rootEntries, "resources.cfg");
        DocumentEntry config = findChild(rootEntries, "config");
        if (resources == null || resources.isDirectory
            || config == null || !config.isDirectory) {
            throw new IOException(getString(R.string.import_invalid_folder));
        }

        Uri configUri = DocumentsContract.buildDocumentUriUsingTree(treeUri,
            config.documentId);
        DocumentEntry mainInit = findChild(listChildren(treeUri, configUri),
            "main_init.cfg");
        if (mainInit == null || mainInit.isDirectory) {
            throw new IOException(getString(R.string.import_invalid_folder));
        }
    }

    private static DocumentEntry findChild(List<DocumentEntry> entries,
        String wantedName) {
        for (DocumentEntry entry : entries) {
            if (wantedName.equals(entry.displayName)) {
                return entry;
            }
        }
        return null;
    }

    private List<DocumentEntry> listChildren(Uri treeUri, Uri parentUri)
        throws IOException {
        final Uri childrenUri;
        try {
            childrenUri = DocumentsContract.buildChildDocumentsUriUsingTree(
                treeUri, DocumentsContract.getDocumentId(parentUri));
        } catch (RuntimeException exception) {
            throw new IOException("The selected provider returned an invalid directory.",
                exception);
        }

        List<DocumentEntry> entries = new ArrayList<>();
        Set<String> names = new HashSet<>();
        ContentResolver resolver = getContentResolver();
        try (Cursor cursor = resolver.query(childrenUri, CHILD_PROJECTION,
            null, null, null)) {
            if (cursor == null) {
                throw new IOException("The selected folder could not be read.");
            }

            while (cursor.moveToNext()) {
                String documentId = cursor.getString(0);
                String displayName = cursor.getString(1);
                String mimeType = cursor.getString(2);
                validateDocumentEntry(documentId, displayName, names);
                entries.add(new DocumentEntry(documentId, displayName,
                    DocumentsContract.Document.MIME_TYPE_DIR.equals(mimeType)));
            }
        } catch (SecurityException exception) {
            throw new IOException("Access to the selected folder was denied.",
                exception);
        } catch (RuntimeException exception) {
            throw new IOException("The selected folder could not be read.",
                exception);
        }
        return entries;
    }

    private static void validateDocumentEntry(String documentId,
        String displayName, Set<String> siblingNames) throws IOException {
        if (documentId == null || documentId.isEmpty()
            || displayName == null || displayName.isEmpty()
            || ".".equals(displayName) || "..".equals(displayName)
            || displayName.indexOf('/') >= 0 || displayName.indexOf('\\') >= 0
            || displayName.indexOf('\0') >= 0) {
            throw new IOException("The selected folder contains an invalid file name.");
        }
        if (!siblingNames.add(displayName)) {
            throw new IOException("The selected folder contains duplicate file names.");
        }
    }

    private void copyDirectory(Uri treeUri, Uri sourceDirectory,
        File destinationDirectory, Set<String> visitedDocuments,
        CopyProgress progress, int depth) throws IOException {
        checkInterrupted();
        if (depth > MAX_TREE_DEPTH) {
            throw new IOException("The selected folder is nested too deeply.");
        }

        String directoryId = DocumentsContract.getDocumentId(sourceDirectory);
        if (!visitedDocuments.add(directoryId)) {
            throw new IOException("The selected provider returned a directory cycle.");
        }

        for (DocumentEntry entry : listChildren(treeUri, sourceDirectory)) {
            checkInterrupted();
            Uri source = DocumentsContract.buildDocumentUriUsingTree(treeUri,
                entry.documentId);
            File destination = new File(destinationDirectory, entry.displayName);

            if (entry.isDirectory) {
                if (!destination.mkdir()) {
                    throw new IOException("Could not create " + entry.displayName + ".");
                }
                copyDirectory(treeUri, source, destination, visitedDocuments,
                    progress, depth + 1);
            } else if (!shouldSkipFile(entry.displayName)) {
                copyFile(source, destination, progress);
            }
        }
    }

    private void copyFile(Uri source, File destination, CopyProgress progress)
        throws IOException {
        ContentResolver resolver = getContentResolver();
        try (InputStream rawInput = resolver.openInputStream(source)) {
            if (rawInput == null) {
                throw new IOException("Could not open " + destination.getName() + ".");
            }
            try (BufferedInputStream input = new BufferedInputStream(rawInput,
                     COPY_BUFFER_SIZE);
                 FileOutputStream rawOutput = new FileOutputStream(destination);
                 BufferedOutputStream output = new BufferedOutputStream(rawOutput,
                     COPY_BUFFER_SIZE)) {
                byte[] buffer = new byte[COPY_BUFFER_SIZE];
                int count;
                while ((count = input.read(buffer)) != -1) {
                    checkInterrupted();
                    output.write(buffer, 0, count);
                    progress.byteCount += count;
                    maybePostProgress(progress, destination.getName());
                }
            }
            progress.fileCount++;
            maybePostProgress(progress, destination.getName());
        } catch (SecurityException exception) {
            throw new IOException("Access to " + destination.getName()
                + " was denied.", exception);
        } catch (IOException exception) {
            destination.delete();
            throw exception;
        }
    }

    private void maybePostProgress(CopyProgress progress, String currentName) {
        long now = System.nanoTime();
        if (now - progress.lastUpdateNanos < PROGRESS_INTERVAL_NANOS) {
            return;
        }
        progress.lastUpdateNanos = now;
        final long files = progress.fileCount;
        final double megabytes = formatMegabytes(progress.byteCount);
        mainHandler.post(() -> {
            if (!isFinishing() && !isDestroyed() && statusView != null) {
                statusView.setText(getString(R.string.import_progress,
                    files, megabytes, currentName));
            }
        });
    }

    private static boolean shouldSkipFile(String displayName) {
        String lowerName = displayName.toLowerCase(Locale.ROOT);
        for (String suffix : SKIPPED_FILE_SUFFIXES) {
            if (lowerName.endsWith(suffix)) {
                return true;
            }
        }
        return false;
    }

    private static double formatMegabytes(long bytes) {
        return bytes / (1024.0 * 1024.0);
    }

    private static void checkInterrupted() throws InterruptedIOException {
        if (Thread.currentThread().isInterrupted()) {
            throw new InterruptedIOException("Import was interrupted.");
        }
    }

    private static boolean isValidRetailDirectory(File directory) {
        return new File(directory, "resources.cfg").isFile()
            && new File(directory, "config/main_init.cfg").isFile();
    }

    private static void recoverInterruptedPromotion(File gameDirectory,
        File backupDirectory) {
        if (isValidRetailDirectory(gameDirectory)) {
            return;
        }

        if (isValidRetailDirectory(backupDirectory)) {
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
        // A staging tree is never promoted after process death because its two
        // marker files may have been copied before the rest of the retail data.
        // It is removed on the import worker rather than blocking the UI thread.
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
        if (target.isDirectory()) {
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
        statusView.setText(getString(R.string.import_failed, detail));
        chooseButton.setText(R.string.import_retry_button);
        chooseButton.setEnabled(true);
    }

    private void launchGame() {
        Intent intent = new Intent(this, AmnesiaActivity.class);
        intent.addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP);
        startActivity(intent);
        finish();
    }

    private static final class DocumentEntry {
        final String documentId;
        final String displayName;
        final boolean isDirectory;

        DocumentEntry(String documentId, String displayName,
            boolean isDirectory) {
            this.documentId = documentId;
            this.displayName = displayName;
            this.isDirectory = isDirectory;
        }
    }

    private static final class CopyProgress {
        long fileCount;
        long byteCount;
        long lastUpdateNanos;
    }
}
