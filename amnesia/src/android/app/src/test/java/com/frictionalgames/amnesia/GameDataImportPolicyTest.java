package com.frictionalgames.amnesia;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;
import static org.junit.Assert.fail;

import org.junit.Rule;
import org.junit.Test;
import org.junit.rules.TemporaryFolder;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

public final class GameDataImportPolicyTest {
    @Rule
    public final TemporaryFolder temporaryFolder = new TemporaryFolder();

    @Test
    public void normalizesPortableRelativePaths() throws Exception {
        assertEquals("Amnesia/config/main_init.cfg",
            GameDataImportPolicy.normalizeArchivePath(
                "./Amnesia/config/main_init.cfg"));
        assertEquals("Amnesia",
            GameDataImportPolicy.normalizeArchivePath("Amnesia/"));
        assertEquals("", GameDataImportPolicy.normalizeArchivePath("./"));
    }

    @Test
    public void rejectsTraversalAbsoluteAndNonPortablePaths() throws Exception {
        assertRejected("../outside");
        assertRejected("data/../../outside");
        assertRejected("/absolute/path");
        assertRejected("C:\\outside\\path");
        assertRejected("data//file");
        assertRejected("data/evil\0name");
        assertRejected("data/" + repeat("x", 256));
        assertRejected("data/" + repeat("\u20ac", 86));
    }

    @Test
    public void resolvesOnlyBelowExtractionRoot() throws Exception {
        File root = temporaryFolder.newFolder("root");
        File resolved = GameDataImportPolicy.resolveArchiveTarget(root,
            "top/config/main_init.cfg");
        assertTrue(resolved.getCanonicalPath().startsWith(
            root.getCanonicalPath() + File.separator));
    }

    @Test
    public void findsRetailRootInsideCommonArchiveWrappers() throws Exception {
        File extraction = temporaryFolder.newFolder("extract");
        File retail = new File(extraction,
            "Steam/steamapps/common/Amnesia The Dark Descent");
        createRetailFixture(retail);

        assertEquals(retail.getCanonicalFile(),
            GameDataImportPolicy.locateRetailRoot(extraction).getCanonicalFile());
        assertTrue(GameDataImportPolicy.isValidRetailDirectory(retail));
    }

    @Test
    public void rejectsSpoofedOrIncompleteMarkerFiles() throws Exception {
        File retail = temporaryFolder.newFolder("retail");
        createRetailFixture(retail);
        Files.write(new File(retail, "resources.cfg").toPath(),
            "not a resource manifest".getBytes(StandardCharsets.UTF_8));

        assertFalse(GameDataImportPolicy.isValidRetailDirectory(retail));
    }

    @Test
    public void rejectsAmbiguousMultipleRetailRoots() throws Exception {
        File extraction = temporaryFolder.newFolder("ambiguous");
        createRetailFixture(new File(extraction, "copy-one"));
        createRetailFixture(new File(extraction, "copy-two"));

        try {
            GameDataImportPolicy.locateRetailRoot(extraction);
            fail("Expected ambiguous archive rejection");
        } catch (IOException expected) {
            assertTrue(expected.getMessage().contains("more than one"));
        }
    }

    @Test
    public void enforcesDeclaredArchiveBudgets() throws Exception {
        GameDataImportPolicy.checkArchiveEntryBudget(1, 0, 1024);
        GameDataImportPolicy.checkArchiveEntryBudget(1, 0,
            3L * 1024L * 1024L * 1024L);
        try {
            GameDataImportPolicy.checkArchiveEntryBudget(
                GameDataImportPolicy.MAX_ARCHIVE_ENTRIES + 1, 0, 0);
            fail("Expected entry-count rejection");
        } catch (IOException expected) {
            assertTrue(expected.getMessage().contains("too many"));
        }
        try {
            GameDataImportPolicy.checkArchiveEntryBudget(1, 0,
                GameDataImportPolicy.MAX_SINGLE_FILE_BYTES + 1);
            fail("Expected file-size rejection");
        } catch (IOException expected) {
            assertTrue(expected.getMessage().contains("too large"));
        }
    }

    @Test
    public void enforcesCumulativeNormalizedPathBudgetInUtf8Bytes()
        throws Exception {
        long nearlyFull = GameDataImportPolicy.MAX_NORMALIZED_PATH_BYTES - 3;
        assertEquals(GameDataImportPolicy.MAX_NORMALIZED_PATH_BYTES,
            GameDataImportPolicy.addNormalizedPathBytes(nearlyFull, "\u20ac"));
        try {
            GameDataImportPolicy.addNormalizedPathBytes(
                GameDataImportPolicy.MAX_NORMALIZED_PATH_BYTES, "x");
            fail("Expected path-metadata rejection");
        } catch (IOException expected) {
            assertTrue(expected.getMessage().contains("path metadata"));
        }
    }

    @Test
    public void enforcesRawZipCentralFilenameBudgets() throws Exception {
        long nearlyFull = GameDataImportPolicy.MAX_NORMALIZED_PATH_BYTES - 4;
        assertEquals(GameDataImportPolicy.MAX_NORMALIZED_PATH_BYTES,
            GameDataImportPolicy.addZipCentralNameBytes(nearlyFull, 4));
        try {
            GameDataImportPolicy.addZipCentralNameBytes(0,
                GameDataImportPolicy.MAX_ZIP_ENTRY_NAME_BYTES + 1);
            fail("Expected individual ZIP filename rejection");
        } catch (IOException expected) {
            assertTrue(expected.getMessage().contains("filename length"));
        }
        try {
            GameDataImportPolicy.addZipCentralNameBytes(
                GameDataImportPolicy.MAX_NORMALIZED_PATH_BYTES, 1);
            fail("Expected aggregate ZIP filename rejection");
        } catch (IOException expected) {
            assertTrue(expected.getMessage().contains("filename metadata"));
        }
    }

    @Test
    public void enforcesTarExtensionMetadataBudgets() throws Exception {
        long nearlyFull = GameDataImportPolicy.MAX_TAR_METADATA_BYTES - 4;
        assertEquals(GameDataImportPolicy.MAX_TAR_METADATA_BYTES,
            GameDataImportPolicy.addTarMetadataBytes(nearlyFull, 4,
                GameDataImportPolicy.MAX_TAR_GNU_NAME_BYTES));
        try {
            GameDataImportPolicy.addTarMetadataBytes(0,
                GameDataImportPolicy.MAX_TAR_GNU_NAME_BYTES + 1,
                GameDataImportPolicy.MAX_TAR_GNU_NAME_BYTES);
            fail("Expected TAR extension size rejection");
        } catch (IOException expected) {
            assertTrue(expected.getMessage().contains("oversized"));
        }
        try {
            GameDataImportPolicy.addTarMetadataBytes(
                GameDataImportPolicy.MAX_TAR_METADATA_BYTES, 1,
                GameDataImportPolicy.MAX_TAR_PAX_HEADER_BYTES);
            fail("Expected aggregate TAR metadata rejection");
        } catch (IOException expected) {
            assertTrue(expected.getMessage().contains("too much"));
        }
    }

    @Test
    public void skipsVersionedDesktopExecutablesAndLibraries() {
        assertTrue(GameDataImportPolicy.shouldSkipFile("Amnesia.bin.x86_64"));
        assertTrue(GameDataImportPolicy.shouldSkipFile("lib/libexample.so.1"));
        assertTrue(GameDataImportPolicy.shouldSkipFile("launcher.exe"));
        assertFalse(GameDataImportPolicy.shouldSkipFile(
            "models/player/hands/hands.msh"));
    }

    static void createRetailFixture(File root) throws IOException {
        write(root, "resources.cfg",
            "<Resources><Directory Path=\"/maps\" /></Resources>");
        write(root, "materials.cfg", "<Materials />");
        write(root, "config/main_init.cfg",
            "<Main><ConfigFiles Resources=\"resources.cfg\" />"
                + "<Directories MainSaveFolder=\"Main\" /></Main>");
        write(root, "config/game.cfg", "<Game />");
        write(root, "config/menu.cfg", "<Menu />");
        write(root, "config/pre_menu.cfg", "<PreMenu />");
        write(root, "config/base_english.lang", "<LANGUAGE />");
        write(root, "config/lang_main/english.lang", "<LANGUAGE />");
        write(root, "maps/main/ch01/00_rainy_hall.map", "map data");
        write(root, "maps/main/ch01/00_rainy_hall.hps", "void OnStart() {}");
        write(root, "fonts/eng/menu.fnt", "font data");
        write(root, "gui/default/gui_def_checkbox_checked.tga", "image data");
        write(root, "graphics/main_menu/menu_gamma.tga", "image data");
        write(root, "core/shaders/deferred_base_frag.glsl", "void main() {}");
        write(root, "sounds/EnemySounds.dat", "sound data");
        write(root, "music/00_event_gallery.ogg", "music data");
        write(root, "entities/bottle/amnesia/amnesia_bottle.ent", "entity data");
        write(root, "models/hand_objects/lantern/lantern.ho", "model data");
        write(root, "static_objects/castlebase/castlebase_ceiling.mat",
            "material data");
        write(root, "textures/decals/blood_alchemy_circles.mat",
            "material data");
    }

    private static void write(File root, String relativePath, String text)
        throws IOException {
        File file = new File(root,
            relativePath.replace('/', File.separatorChar));
        Files.createDirectories(file.getParentFile().toPath());
        Files.write(file.toPath(), text.getBytes(StandardCharsets.UTF_8));
    }

    private static void assertRejected(String path) throws Exception {
        try {
            GameDataImportPolicy.normalizeArchivePath(path);
            fail("Expected rejection for " + path);
        } catch (IOException expected) {
            // Expected.
        }
    }

    private static String repeat(String text, int count) {
        StringBuilder repeated = new StringBuilder(text.length() * count);
        for (int index = 0; index < count; index++) {
            repeated.append(text);
        }
        return repeated.toString();
    }
}
