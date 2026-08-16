package com.frictionalgames.amnesia;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InterruptedIOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;

/** Pure filesystem and archive-name policy shared by the launcher and tests. */
final class GameDataImportPolicy {
    static final int MAX_PATH_LENGTH = 1024;
    static final int MAX_PATH_DEPTH = 64;
    static final int MAX_LAYOUT_SEARCH_DEPTH = 8;
    static final int MAX_ARCHIVE_ENTRIES = 100_000;
    static final long MAX_NORMALIZED_PATH_BYTES = 32L * 1024L * 1024L;
    static final long MAX_ZIP_CENTRAL_DIRECTORY_BYTES = 64L * 1024L * 1024L;
    static final int MAX_ZIP_ENTRY_NAME_BYTES = MAX_PATH_LENGTH * 4;
    static final long MAX_TAR_GNU_NAME_BYTES = MAX_ZIP_ENTRY_NAME_BYTES;
    static final long MAX_TAR_PAX_HEADER_BYTES = 64L * 1024L;
    static final long MAX_TAR_METADATA_BYTES = MAX_NORMALIZED_PATH_BYTES;
    static final int MAX_TAR_EXTENSION_DEPTH = 64;
    static final long MAX_ARCHIVE_FILE_BYTES = 12L * 1024L * 1024L * 1024L;
    static final long MAX_SINGLE_FILE_BYTES = 4L * 1024L * 1024L * 1024L;
    static final long MAX_EXPANDED_BYTES = 12L * 1024L * 1024L * 1024L;
    static final long MIN_FREE_SPACE_BYTES = 128L * 1024L * 1024L;

    private static final int MAX_CONFIG_BYTES = 2 * 1024 * 1024;
    private static final int MAX_LAYOUT_DIRECTORIES = 100_000;

    private static final String[] REQUIRED_RETAIL_FILES = {
        "resources.cfg",
        "materials.cfg",
        "config/main_init.cfg",
        "config/game.cfg",
        "config/menu.cfg",
        "config/pre_menu.cfg",
        "config/base_english.lang",
        "config/lang_main/english.lang",
        "maps/main/ch01/00_rainy_hall.map",
        "maps/main/ch01/00_rainy_hall.hps",
        "fonts/eng/menu.fnt",
        "gui/default/gui_def_checkbox_checked.tga",
        "graphics/main_menu/menu_gamma.tga",
        "core/shaders/deferred_base_frag.glsl",
        "sounds/EnemySounds.dat",
        "music/00_event_gallery.ogg",
        "entities/bottle/amnesia/amnesia_bottle.ent",
        "models/hand_objects/lantern/lantern.ho",
        "static_objects/castlebase/castlebase_ceiling.mat",
        "textures/decals/blood_alchemy_circles.mat"
    };

    private static final String[] SKIPPED_FILE_SUFFIXES = {
        ".exe", ".dll", ".so", ".dylib", ".bin", ".a", ".pdb",
        ".pdf", ".zip", ".rar", ".7z", ".tar", ".gz", ".bz2",
        ".xz", ".appimage", ".bat", ".sh"
    };

    private GameDataImportPolicy() {
    }

    static String normalizeArchivePath(String rawName) throws IOException {
        if (rawName == null || rawName.isEmpty()) {
            throw new IOException("The archive contains an unnamed entry.");
        }
        if (rawName.length() > MAX_PATH_LENGTH) {
            throw new IOException("The archive contains a path that is too long.");
        }
        if (rawName.charAt(0) == '/' || rawName.charAt(0) == '\\') {
            throw new IOException("The archive contains an absolute path.");
        }
        if (rawName.indexOf('\\') >= 0) {
            throw new IOException("The archive contains a non-portable path.");
        }

        String trimmed = rawName;
        while (trimmed.endsWith("/") && trimmed.length() > 1) {
            trimmed = trimmed.substring(0, trimmed.length() - 1);
        }

        StringBuilder normalized = new StringBuilder(trimmed.length());
        int componentCount = 0;
        for (String component : trimmed.split("/", -1)) {
            if (component.isEmpty()) {
                throw new IOException("The archive contains an empty path component.");
            }
            if (".".equals(component)) {
                continue;
            }
            if ("..".equals(component)) {
                throw new IOException("The archive attempts to leave its destination.");
            }
            if (component.getBytes(StandardCharsets.UTF_8).length > 255) {
                throw new IOException("The archive contains a file name that is too long.");
            }
            for (int index = 0; index < component.length(); index++) {
                char character = component.charAt(index);
                if (character == 0 || character < 0x20 || character == 0x7f) {
                    throw new IOException("The archive contains an invalid file name.");
                }
            }
            if (++componentCount > MAX_PATH_DEPTH) {
                throw new IOException("The archive is nested too deeply.");
            }
            if (normalized.length() > 0) {
                normalized.append('/');
            }
            normalized.append(component);
        }
        return normalized.toString();
    }

    static File resolveArchiveTarget(File extractionRoot, String rawName)
        throws IOException {
        String normalized = normalizeArchivePath(rawName);
        if (normalized.isEmpty()) {
            return extractionRoot;
        }

        File target = new File(extractionRoot,
            normalized.replace('/', File.separatorChar));
        String rootPath = extractionRoot.getCanonicalPath();
        String targetPath = target.getCanonicalPath();
        if (!targetPath.startsWith(rootPath + File.separator)) {
            throw new IOException("The archive attempts to leave its destination.");
        }
        return target;
    }

    static boolean shouldSkipFile(String normalizedName) {
        String lowerName = normalizedName.toLowerCase(Locale.ROOT);
        if (lowerName.endsWith("/.ds_store") || ".ds_store".equals(lowerName)) {
            return true;
        }
        int finalSeparator = lowerName.lastIndexOf('/');
        String baseName = finalSeparator < 0
            ? lowerName : lowerName.substring(finalSeparator + 1);
        if (baseName.contains(".bin.") || baseName.contains(".so.")) {
            return true;
        }
        for (String suffix : SKIPPED_FILE_SUFFIXES) {
            if (lowerName.endsWith(suffix)) {
                return true;
            }
        }
        return false;
    }

    static void checkArchiveEntryBudget(int entryCount, long expandedBytes,
        long declaredSize) throws IOException {
        if (entryCount > MAX_ARCHIVE_ENTRIES) {
            throw new IOException("The archive contains too many files.");
        }
        if (declaredSize > MAX_SINGLE_FILE_BYTES) {
            throw new IOException("The archive contains a file that is too large.");
        }
        if (declaredSize >= 0
            && expandedBytes > MAX_EXPANDED_BYTES - declaredSize) {
            throw new IOException("The archive expands beyond the safe size limit.");
        }
    }

    static long addNormalizedPathBytes(long accumulatedBytes,
        String normalizedName) throws IOException {
        long nameBytes = normalizedName.getBytes(StandardCharsets.UTF_8).length;
        if (accumulatedBytes > MAX_NORMALIZED_PATH_BYTES - nameBytes) {
            throw new IOException("The archive contains too much path metadata.");
        }
        return accumulatedBytes + nameBytes;
    }

    static long addZipCentralNameBytes(long accumulatedBytes,
        int rawNameBytes) throws IOException {
        if (rawNameBytes <= 0 || rawNameBytes > MAX_ZIP_ENTRY_NAME_BYTES) {
            throw new IOException("The ZIP archive contains an invalid filename length.");
        }
        if (accumulatedBytes > MAX_NORMALIZED_PATH_BYTES - rawNameBytes) {
            throw new IOException("The ZIP archive contains too much filename metadata.");
        }
        return accumulatedBytes + rawNameBytes;
    }

    static long addTarMetadataBytes(long accumulatedBytes, long entryBytes,
        long perEntryLimit) throws IOException {
        if (entryBytes < 0 || entryBytes > perEntryLimit) {
            throw new IOException("The TAR archive contains oversized extension metadata.");
        }
        if (accumulatedBytes > MAX_TAR_METADATA_BYTES - entryBytes) {
            throw new IOException("The TAR archive contains too much extension metadata.");
        }
        return accumulatedBytes + entryBytes;
    }

    static boolean isValidRetailDirectory(File directory) {
        try {
            validateRetailDirectory(directory);
            return true;
        } catch (IOException | RuntimeException exception) {
            return false;
        }
    }

    static void validateRetailDirectory(File directory) throws IOException {
        if (!isDirectoryWithoutLinks(directory)) {
            throw new IOException("The archive does not contain a game folder.");
        }
        for (String requiredPath : REQUIRED_RETAIL_FILES) {
            File requiredFile = new File(directory,
                requiredPath.replace('/', File.separatorChar));
            if (!isRegularFileWithoutLinks(requiredFile)
                || requiredFile.length() <= 0) {
                throw new IOException("The game data is missing " + requiredPath + ".");
            }
        }

        requireTextMarkers(new File(directory, "resources.cfg"),
            "resources", "directory");
        requireTextMarkers(new File(directory, "config/main_init.cfg"),
            "configfiles", "resources", "directories");
    }

    static File locateRetailRoot(File extractionRoot) throws IOException {
        if (!isDirectoryWithoutLinks(extractionRoot)) {
            throw new IOException("The archive could not be unpacked.");
        }

        ArrayDeque<SearchDirectory> pending = new ArrayDeque<>();
        pending.add(new SearchDirectory(extractionRoot, 0));
        List<File> candidates = new ArrayList<>();
        Set<String> visited = new HashSet<>();

        while (!pending.isEmpty()) {
            checkInterrupted();
            SearchDirectory current = pending.removeFirst();
            String canonicalPath = current.directory.getCanonicalPath();
            if (!visited.add(canonicalPath)) {
                throw new IOException("The unpacked archive contains a directory cycle.");
            }
            if (visited.size() > MAX_LAYOUT_DIRECTORIES) {
                throw new IOException("The archive contains too many directories.");
            }

            if (isValidRetailDirectory(current.directory)) {
                candidates.add(current.directory);
                // A complete retail root can contain custom stories and other
                // folders with config-like files. They are not separate games.
                continue;
            }
            if (current.depth >= MAX_LAYOUT_SEARCH_DEPTH) {
                continue;
            }

            File[] children = current.directory.listFiles();
            if (children == null) {
                throw new IOException("A directory in the archive could not be read.");
            }
            for (File child : children) {
                checkInterrupted();
                if (isDirectoryWithoutLinks(child)) {
                    pending.addLast(new SearchDirectory(child,
                        current.depth + 1));
                }
            }
        }

        if (candidates.isEmpty()) {
            throw new IOException("No complete Amnesia: The Dark Descent game data was found. "
                + "The archive must include resources.cfg, config/main_init.cfg, "
                + "the original maps/main/ch01 files, and the retail asset folders.");
        }
        if (candidates.size() != 1) {
            throw new IOException("The archive contains more than one complete game folder.");
        }
        return candidates.get(0);
    }

    private static void checkInterrupted() throws InterruptedIOException {
        if (Thread.currentThread().isInterrupted()) {
            throw new InterruptedIOException("Import was interrupted.");
        }
    }

    private static boolean isDirectoryWithoutLinks(File file) {
        return Files.isDirectory(file.toPath(), LinkOption.NOFOLLOW_LINKS)
            && !Files.isSymbolicLink(file.toPath());
    }

    private static boolean isRegularFileWithoutLinks(File file) {
        return Files.isRegularFile(file.toPath(), LinkOption.NOFOLLOW_LINKS)
            && !Files.isSymbolicLink(file.toPath());
    }

    private static void requireTextMarkers(File file, String... markers)
        throws IOException {
        long length = file.length();
        if (length <= 0 || length > MAX_CONFIG_BYTES) {
            throw new IOException(file.getName() + " has an invalid size.");
        }

        byte[] contents;
        try (InputStream input = new FileInputStream(file);
             ByteArrayOutputStream output = new ByteArrayOutputStream((int) length)) {
            byte[] buffer = new byte[16 * 1024];
            int count;
            while ((count = input.read(buffer)) != -1) {
                output.write(buffer, 0, count);
            }
            contents = output.toByteArray();
        }

        for (byte value : contents) {
            if (value == 0) {
                throw new IOException(file.getName() + " is not a text configuration file.");
            }
        }
        String text = new String(contents, StandardCharsets.UTF_8)
            .toLowerCase(Locale.ROOT);
        for (String marker : markers) {
            if (!text.contains(marker)) {
                throw new IOException(file.getName()
                    + " does not match the retail game configuration.");
            }
        }
    }

    private static final class SearchDirectory {
        final File directory;
        final int depth;

        SearchDirectory(File directory, int depth) {
            this.directory = directory;
            this.depth = depth;
        }
    }
}
