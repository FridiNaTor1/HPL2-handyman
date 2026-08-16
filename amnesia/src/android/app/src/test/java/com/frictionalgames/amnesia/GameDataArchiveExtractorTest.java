package com.frictionalgames.amnesia;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;
import static org.junit.Assert.fail;

import org.apache.commons.compress.archivers.tar.TarArchiveEntry;
import org.apache.commons.compress.archivers.tar.TarArchiveOutputStream;
import org.apache.commons.compress.archivers.zip.UnixStat;
import org.apache.commons.compress.archivers.zip.ZipArchiveEntry;
import org.apache.commons.compress.archivers.zip.ZipArchiveOutputStream;
import org.apache.commons.compress.archivers.zip.Zip64Mode;
import org.apache.commons.compress.compressors.gzip.GzipCompressorOutputStream;
import org.junit.Rule;
import org.junit.Test;
import org.junit.rules.TemporaryFolder;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.nio.channels.FileChannel;
import java.nio.channels.SeekableByteChannel;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardOpenOption;
import java.util.LinkedHashMap;
import java.util.Map;
import java.util.zip.CRC32;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

public final class GameDataArchiveExtractorTest {
    @Rule
    public final TemporaryFolder temporaryFolder = new TemporaryFolder();

    @Test
    public void extractsZipWithTopLevelGameFolder() throws Exception {
        Map<String, String> files = retailEntries("Amnesia/");
        File destination = temporaryFolder.newFolder("zip");

        GameDataArchiveExtractor.Result result = extractSeekableZip(
            createZip(files), destination);

        assertEquals(files.size(), result.fileCount);
        File retailRoot = GameDataImportPolicy.locateRetailRoot(destination);
        assertEquals("Amnesia", retailRoot.getName());
    }

    @Test
    public void extractsSeekableZipThatForcesZip64Metadata() throws Exception {
        Map<String, String> files = retailEntries("Amnesia/");
        File destination = temporaryFolder.newFolder("zip64");

        GameDataArchiveExtractor.Result result = extractSeekableZip(
            createZip64(files), destination);

        assertEquals(files.size(), result.fileCount);
        assertTrue(GameDataImportPolicy.isValidRetailDirectory(
            new File(destination, "Amnesia")));
    }

    @Test
    public void ignoresLargeLocalOnlyZipExtraWithoutReadingIt() throws Exception {
        LocalExtraZip archive = createZipWithLargeLocalOnlyExtra();
        File archiveFile = temporaryFolder.newFile("local-extra.zip");
        Files.write(archiveFile.toPath(), archive.bytes);
        File destination = temporaryFolder.newFolder("local-extra");

        try (FileChannel file = FileChannel.open(archiveFile.toPath(),
                 StandardOpenOption.READ);
             SeekableByteChannel guarded = new ExtraReadRejectingChannel(file,
                 archive.extraStart, archive.extraEnd)) {
            GameDataArchiveExtractor.extract(guarded, "local-extra.zip",
                destination, null);
        }

        File extracted = new File(destination, "local-extra.txt");
        assertEquals(80L * 1024L, extracted.length());
        assertEquals('s', Files.readAllBytes(extracted.toPath())[0]);
    }

    @Test
    public void extractsGzippedTar() throws Exception {
        Map<String, String> files = retailEntries("Steam/Amnesia/");
        File destination = temporaryFolder.newFolder("tgz");

        GameDataArchiveExtractor.extract(
            new ByteArrayInputStream(createTar(files, true)), "amnesia.tgz",
            destination, null);

        assertTrue(GameDataImportPolicy.isValidRetailDirectory(
            new File(destination, "Steam/Amnesia")));
    }

    @Test
    public void extractsTarWithBoundedGnuLongName() throws Exception {
        StringBuilder name = new StringBuilder("game/");
        while (name.length() < 140) {
            name.append('a');
        }
        name.append(".txt");
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        try (TarArchiveOutputStream tar = new TarArchiveOutputStream(bytes)) {
            tar.setLongFileMode(TarArchiveOutputStream.LONGFILE_GNU);
            addTarFile(tar, name.toString(), "long-name payload");
        }
        File destination = temporaryFolder.newFolder("gnu-long-name");

        GameDataArchiveExtractor.extract(new ByteArrayInputStream(
            bytes.toByteArray()), "long-name.tar", destination, null);

        assertTrue(new File(destination, name.toString()).isFile());
    }

    @Test
    public void extractsTarWithBoundedPaxPath() throws Exception {
        byte[] pax = createPaxRecord("path", "game/pax-name.txt");
        byte[] contents = "pax payload".getBytes(StandardCharsets.UTF_8);
        File destination = temporaryFolder.newFolder("pax-path");

        GameDataArchiveExtractor.extract(new ByteArrayInputStream(
            createGzipWithTarExtensionAndRegular('x', pax,
                "placeholder.txt", contents)), "pax-path.tgz", destination, null);

        assertEquals("pax payload", new String(Files.readAllBytes(
            new File(destination, "game/pax-name.txt").toPath()),
            StandardCharsets.UTF_8));
    }

    @Test
    public void matchesCommonsLeadingNulTarSizeSegmentation() throws Exception {
        File destination = temporaryFolder.newFolder("leading-nul-size");

        GameDataArchiveExtractor.extract(new ByteArrayInputStream(
            createTarWithLeadingNulSize()), "leading-nul.tar", destination, null);

        File first = new File(destination, "first.txt");
        assertTrue(first.isFile());
        assertEquals(0, first.length());
        assertTrue(new File(destination, "second").isDirectory());
    }

    @Test
    public void rejectsTinyGzipWithHugeGnuLongNameDeclaration()
        throws Exception {
        File destination = temporaryFolder.newFolder("gnu-long-name-bomb");

        assertExtractionRejected(createGzipWithTarHeader('L',
            1024L * 1024L * 1024L), "long-name-bomb.tgz", destination,
            "extension metadata");
    }

    @Test
    public void rejectsTinyGzipWithHugePaxDeclaration() throws Exception {
        File destination = temporaryFolder.newFolder("pax-bomb");

        assertExtractionRejected(createGzipWithTarHeader('x',
            1024L * 1024L * 1024L), "pax-bomb.tgz", destination,
            "extension metadata");
    }

    @Test
    public void rejectsSparsePaxKeysForLowerAndUppercaseHeaders()
        throws Exception {
        byte[] sparsePax = createPaxRecord("GNU.sparse.major", "1");
        int[] types = {'x', 'X'};
        for (int type : types) {
            File destination = temporaryFolder.newFolder(
                "sparse-pax-" + (char) type);
            assertExtractionRejected(createGzipWithTarExtension(type, sparsePax),
                "sparse-pax.tgz", destination, "sparse PAX");
        }
    }

    @Test
    public void rejectsExcessiveConsecutiveUppercasePaxHeaders()
        throws Exception {
        byte[] pax = createPaxRecord("comment", "bounded");
        File destination = temporaryFolder.newFolder("pax-depth");

        assertExtractionRejected(createGzipWithRepeatedTarExtensions('X', pax,
            GameDataImportPolicy.MAX_TAR_EXTENSION_DEPTH + 1),
            "pax-depth.tgz", destination, "consecutive extension headers");
    }

    @Test
    public void rejectsPaxSizeOverridesIncludingGlobalAndDeletionForms()
        throws Exception {
        byte[] disguisedHeader = createTarHeader('L',
            1024L * 1024L * 1024L, "hidden-bomb");
        int[] types = {'x', 'X', 'g'};
        String[] values = {"0", ""};
        for (int type : types) {
            for (String value : values) {
                File destination = temporaryFolder.newFolder(
                    "pax-size-" + (char) type + "-" + value.length());
                byte[] pax = createPaxRecord("size", value);
                assertExtractionRejected(
                    createGzipWithTarExtensionAndRegular(type, pax,
                        "carrier.bin", disguisedHeader),
                    "pax-size.tgz", destination, "PAX size overrides");
            }
        }
    }

    @Test
    public void rejectsSchilySparsePaxMetadata() throws Exception {
        String[][] fields = {
            {"SCHILY.filetype", "sparse"},
            {"SCHILY.realsize", "1024"}
        };
        for (int index = 0; index < fields.length; index++) {
            File destination = temporaryFolder.newFolder("schily-sparse-" + index);
            assertExtractionRejected(createGzipWithTarExtension('x',
                createPaxRecord(fields[index][0], fields[index][1])),
                "schily-sparse.tgz", destination, "Sparse PAX");
        }
    }

    @Test
    public void rejectsUnsupportedTarTypeFlagsBeforeCommons() throws Exception {
        int[] types = {'3', '4', '6', 'M', 'Z'};
        for (int type : types) {
            File destination = temporaryFolder.newFolder(
                "tar-type-" + (char) type);
            assertExtractionRejected(createGzipWithTarHeader(type, 0),
                "unsupported-type.tgz", destination, "unsupported entry type");
        }
    }

    @Test
    public void rejectsTarHeaderWithInvalidChecksum() throws Exception {
        byte[] header = createTarHeader('0', 0, "bad-checksum.txt");
        header[0] ^= 0x01;
        File destination = temporaryFolder.newFolder("bad-tar-checksum");

        assertExtractionRejected(gzipTarBytes(header), "bad-checksum.tgz",
            destination, "checksum");
    }

    @Test
    public void rejectsZipPathTraversalWithoutWritingOutside() throws Exception {
        Map<String, String> files = new LinkedHashMap<>();
        files.put("../escaped.txt", "nope");
        File parent = temporaryFolder.newFolder("traversal");
        File destination = new File(parent, "extract");
        assertTrue(destination.mkdir());

        assertExtractionRejected(createZip(files), "bad.zip", destination,
            "leave its destination");
        assertFalse(new File(parent, "escaped.txt").exists());
    }

    @Test
    public void rejectsTarSymbolicLinks() throws Exception {
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        try (TarArchiveOutputStream tar = new TarArchiveOutputStream(bytes)) {
            TarArchiveEntry link = new TarArchiveEntry("game/link",
                TarArchiveEntry.LF_SYMLINK);
            link.setLinkName("../../outside");
            tar.putArchiveEntry(link);
            tar.closeArchiveEntry();
        }
        File destination = temporaryFolder.newFolder("link");

        assertExtractionRejected(bytes.toByteArray(), "bad.tar", destination,
            "link");
    }

    @Test
    public void rejectsZipSymbolicLinksFromCentralDirectory() throws Exception {
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        try (ZipArchiveOutputStream zip = new ZipArchiveOutputStream(bytes)) {
            byte[] target = "../../outside".getBytes(StandardCharsets.UTF_8);
            ZipArchiveEntry link = new ZipArchiveEntry("game/link");
            link.setUnixMode(UnixStat.LINK_FLAG | 0777);
            link.setSize(target.length);
            zip.putArchiveEntry(link);
            zip.write(target);
            zip.closeArchiveEntry();
        }
        File parent = temporaryFolder.newFolder("zip-link");
        File destination = new File(parent, "extract");
        assertTrue(destination.mkdir());

        try {
            extractSeekableZip(bytes.toByteArray(), destination);
            fail("Expected ZIP link rejection");
        } catch (IOException expected) {
            assertTrue(expected.getMessage().contains("link"));
        }
        assertFalse(new File(parent, "outside").exists());
    }

    @Test
    public void rejectsKnownZipUnixSpecialModes() throws Exception {
        ZipArchiveEntry fifo = new ZipArchiveEntry("game/fifo");
        fifo.setUnixMode(0010000 | 0644);
        try {
            GameDataArchiveExtractor.rejectLinksAndSpecialFiles(fifo);
            fail("Expected ZIP special-file rejection");
        } catch (IOException expected) {
            assertTrue(expected.getMessage().contains("special file"));
        }
    }

    @Test
    public void rejectsOversizedZip64EntryTableBeforeOpeningIt() throws Exception {
        File destination = temporaryFolder.newFolder("zip64-entry-bomb");
        try {
            extractSeekableZip(createOversizedZip64EndRecord(), destination);
            fail("Expected ZIP64 entry-count rejection");
        } catch (IOException expected) {
            assertTrue(expected.getMessage().contains("too many files"));
        }
    }

    @Test
    public void rejectsForgedLowCentralDirectoryEntryCount() throws Exception {
        Map<String, String> files = new LinkedHashMap<>();
        files.put("first.txt", "one");
        files.put("second.txt", "two");
        byte[] archive = createZip(files);
        int eocdOffset = findSignatureFromEnd(archive, 0x06054b50);
        writeUnsignedShortLittleEndian(archive, eocdOffset + 8, 1);
        writeUnsignedShortLittleEndian(archive, eocdOffset + 10, 1);
        File destination = temporaryFolder.newFolder("forged-low-count");

        try {
            extractSeekableZip(archive, destination);
            fail("Expected forged entry-count rejection");
        } catch (IOException expected) {
            assertTrue(expected.getMessage().contains("entry count"));
        }
    }

    @Test
    public void rejectsMalformedCentralDirectoryRecordLength() throws Exception {
        Map<String, String> files = new LinkedHashMap<>();
        files.put("only.txt", "payload");
        byte[] archive = createZip(files);
        int centralHeaderOffset = findSignatureFromEnd(archive, 0x02014b50);
        writeUnsignedShortLittleEndian(archive, centralHeaderOffset + 30, 0xffff);
        File destination = temporaryFolder.newFolder("malformed-central-length");

        try {
            extractSeekableZip(archive, destination);
            fail("Expected malformed central-directory rejection");
        } catch (IOException expected) {
            assertTrue(expected.getMessage().contains("record length"));
        }
    }

    @Test
    public void rejectsOversizedCentralDirectoryMetadataDeclaration()
        throws Exception {
        Map<String, String> files = new LinkedHashMap<>();
        files.put("only.txt", "payload");
        byte[] archive = createZip(files);
        int eocdOffset = findSignatureFromEnd(archive, 0x06054b50);
        writeUnsignedIntLittleEndian(archive, eocdOffset + 12,
            GameDataImportPolicy.MAX_ZIP_CENTRAL_DIRECTORY_BYTES + 1);
        File destination = temporaryFolder.newFolder("oversized-central");

        try {
            extractSeekableZip(archive, destination);
            fail("Expected central-directory metadata rejection");
        } catch (IOException expected) {
            assertTrue(expected.getMessage().contains("central-directory metadata"));
        }
    }

    @Test
    public void rejectsCorruptStoredZipAndDeletesPartialFile() throws Exception {
        File destination = temporaryFolder.newFolder("corrupt-stored");

        try {
            extractSeekableZip(createCorruptStoredZip(
                "game/payload.dat", "uniquely-corruptible-payload"), destination);
            fail("Expected CRC rejection");
        } catch (IOException expected) {
            assertTrue(expected.getMessage().contains("CRC"));
        }

        assertFalse(new File(destination, "game/payload.dat").exists());
    }

    @Test
    public void verifiesCrcForSkippedStoredZipEntries() throws Exception {
        File destination = temporaryFolder.newFolder("corrupt-skipped");

        try {
            extractSeekableZip(createCorruptStoredZip(
                "Amnesia.bin.x86_64", "corrupt-skipped-executable"), destination);
            fail("Expected skipped-entry CRC rejection");
        } catch (IOException expected) {
            assertTrue(expected.getMessage().contains("CRC"));
        }

        assertFalse(new File(destination, "Amnesia.bin.x86_64").exists());
    }

    @Test
    public void rejectsDuplicateTarPaths() throws Exception {
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        try (TarArchiveOutputStream tar = new TarArchiveOutputStream(bytes)) {
            addTarFile(tar, "same.txt", "one");
            addTarFile(tar, "same.txt", "two");
        }
        File destination = temporaryFolder.newFolder("duplicate");

        assertExtractionRejected(bytes.toByteArray(), "bad.tar", destination,
            "duplicate");
    }

    private static Map<String, String> retailEntries(String prefix) {
        Map<String, String> files = new LinkedHashMap<>();
        files.put(prefix + "resources.cfg",
            "<Resources><Directory Path=\"/maps\" /></Resources>");
        files.put(prefix + "materials.cfg", "<Materials />");
        files.put(prefix + "config/main_init.cfg",
            "<Main><ConfigFiles Resources=\"resources.cfg\" />"
                + "<Directories MainSaveFolder=\"Main\" /></Main>");
        files.put(prefix + "config/game.cfg", "<Game />");
        files.put(prefix + "config/menu.cfg", "<Menu />");
        files.put(prefix + "config/pre_menu.cfg", "<PreMenu />");
        files.put(prefix + "config/base_english.lang", "<LANGUAGE />");
        files.put(prefix + "config/lang_main/english.lang", "<LANGUAGE />");
        files.put(prefix + "maps/main/ch01/00_rainy_hall.map", "map data");
        files.put(prefix + "maps/main/ch01/00_rainy_hall.hps", "void OnStart() {}");
        files.put(prefix + "fonts/eng/menu.fnt", "font data");
        files.put(prefix + "gui/default/gui_def_checkbox_checked.tga", "image data");
        files.put(prefix + "graphics/main_menu/menu_gamma.tga", "image data");
        files.put(prefix + "core/shaders/deferred_base_frag.glsl", "void main() {}");
        files.put(prefix + "sounds/EnemySounds.dat", "sound data");
        files.put(prefix + "music/00_event_gallery.ogg", "music data");
        files.put(prefix + "entities/bottle/amnesia/amnesia_bottle.ent",
            "entity data");
        files.put(prefix + "models/hand_objects/lantern/lantern.ho", "model data");
        files.put(prefix + "static_objects/castlebase/castlebase_ceiling.mat",
            "material data");
        files.put(prefix + "textures/decals/blood_alchemy_circles.mat",
            "material data");
        return files;
    }

    private static byte[] createZip(Map<String, String> files)
        throws IOException {
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        try (ZipOutputStream zip = new ZipOutputStream(bytes)) {
            for (Map.Entry<String, String> file : files.entrySet()) {
                zip.putNextEntry(new ZipEntry(file.getKey()));
                zip.write(file.getValue().getBytes(StandardCharsets.UTF_8));
                zip.closeEntry();
            }
        }
        return bytes.toByteArray();
    }

    private static byte[] createZip64(Map<String, String> files)
        throws IOException {
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        try (ZipArchiveOutputStream zip = new ZipArchiveOutputStream(bytes)) {
            zip.setUseZip64(Zip64Mode.Always);
            for (Map.Entry<String, String> file : files.entrySet()) {
                byte[] contents = file.getValue().getBytes(StandardCharsets.UTF_8);
                ZipArchiveEntry entry = new ZipArchiveEntry(file.getKey());
                entry.setSize(contents.length);
                zip.putArchiveEntry(entry);
                zip.write(contents);
                zip.closeArchiveEntry();
            }
        }
        return bytes.toByteArray();
    }

    private static LocalExtraZip createZipWithLargeLocalOnlyExtra() {
        byte[] name = "local-extra.txt".getBytes(StandardCharsets.UTF_8);
        byte[] contents = new byte[80 * 1024];
        contents[0] = 's';
        int extraLength = 60_000;
        int localHeaderLength = 30 + name.length + extraLength;
        int centralOffset = localHeaderLength + contents.length;
        int centralLength = 46 + name.length;
        ByteBuffer archive = ByteBuffer.allocate(centralOffset + centralLength + 22)
            .order(ByteOrder.LITTLE_ENDIAN);
        CRC32 crc = new CRC32();
        crc.update(contents);

        archive.putInt(0x04034b50);
        archive.putShort((short) 20);
        archive.putShort((short) 0);
        archive.putShort((short) ZipEntry.STORED);
        archive.putShort((short) 0);
        archive.putShort((short) 0);
        archive.putInt((int) crc.getValue());
        archive.putInt(contents.length);
        archive.putInt(contents.length);
        archive.putShort((short) name.length);
        archive.putShort((short) extraLength);
        archive.put(name);
        int extraStart = archive.position();
        archive.putShort((short) 0xcafe);
        archive.putShort((short) (extraLength - 4));
        archive.position(extraStart + extraLength);
        int extraEnd = archive.position();
        archive.put(contents);

        archive.putInt(0x02014b50);
        archive.putShort((short) 20);
        archive.putShort((short) 20);
        archive.putShort((short) 0);
        archive.putShort((short) ZipEntry.STORED);
        archive.putShort((short) 0);
        archive.putShort((short) 0);
        archive.putInt((int) crc.getValue());
        archive.putInt(contents.length);
        archive.putInt(contents.length);
        archive.putShort((short) name.length);
        archive.putShort((short) 0);
        archive.putShort((short) 0);
        archive.putShort((short) 0);
        archive.putShort((short) 0);
        archive.putInt(0);
        archive.putInt(0);
        archive.put(name);

        archive.putInt(0x06054b50);
        archive.putShort((short) 0);
        archive.putShort((short) 0);
        archive.putShort((short) 1);
        archive.putShort((short) 1);
        archive.putInt(centralLength);
        archive.putInt(centralOffset);
        archive.putShort((short) 0);
        return new LocalExtraZip(archive.array(), extraStart, extraEnd);
    }

    private static byte[] createCorruptStoredZip(String name, String text)
        throws IOException {
        byte[] contents = text.getBytes(StandardCharsets.UTF_8);
        CRC32 crc = new CRC32();
        crc.update(contents);

        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        try (ZipOutputStream zip = new ZipOutputStream(bytes)) {
            ZipEntry entry = new ZipEntry(name);
            entry.setMethod(ZipEntry.STORED);
            entry.setSize(contents.length);
            entry.setCompressedSize(contents.length);
            entry.setCrc(crc.getValue());
            zip.putNextEntry(entry);
            zip.write(contents);
            zip.closeEntry();
        }

        byte[] archive = bytes.toByteArray();
        int payloadOffset = indexOf(archive, contents);
        if (payloadOffset < 0) {
            throw new IOException("Could not locate the STORED ZIP test payload.");
        }
        archive[payloadOffset] ^= 0x01;
        return archive;
    }

    private static int indexOf(byte[] haystack, byte[] needle) {
        for (int offset = 0; offset <= haystack.length - needle.length; offset++) {
            int index = 0;
            while (index < needle.length
                && haystack[offset + index] == needle[index]) {
                index++;
            }
            if (index == needle.length) {
                return offset;
            }
        }
        return -1;
    }

    private static int findSignatureFromEnd(byte[] archive, int signature)
        throws IOException {
        for (int offset = archive.length - 4; offset >= 0; offset--) {
            if ((archive[offset] & 0xff) == (signature & 0xff)
                && (archive[offset + 1] & 0xff) == ((signature >>> 8) & 0xff)
                && (archive[offset + 2] & 0xff) == ((signature >>> 16) & 0xff)
                && (archive[offset + 3] & 0xff) == ((signature >>> 24) & 0xff)) {
                return offset;
            }
        }
        throw new IOException("Could not locate ZIP test signature.");
    }

    private static void writeUnsignedShortLittleEndian(byte[] bytes,
        int offset, int value) {
        bytes[offset] = (byte) value;
        bytes[offset + 1] = (byte) (value >>> 8);
    }

    private static void writeUnsignedIntLittleEndian(byte[] bytes,
        int offset, long value) {
        bytes[offset] = (byte) value;
        bytes[offset + 1] = (byte) (value >>> 8);
        bytes[offset + 2] = (byte) (value >>> 16);
        bytes[offset + 3] = (byte) (value >>> 24);
    }

    private static byte[] createOversizedZip64EndRecord() {
        long excessiveEntryCount = GameDataImportPolicy.MAX_ARCHIVE_ENTRIES + 1L;
        ByteBuffer archive = ByteBuffer.allocate(102).order(ByteOrder.LITTLE_ENDIAN);
        archive.putInt(0x04034b50); // A local-header signature for format detection.

        long zip64EndOffset = archive.position();
        archive.putInt(0x06064b50);
        archive.putLong(44);
        archive.putShort((short) 45);
        archive.putShort((short) 45);
        archive.putInt(0);
        archive.putInt(0);
        archive.putLong(excessiveEntryCount);
        archive.putLong(excessiveEntryCount);
        archive.putLong(0);
        archive.putLong(0);

        archive.putInt(0x07064b50);
        archive.putInt(0);
        archive.putLong(zip64EndOffset);
        archive.putInt(1);

        archive.putInt(0x06054b50);
        archive.putShort((short) 0);
        archive.putShort((short) 0);
        archive.putShort((short) 0xffff);
        archive.putShort((short) 0xffff);
        archive.putInt(0xffffffff);
        archive.putInt(0xffffffff);
        archive.putShort((short) 0);
        return archive.array();
    }

    private GameDataArchiveExtractor.Result extractSeekableZip(byte[] archive,
        File destination) throws Exception {
        File archiveFile = temporaryFolder.newFile("archive-"
            + System.nanoTime() + ".zip");
        Files.write(archiveFile.toPath(), archive);
        try (FileChannel channel = FileChannel.open(archiveFile.toPath(),
            StandardOpenOption.READ)) {
            return GameDataArchiveExtractor.extract(channel, "amnesia.zip",
                destination, null);
        }
    }

    private static byte[] createTar(Map<String, String> files, boolean gzip)
        throws IOException {
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        if (gzip) {
            try (GzipCompressorOutputStream compressed =
                     new GzipCompressorOutputStream(bytes);
                 TarArchiveOutputStream tar = new TarArchiveOutputStream(compressed)) {
                addTarFiles(tar, files);
            }
        } else {
            try (TarArchiveOutputStream tar = new TarArchiveOutputStream(bytes)) {
                addTarFiles(tar, files);
            }
        }
        return bytes.toByteArray();
    }

    private static byte[] createGzipWithTarHeader(int type, long size)
        throws IOException {
        return gzipTarBytes(createTarHeader(type, size));
    }

    private static byte[] createGzipWithTarExtension(int type,
        byte[] payload) throws IOException {
        ByteArrayOutputStream tar = new ByteArrayOutputStream();
        tar.write(createTarHeader(type, payload.length));
        tar.write(payload);
        int padding = (512 - payload.length % 512) % 512;
        tar.write(new byte[padding]);
        return gzipTarBytes(tar.toByteArray());
    }

    private static byte[] createGzipWithTarExtensionAndRegular(int type,
        byte[] extensionPayload, String rawName, byte[] contents)
        throws IOException {
        ByteArrayOutputStream tar = new ByteArrayOutputStream();
        tar.write(createTarHeader(type, extensionPayload.length));
        tar.write(extensionPayload);
        tar.write(new byte[(512 - extensionPayload.length % 512) % 512]);
        tar.write(createTarHeader('0', contents.length, rawName));
        tar.write(contents);
        tar.write(new byte[(512 - contents.length % 512) % 512]);
        tar.write(new byte[1024]);
        return gzipTarBytes(tar.toByteArray());
    }

    private static byte[] createGzipWithRepeatedTarExtensions(int type,
        byte[] payload, int count) throws IOException {
        ByteArrayOutputStream tar = new ByteArrayOutputStream();
        byte[] header = createTarHeader(type, payload.length);
        int padding = (512 - payload.length % 512) % 512;
        byte[] paddingBytes = new byte[padding];
        for (int index = 0; index < count; index++) {
            tar.write(header);
            tar.write(payload);
            tar.write(paddingBytes);
        }
        return gzipTarBytes(tar.toByteArray());
    }

    private static byte[] createPaxRecord(String key, String value) {
        String body = key + "=" + value + "\n";
        int length = body.getBytes(StandardCharsets.UTF_8).length + 2;
        while (true) {
            String record = length + " " + body;
            byte[] bytes = record.getBytes(StandardCharsets.UTF_8);
            if (bytes.length == length) {
                return bytes;
            }
            length = bytes.length;
        }
    }

    private static byte[] createTarHeader(int type, long size) {
        return createTarHeader(type, size, "././@LongLink");
    }

    private static byte[] createTarHeader(int type, long size, String entryName) {
        byte[] header = new byte[512];
        byte[] name = entryName.getBytes(StandardCharsets.US_ASCII);
        if (name.length > 100) {
            throw new IllegalArgumentException("Test TAR name is too long.");
        }
        System.arraycopy(name, 0, header, 0, name.length);
        writeTarOctal(header, 100, 8, 0644);
        writeTarOctal(header, 108, 8, 0);
        writeTarOctal(header, 116, 8, 0);
        writeTarOctal(header, 124, 12, size);
        writeTarOctal(header, 136, 12, 0);
        header[156] = (byte) type;
        byte[] magic = "ustar\0".getBytes(StandardCharsets.US_ASCII);
        System.arraycopy(magic, 0, header, 257, magic.length);
        header[263] = '0';
        header[264] = '0';
        setTarChecksum(header);
        return header;
    }

    private static byte[] createTarWithLeadingNulSize() throws IOException {
        byte[] first = createTarHeader('0', 0, "first.txt");
        first[124] = 0;
        byte[] misleadingSize = "00000001000".getBytes(StandardCharsets.US_ASCII);
        System.arraycopy(misleadingSize, 0, first, 125,
            misleadingSize.length);
        setTarChecksum(first);
        byte[] second = createTarHeader('5', 0, "second/");

        ByteArrayOutputStream tar = new ByteArrayOutputStream();
        tar.write(first);
        tar.write(second);
        tar.write(new byte[1024]);
        return tar.toByteArray();
    }

    private static void setTarChecksum(byte[] header) {
        for (int index = 148; index < 156; index++) {
            header[index] = ' ';
        }
        long checksum = 0;
        for (byte value : header) {
            checksum += value & 0xff;
        }
        writeTarOctal(header, 148, 7, checksum);
        header[155] = ' ';
    }

    private static byte[] gzipTarBytes(byte[] tarBytes) throws IOException {
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        try (GzipCompressorOutputStream gzip =
                 new GzipCompressorOutputStream(bytes)) {
            gzip.write(tarBytes);
        }
        return bytes.toByteArray();
    }

    private static void writeTarOctal(byte[] header, int offset, int length,
        long value) {
        String octal = Long.toOctalString(value);
        int digitEnd = offset + length - 1;
        int digitStart = digitEnd - octal.length();
        for (int index = offset; index < digitStart; index++) {
            header[index] = '0';
        }
        byte[] digits = octal.getBytes(StandardCharsets.US_ASCII);
        System.arraycopy(digits, 0, header, digitStart, digits.length);
        header[digitEnd] = 0;
    }

    private static void addTarFiles(TarArchiveOutputStream tar,
        Map<String, String> files) throws IOException {
        for (Map.Entry<String, String> file : files.entrySet()) {
            addTarFile(tar, file.getKey(), file.getValue());
        }
    }

    private static void addTarFile(TarArchiveOutputStream tar, String name,
        String text) throws IOException {
        byte[] contents = text.getBytes(StandardCharsets.UTF_8);
        TarArchiveEntry entry = new TarArchiveEntry(name);
        entry.setSize(contents.length);
        tar.putArchiveEntry(entry);
        tar.write(contents);
        tar.closeArchiveEntry();
    }

    private static void assertExtractionRejected(byte[] archive,
        String displayName, File destination, String messageFragment)
        throws Exception {
        try {
            GameDataArchiveExtractor.extract(new ByteArrayInputStream(archive),
                displayName, destination, null);
            fail("Expected archive rejection");
        } catch (IOException expected) {
            assertTrue(expected.getMessage().toLowerCase().contains(
                messageFragment.toLowerCase()));
        }
    }

    private static final class LocalExtraZip {
        final byte[] bytes;
        final long extraStart;
        final long extraEnd;

        LocalExtraZip(byte[] bytes, long extraStart, long extraEnd) {
            this.bytes = bytes;
            this.extraStart = extraStart;
            this.extraEnd = extraEnd;
        }
    }

    private static final class ExtraReadRejectingChannel
        implements SeekableByteChannel {
        private final SeekableByteChannel delegate;
        private final long rejectedStart;
        private final long rejectedEnd;

        ExtraReadRejectingChannel(SeekableByteChannel delegate,
            long rejectedStart, long rejectedEnd) {
            this.delegate = delegate;
            this.rejectedStart = rejectedStart;
            this.rejectedEnd = rejectedEnd;
        }

        @Override
        public int read(ByteBuffer destination) throws IOException {
            long position = delegate.position();
            if (position >= rejectedStart && position < rejectedEnd) {
                throw new IOException("ZIP local extra data was read eagerly.");
            }
            if (position < rejectedStart
                && destination.remaining() > rejectedStart - position) {
                int originalLimit = destination.limit();
                int allowed = (int) (rejectedStart - position);
                destination.limit(destination.position() + allowed);
                try {
                    return delegate.read(destination);
                } finally {
                    destination.limit(originalLimit);
                }
            }
            return delegate.read(destination);
        }

        @Override
        public int write(ByteBuffer source) {
            throw new UnsupportedOperationException();
        }

        @Override
        public long position() throws IOException {
            return delegate.position();
        }

        @Override
        public SeekableByteChannel position(long newPosition)
            throws IOException {
            delegate.position(newPosition);
            return this;
        }

        @Override
        public long size() throws IOException {
            return delegate.size();
        }

        @Override
        public SeekableByteChannel truncate(long size) {
            throw new UnsupportedOperationException();
        }

        @Override
        public boolean isOpen() {
            return delegate.isOpen();
        }

        @Override
        public void close() throws IOException {
            delegate.close();
        }
    }
}
