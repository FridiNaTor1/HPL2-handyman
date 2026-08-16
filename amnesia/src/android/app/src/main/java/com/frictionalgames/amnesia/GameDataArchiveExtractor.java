package com.frictionalgames.amnesia;

import org.apache.commons.compress.archivers.ArchiveEntry;
import org.apache.commons.compress.archivers.ArchiveInputStream;
import org.apache.commons.compress.archivers.tar.TarArchiveEntry;
import org.apache.commons.compress.archivers.tar.TarArchiveInputStream;
import org.apache.commons.compress.archivers.tar.TarUtils;
import org.apache.commons.compress.archivers.zip.UnixStat;
import org.apache.commons.compress.archivers.zip.ZipArchiveEntry;
import org.apache.commons.compress.archivers.zip.ZipArchiveInputStream;
import org.apache.commons.compress.archivers.zip.ZipFile;
import org.apache.commons.compress.compressors.gzip.GzipCompressorInputStream;

import java.io.BufferedInputStream;
import java.io.BufferedOutputStream;
import java.io.EOFException;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.InterruptedIOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.channels.Channels;
import java.nio.channels.SeekableByteChannel;
import java.nio.file.LinkOption;
import java.nio.file.StandardOpenOption;
import java.util.Enumeration;
import java.util.HashSet;
import java.util.Locale;
import java.util.Set;
import java.util.zip.CRC32;

/** Streaming ZIP/TAR extractor restricted to regular files under one root. */
final class GameDataArchiveExtractor {
    private static final int BUFFER_SIZE = 128 * 1024;
    private static final int SIGNATURE_SIZE = 512;
    private static final long FREE_SPACE_CHECK_INTERVAL = 32L * 1024L * 1024L;

    interface ProgressListener {
        void onProgress(long fileCount, long byteCount, String currentName);
    }

    static final class Result {
        final long fileCount;
        final long byteCount;

        Result(long fileCount, long byteCount) {
            this.fileCount = fileCount;
            this.byteCount = byteCount;
        }
    }

    private GameDataArchiveExtractor() {
    }

    static Result extract(SeekableByteChannel source, String displayName,
        File destinationRoot, ProgressListener progressListener) throws IOException {
        if (source == null) {
            throw new IOException("The selected archive could not be opened.");
        }
        if (!destinationRoot.isDirectory()) {
            throw new IOException("The private staging directory is unavailable.");
        }
        checkInitialFreeSpace(destinationRoot);

        try {
            source.position(0);
        } catch (IOException exception) {
            throw new IOException("The selected archive must be stored locally on this device.",
                exception);
        }
        long archiveSize = source.size();
        if (archiveSize <= 0
            || archiveSize > GameDataImportPolicy.MAX_ARCHIVE_FILE_BYTES) {
            throw new IOException("The selected archive has an invalid or unsafe size.");
        }
        ByteBuffer signature = ByteBuffer.allocate(4);
        while (signature.hasRemaining() && source.read(signature) != -1) {
            // Keep reading until the signature buffer is full or input ends.
        }
        try {
            source.position(0);
        } catch (IOException exception) {
            throw new IOException("The selected archive must support local random access.",
                exception);
        }
        if (isZipSignature(signature.array(), signature.position())) {
            verifyZipEntryCount(source, archiveSize);
            source.position(0);
            return extractSeekableZip(source, destinationRoot, progressListener);
        }
        return extract(Channels.newInputStream(source), displayName,
            destinationRoot, progressListener);
    }

    static Result extract(InputStream source, String displayName,
        File destinationRoot, ProgressListener progressListener) throws IOException {
        if (source == null) {
            throw new IOException("The selected archive could not be opened.");
        }
        if (!destinationRoot.isDirectory()) {
            throw new IOException("The private staging directory is unavailable.");
        }
        checkInitialFreeSpace(destinationRoot);

        ExtractionState state = new ExtractionState(destinationRoot,
            progressListener);
        try (ArchiveInputStream<?> archive = openArchive(source, displayName)) {
            ArchiveEntry entry;
            while ((entry = archive.getNextEntry()) != null) {
                checkInterrupted();
                state.entryCount++;
                GameDataImportPolicy.checkArchiveEntryBudget(state.entryCount,
                    state.expandedBytes, entry.getSize());
                if (!archive.canReadEntryData(entry)) {
                    throw new IOException("The archive uses an unsupported entry format.");
                }
                extractEntry(entry, archive, state);
            }
        } catch (InterruptedIOException exception) {
            throw exception;
        } catch (IOException exception) {
            throw exception;
        } catch (RuntimeException exception) {
            throw new IOException("The selected archive is damaged or unsupported.",
                exception);
        }
        return new Result(state.fileCount, state.writtenBytes);
    }

    private static Result extractSeekableZip(SeekableByteChannel source,
        File destinationRoot, ProgressListener progressListener) throws IOException {
        ExtractionState state = new ExtractionState(destinationRoot,
            progressListener);
        try (ZipFile zip = ZipFile.builder()
                 .setSeekableByteChannel(source)
                 .setIgnoreLocalFileHeader(true)
                 .get()) {
            preflightSeekableZip(zip, destinationRoot);
            Enumeration<ZipArchiveEntry> entries = zip.getEntries();
            while (entries.hasMoreElements()) {
                checkInterrupted();
                ZipArchiveEntry entry = entries.nextElement();
                state.entryCount++;
                GameDataImportPolicy.checkArchiveEntryBudget(state.entryCount,
                    state.expandedBytes, entry.getSize());
                if (!zip.canReadEntryData(entry)) {
                    throw new IOException("The ZIP archive uses an unsupported entry format.");
                }
                if (entry.isDirectory()) {
                    extractEntry(entry, null, state);
                } else {
                    try (InputStream entryInput = zip.getInputStream(entry)) {
                        extractEntry(entry, entryInput, state);
                    }
                }
            }
        } catch (InterruptedIOException exception) {
            throw exception;
        } catch (IOException exception) {
            throw exception;
        } catch (RuntimeException exception) {
            throw new IOException("The selected ZIP archive is damaged or unsupported.",
                exception);
        }
        return new Result(state.fileCount, state.writtenBytes);
    }

    /** Rejects oversized central directories before ZipFile allocates entries. */
    private static void verifyZipEntryCount(SeekableByteChannel source,
        long archiveSize) throws IOException {
        final int maximumEocdSize = 22 + 0xffff;
        int tailSize = (int) Math.min(archiveSize, maximumEocdSize);
        long tailOffset = archiveSize - tailSize;
        ByteBuffer tail = ByteBuffer.allocate(tailSize)
            .order(ByteOrder.LITTLE_ENDIAN);
        source.position(tailOffset);
        readFully(source, tail);
        byte[] bytes = tail.array();

        int eocdOffset = -1;
        for (int offset = tailSize - 22; offset >= 0; offset--) {
            if ((bytes[offset] & 0xff) == 0x50
                && (bytes[offset + 1] & 0xff) == 0x4b
                && (bytes[offset + 2] & 0xff) == 0x05
                && (bytes[offset + 3] & 0xff) == 0x06) {
                int commentLength = unsignedShort(bytes, offset + 20);
                if (offset + 22 + commentLength == tailSize) {
                    eocdOffset = offset;
                    break;
                }
            }
        }
        if (eocdOffset < 0) {
            throw new IOException("The ZIP archive is missing its end record.");
        }

        int diskNumber = unsignedShort(bytes, eocdOffset + 4);
        int centralDirectoryDisk = unsignedShort(bytes, eocdOffset + 6);
        int entriesOnDisk = unsignedShort(bytes, eocdOffset + 8);
        int totalEntries = unsignedShort(bytes, eocdOffset + 10);
        long centralDirectorySize = unsignedInt(bytes, eocdOffset + 12);
        long centralDirectoryOffset = unsignedInt(bytes, eocdOffset + 16);
        if (diskNumber != 0 || centralDirectoryDisk != 0) {
            throw new IOException("Multi-part ZIP archives are not supported.");
        }

        long eocdAbsoluteOffset = tailOffset + eocdOffset;
        boolean requiresZip64 = entriesOnDisk == 0xffff
            || totalEntries == 0xffff
            || centralDirectorySize == 0xffffffffL
            || centralDirectoryOffset == 0xffffffffL;
        long entryCount = totalEntries;
        long centralMetadataOffset = eocdAbsoluteOffset;
        boolean hasZip64Locator = false;
        if (eocdAbsoluteOffset >= 20) {
            ByteBuffer locator = readAt(source, eocdAbsoluteOffset - 20, 20);
            if (locator.getInt() == 0x07064b50) {
                hasZip64Locator = true;
                long zip64Disk = Integer.toUnsignedLong(locator.getInt());
                long zip64Offset = locator.getLong();
                long diskCount = Integer.toUnsignedLong(locator.getInt());
                long locatorOffset = eocdAbsoluteOffset - 20;
                if (zip64Disk != 0 || diskCount != 1 || zip64Offset < 0
                    || zip64Offset > locatorOffset
                    || locatorOffset - zip64Offset < 56) {
                    throw new IOException("The ZIP64 archive has an invalid locator.");
                }

                ByteBuffer zip64 = readAt(source, zip64Offset, 56);
                if (zip64.getInt() != 0x06064b50) {
                    throw new IOException("The ZIP64 archive is missing its end record.");
                }
                long recordSize = zip64.getLong();
                zip64.position(16);
                long recordDisk = Integer.toUnsignedLong(zip64.getInt());
                long recordCentralDisk = Integer.toUnsignedLong(zip64.getInt());
                long recordEntriesOnDisk = zip64.getLong();
                long recordTotalEntries = zip64.getLong();
                long recordCentralSize = zip64.getLong();
                long recordCentralOffset = zip64.getLong();
                if (recordSize < 44
                    || recordSize != locatorOffset - zip64Offset - 12
                    || recordDisk != 0 || recordCentralDisk != 0
                    || recordEntriesOnDisk < 0 || recordTotalEntries < 0
                    || recordCentralSize < 0 || recordCentralOffset < 0
                    || recordEntriesOnDisk != recordTotalEntries
                    || (entriesOnDisk != 0xffff
                        && entriesOnDisk != recordEntriesOnDisk)
                    || (totalEntries != 0xffff
                        && totalEntries != recordTotalEntries)
                    || (centralDirectorySize != 0xffffffffL
                        && centralDirectorySize != recordCentralSize)
                    || (centralDirectoryOffset != 0xffffffffL
                        && centralDirectoryOffset != recordCentralOffset)) {
                    throw new IOException("The ZIP64 archive has an invalid end record.");
                }
                entryCount = recordTotalEntries;
                centralDirectorySize = recordCentralSize;
                centralDirectoryOffset = recordCentralOffset;
                centralMetadataOffset = zip64Offset;
            }
        }

        if (requiresZip64 && !hasZip64Locator) {
            throw new IOException("The ZIP64 archive is missing its locator.");
        }
        if (!hasZip64Locator && entriesOnDisk != totalEntries) {
            throw new IOException("Multi-part ZIP archives are not supported.");
        }
        if (entryCount > GameDataImportPolicy.MAX_ARCHIVE_ENTRIES) {
            throw new IOException("The archive contains too many files.");
        }
        if (centralDirectorySize
            > GameDataImportPolicy.MAX_ZIP_CENTRAL_DIRECTORY_BYTES) {
            throw new IOException("The ZIP archive contains too much central-directory metadata.");
        }
        if (centralDirectoryOffset > centralMetadataOffset
            || centralDirectorySize
                != centralMetadataOffset - centralDirectoryOffset
            || centralMetadataOffset > archiveSize) {
            throw new IOException("The ZIP archive has invalid central-directory bounds.");
        }

        long actualEntryCount = scanZipCentralDirectory(source,
            centralDirectoryOffset, centralDirectorySize);
        if (actualEntryCount != entryCount) {
            throw new IOException("The ZIP central-directory entry count does not match its end record.");
        }
    }

    private static long scanZipCentralDirectory(SeekableByteChannel source,
        long centralDirectoryOffset, long centralDirectorySize)
        throws IOException {
        final int centralHeaderSize = 46;
        final int centralHeaderSignature = 0x02014b50;
        long cursor = centralDirectoryOffset;
        long remaining = centralDirectorySize;
        long entryCount = 0;
        long rawNameBytes = 0;
        ByteBuffer header = ByteBuffer.allocate(centralHeaderSize)
            .order(ByteOrder.LITTLE_ENDIAN);

        while (remaining > 0) {
            checkInterrupted();
            if (remaining < centralHeaderSize) {
                throw new IOException("The ZIP central directory has trailing or truncated data.");
            }
            header.clear();
            source.position(cursor);
            readFully(source, header);
            header.flip();
            if (header.getInt() != centralHeaderSignature) {
                throw new IOException("The ZIP central directory contains a non-file record.");
            }

            int nameLength = Short.toUnsignedInt(header.getShort(28));
            int extraLength = Short.toUnsignedInt(header.getShort(30));
            int commentLength = Short.toUnsignedInt(header.getShort(32));
            rawNameBytes = GameDataImportPolicy.addZipCentralNameBytes(
                rawNameBytes, nameLength);
            long recordLength = centralHeaderSize + (long) nameLength
                + extraLength + commentLength;
            if (recordLength > remaining) {
                throw new IOException("The ZIP central directory has an invalid record length.");
            }

            cursor += recordLength;
            remaining -= recordLength;
            entryCount++;
            if (entryCount > GameDataImportPolicy.MAX_ARCHIVE_ENTRIES) {
                throw new IOException("The archive contains too many files.");
            }
        }
        return entryCount;
    }

    private static ByteBuffer readAt(SeekableByteChannel source, long offset,
        int byteCount) throws IOException {
        ByteBuffer buffer = ByteBuffer.allocate(byteCount)
            .order(ByteOrder.LITTLE_ENDIAN);
        source.position(offset);
        readFully(source, buffer);
        buffer.flip();
        return buffer;
    }

    private static void readFully(SeekableByteChannel source, ByteBuffer buffer)
        throws IOException {
        while (buffer.hasRemaining()) {
            if (source.read(buffer) < 0) {
                throw new IOException("The archive ended unexpectedly.");
            }
        }
    }

    private static int unsignedShort(byte[] bytes, int offset) {
        return (bytes[offset] & 0xff) | ((bytes[offset + 1] & 0xff) << 8);
    }

    private static long unsignedInt(byte[] bytes, int offset) {
        return (bytes[offset] & 0xffL)
            | ((bytes[offset + 1] & 0xffL) << 8)
            | ((bytes[offset + 2] & 0xffL) << 16)
            | ((bytes[offset + 3] & 0xffL) << 24);
    }

    private static void preflightSeekableZip(ZipFile zip, File destinationRoot)
        throws IOException {
        int entryCount = 0;
        long expandedBytes = 0;
        long requiredStorageBytes = 0;
        long normalizedPathBytes = 0;
        Set<String> entryNames = new HashSet<>();
        Enumeration<ZipArchiveEntry> entries = zip.getEntries();
        while (entries.hasMoreElements()) {
            checkInterrupted();
            ZipArchiveEntry entry = entries.nextElement();
            entryCount++;
            long declaredSize = entry.getSize();
            if (declaredSize < 0) {
                throw new IOException("The ZIP archive contains an entry with an unknown size.");
            }
            GameDataImportPolicy.checkArchiveEntryBudget(entryCount,
                expandedBytes, declaredSize);
            expandedBytes += declaredSize;
            if (!zip.canReadEntryData(entry)) {
                throw new IOException("The ZIP archive uses an unsupported entry format.");
            }
            rejectLinksAndSpecialFiles(entry);

            String normalizedName = GameDataImportPolicy.normalizeArchivePath(
                entry.getName());
            if (normalizedName.isEmpty()) {
                if (!entry.isDirectory()) {
                    throw new IOException("The ZIP archive contains an invalid root entry.");
                }
                continue;
            }
            normalizedPathBytes = GameDataImportPolicy.addNormalizedPathBytes(
                normalizedPathBytes, normalizedName);
            if (!entryNames.add(normalizedName)) {
                throw new IOException("The ZIP archive contains duplicate paths: "
                    + normalizedName);
            }
            if (!entry.isDirectory() && entry.getCrc() < 0) {
                throw new IOException("The ZIP archive contains an entry with an unknown CRC.");
            }
            if (!entry.isDirectory()
                && !GameDataImportPolicy.shouldSkipFile(normalizedName)) {
                if (requiredStorageBytes > Long.MAX_VALUE - declaredSize) {
                    throw new IOException("The ZIP archive has an invalid expanded size.");
                }
                requiredStorageBytes += declaredSize;
            }
        }

        long available = destinationRoot.getUsableSpace();
        if (available > 0
            && (available < GameDataImportPolicy.MIN_FREE_SPACE_BYTES
                || requiredStorageBytes
                    > available - GameDataImportPolicy.MIN_FREE_SPACE_BYTES)) {
            throw new IOException("There is not enough private storage to unpack this ZIP archive.");
        }
    }

    private static void extractEntry(ArchiveEntry entry, InputStream input,
        ExtractionState state) throws IOException {
        rejectLinksAndSpecialFiles(entry);
        String normalizedName = GameDataImportPolicy.normalizeArchivePath(
            entry.getName());
        if (normalizedName.isEmpty()) {
            if (!entry.isDirectory()) {
                throw new IOException("The archive contains an invalid root entry.");
            }
            return;
        }
        state.registerEntryName(normalizedName);

        File destination = GameDataImportPolicy.resolveArchiveTarget(
            state.destinationRoot, normalizedName);
        if (entry.isDirectory()) {
            createDirectory(destination);
            return;
        }

        createParentDirectories(state.destinationRoot, destination.getParentFile());
        boolean skipped = GameDataImportPolicy.shouldSkipFile(normalizedName);
        copyEntry(input, skipped ? null : destination, normalizedName, state,
            entry);
        if (!skipped) {
            state.fileCount++;
            state.postProgress(normalizedName, true);
        }
    }

    private static ArchiveInputStream<?> openArchive(InputStream source,
        String displayName) throws IOException {
        BufferedInputStream buffered = new BufferedInputStream(source, BUFFER_SIZE);
        buffered.mark(SIGNATURE_SIZE);
        byte[] signature = new byte[SIGNATURE_SIZE];
        int signatureLength = 0;
        while (signatureLength < signature.length) {
            int count = buffered.read(signature, signatureLength,
                signature.length - signatureLength);
            if (count == -1) {
                break;
            }
            signatureLength += count;
        }
        buffered.reset();

        if (isZipSignature(signature, signatureLength)) {
            return new ZipArchiveInputStream(buffered);
        }
        if (isGzipSignature(signature, signatureLength)) {
            return new TarArchiveInputStream(new BoundedTarInputStream(
                new GzipCompressorInputStream(buffered)));
        }
        if (isTarSignature(signature, signatureLength)
            || hasTarExtension(displayName)) {
            return new TarArchiveInputStream(new BoundedTarInputStream(buffered));
        }
        throw new IOException("Choose a ZIP, TAR, TAR.GZ, or TGZ archive.");
    }

    private static boolean isZipSignature(byte[] signature, int length) {
        if (length < 4 || signature[0] != 'P' || signature[1] != 'K') {
            return false;
        }
        int third = signature[2] & 0xff;
        int fourth = signature[3] & 0xff;
        return (third == 3 && fourth == 4)
            || (third == 5 && fourth == 6)
            || (third == 7 && fourth == 8);
    }

    private static boolean isGzipSignature(byte[] signature, int length) {
        return length >= 2 && (signature[0] & 0xff) == 0x1f
            && (signature[1] & 0xff) == 0x8b;
    }

    private static boolean isTarSignature(byte[] signature, int length) {
        return length >= 262
            && signature[257] == 'u'
            && signature[258] == 's'
            && signature[259] == 't'
            && signature[260] == 'a'
            && signature[261] == 'r';
    }

    private static boolean hasTarExtension(String displayName) {
        return displayName != null
            && displayName.toLowerCase(Locale.ROOT).endsWith(".tar");
    }

    static void rejectLinksAndSpecialFiles(ArchiveEntry entry)
        throws IOException {
        if (entry instanceof TarArchiveEntry) {
            TarArchiveEntry tarEntry = (TarArchiveEntry) entry;
            if (tarEntry.isSymbolicLink() || tarEntry.isLink()) {
                throw new IOException("The archive contains a link, which is not allowed.");
            }
            if (!tarEntry.isDirectory() && !tarEntry.isFile()) {
                throw new IOException("The archive contains a special file, which is not allowed.");
            }
        } else if (entry instanceof ZipArchiveEntry) {
            ZipArchiveEntry zipEntry = (ZipArchiveEntry) entry;
            if (zipEntry.isUnixSymlink()) {
                throw new IOException("The archive contains a link, which is not allowed.");
            }
            int fileType = zipEntry.getUnixMode() & UnixStat.FILE_TYPE_FLAG;
            if (fileType != 0 && fileType != UnixStat.FILE_FLAG
                && fileType != UnixStat.DIR_FLAG) {
                throw new IOException("The archive contains a special file, which is not allowed.");
            }
        }
    }

    private static void copyEntry(InputStream archive,
        File destination, String normalizedName, ExtractionState state,
        ArchiveEntry entry)
        throws IOException {
        if (destination == null) {
            EntryCopyResult result = copyEntryBytes(archive, null,
                normalizedName, state);
            verifyZipEntry(entry, normalizedName, result);
            return;
        }
        try (BufferedOutputStream output = new BufferedOutputStream(
            java.nio.file.Files.newOutputStream(destination.toPath(),
                StandardOpenOption.CREATE_NEW, StandardOpenOption.WRITE,
                LinkOption.NOFOLLOW_LINKS), BUFFER_SIZE)) {
            EntryCopyResult result = copyEntryBytes(archive, output,
                normalizedName, state);
            verifyZipEntry(entry, normalizedName, result);
        } catch (IOException exception) {
            destination.delete();
            throw exception;
        }
    }

    private static EntryCopyResult copyEntryBytes(InputStream archive,
        BufferedOutputStream output, String normalizedName,
        ExtractionState state) throws IOException {
        long entryBytes = 0;
        CRC32 crc = new CRC32();
        byte[] buffer = new byte[BUFFER_SIZE];
        int count;
        while ((count = archive.read(buffer)) != -1) {
            checkInterrupted();
            if (entryBytes > GameDataImportPolicy.MAX_SINGLE_FILE_BYTES - count) {
                throw new IOException("The archive contains a file that is too large.");
            }
            if (state.expandedBytes
                > GameDataImportPolicy.MAX_EXPANDED_BYTES - count) {
                throw new IOException("The archive expands beyond the safe size limit.");
            }
            entryBytes += count;
            state.expandedBytes += count;
            crc.update(buffer, 0, count);
            if (output != null) {
                output.write(buffer, 0, count);
                state.writtenBytes += count;
                state.checkFreeSpace();
                state.postProgress(normalizedName, false);
            }
        }
        return new EntryCopyResult(entryBytes, crc.getValue());
    }

    private static void verifyZipEntry(ArchiveEntry entry,
        String normalizedName, EntryCopyResult result) throws IOException {
        if (!(entry instanceof ZipArchiveEntry)) {
            return;
        }
        ZipArchiveEntry zipEntry = (ZipArchiveEntry) entry;
        if (zipEntry.getSize() < 0 || zipEntry.getCrc() < 0) {
            throw new IOException("The ZIP entry has incomplete integrity metadata: "
                + normalizedName);
        }
        if (result.byteCount != zipEntry.getSize()) {
            throw new IOException("The ZIP entry has an invalid uncompressed size: "
                + normalizedName);
        }
        if (result.crc32 != zipEntry.getCrc()) {
            throw new IOException("The ZIP entry failed its CRC check: "
                + normalizedName);
        }
    }

    private static void createParentDirectories(File root, File directory)
        throws IOException {
        if (directory == null || directory.equals(root)) {
            return;
        }
        createParentDirectories(root, directory.getParentFile());
        createDirectory(directory);
    }

    private static void createDirectory(File directory) throws IOException {
        if (directory.isDirectory()) {
            return;
        }
        if (directory.exists() || !directory.mkdir()) {
            throw new IOException("Could not create " + directory.getName() + ".");
        }
    }

    private static void checkInitialFreeSpace(File destinationRoot)
        throws IOException {
        long available = destinationRoot.getUsableSpace();
        if (available > 0
            && available < GameDataImportPolicy.MIN_FREE_SPACE_BYTES) {
            throw new IOException("At least 128 MiB of free space is required to start import.");
        }
    }

    private static void checkInterrupted() throws InterruptedIOException {
        if (Thread.currentThread().isInterrupted()) {
            throw new InterruptedIOException("Import was interrupted.");
        }
    }

    private static final class ExtractionState {
        final File destinationRoot;
        final ProgressListener progressListener;
        final Set<String> entryNames = new HashSet<>();
        int entryCount;
        long fileCount;
        long expandedBytes;
        long writtenBytes;
        long normalizedPathBytes;
        long lastFreeSpaceCheckBytes;
        long lastProgressNanos;

        ExtractionState(File destinationRoot,
            ProgressListener progressListener) {
            this.destinationRoot = destinationRoot;
            this.progressListener = progressListener;
        }

        void registerEntryName(String normalizedName) throws IOException {
            normalizedPathBytes = GameDataImportPolicy.addNormalizedPathBytes(
                normalizedPathBytes, normalizedName);
            if (!entryNames.add(normalizedName)) {
                throw new IOException("The archive contains duplicate paths: "
                    + normalizedName);
            }
        }

        void checkFreeSpace() throws IOException {
            if (writtenBytes - lastFreeSpaceCheckBytes
                < FREE_SPACE_CHECK_INTERVAL) {
                return;
            }
            lastFreeSpaceCheckBytes = writtenBytes;
            long available = destinationRoot.getUsableSpace();
            if (available > 0
                && available < GameDataImportPolicy.MIN_FREE_SPACE_BYTES) {
                throw new IOException("The device ran out of safe free space while importing.");
            }
        }

        void postProgress(String currentName, boolean force) {
            if (progressListener == null) {
                return;
            }
            long now = System.nanoTime();
            if (!force && now - lastProgressNanos < 200_000_000L) {
                return;
            }
            lastProgressNanos = now;
            progressListener.onProgress(fileCount, writtenBytes, currentName);
        }
    }

    private static final class EntryCopyResult {
        final long byteCount;
        final long crc32;

        EntryCopyResult(long byteCount, long crc32) {
            this.byteCount = byteCount;
            this.crc32 = crc32;
        }
    }

    /** Validates raw TAR headers before Commons can buffer GNU/PAX metadata. */
    private static final class BoundedTarInputStream extends InputStream {
        private static final int TAR_BLOCK_SIZE = 512;
        private static final int TAR_SIZE_OFFSET = 124;
        private static final int TAR_SIZE_LENGTH = 12;
        private static final int TAR_TYPE_OFFSET = 156;

        private final InputStream source;
        private final byte[] header = new byte[TAR_BLOCK_SIZE];
        private final byte[] singleByte = new byte[1];
        private int headerOffset = TAR_BLOCK_SIZE;
        private byte[] bufferedPayload;
        private int bufferedPayloadOffset;
        private long payloadAndPaddingRemaining;
        private int entryCount;
        private int extensionDepth;
        private long expandedBytes;
        private long metadataBytes;

        BoundedTarInputStream(InputStream source) {
            this.source = source;
        }

        @Override
        public int read() throws IOException {
            int count = read(singleByte, 0, 1);
            return count < 0 ? -1 : singleByte[0] & 0xff;
        }

        @Override
        public int read(byte[] buffer, int offset, int length)
            throws IOException {
            if (buffer == null) {
                throw new NullPointerException("buffer");
            }
            if (offset < 0 || length < 0 || length > buffer.length - offset) {
                throw new IndexOutOfBoundsException();
            }
            if (length == 0) {
                return 0;
            }

            if (headerOffset < TAR_BLOCK_SIZE) {
                int count = Math.min(length, TAR_BLOCK_SIZE - headerOffset);
                System.arraycopy(header, headerOffset, buffer, offset, count);
                headerOffset += count;
                return count;
            }
            if (bufferedPayload != null
                && bufferedPayloadOffset < bufferedPayload.length) {
                int count = Math.min(length,
                    bufferedPayload.length - bufferedPayloadOffset);
                System.arraycopy(bufferedPayload, bufferedPayloadOffset,
                    buffer, offset, count);
                bufferedPayloadOffset += count;
                return count;
            }
            if (payloadAndPaddingRemaining > 0) {
                int maximum = (int) Math.min(length,
                    payloadAndPaddingRemaining);
                int count = source.read(buffer, offset, maximum);
                if (count < 0) {
                    throw new EOFException("The TAR archive ended inside an entry.");
                }
                if (count == 0) {
                    return 0;
                }
                payloadAndPaddingRemaining -= count;
                return count;
            }
            if (!readNextHeader()) {
                return -1;
            }
            return read(buffer, offset, length);
        }

        @Override
        public void close() throws IOException {
            source.close();
        }

        private boolean readNextHeader() throws IOException {
            int count = 0;
            while (count < TAR_BLOCK_SIZE) {
                int read = source.read(header, count, TAR_BLOCK_SIZE - count);
                if (read < 0) {
                    if (count == 0) {
                        return false;
                    }
                    throw new EOFException("The TAR archive ended inside a header.");
                }
                if (read == 0) {
                    int value = source.read();
                    if (value < 0) {
                        throw new EOFException("The TAR archive ended inside a header.");
                    }
                    header[count++] = (byte) value;
                } else {
                    count += read;
                }
            }
            headerOffset = 0;
            bufferedPayload = null;
            bufferedPayloadOffset = 0;
            if (isZeroHeader()) {
                payloadAndPaddingRemaining = 0;
                return true;
            }

            try {
                if (!TarUtils.verifyCheckSum(header)) {
                    throw new IOException("The TAR archive contains a header with an invalid checksum.");
                }
            } catch (IllegalArgumentException exception) {
                throw new IOException("The TAR archive contains an invalid header checksum.",
                    exception);
            }
            long entrySize = parseTarSize(header);
            int type = header[TAR_TYPE_OFFSET] & 0xff;
            if (type == 'S') {
                throw new IOException("GNU sparse TAR entries are not supported.");
            }
            boolean gnuExtension = type == 'L' || type == 'K';
            boolean paxExtension = type == 'x' || type == 'g' || type == 'X';
            boolean ordinaryEntry = type == 0 || type == '0' || type == '7'
                || type == '5';
            if (!gnuExtension && !paxExtension && !ordinaryEntry) {
                if (type == '1' || type == '2') {
                    throw new IOException("The TAR archive contains a link, which is not allowed.");
                }
                throw new IOException("The TAR archive contains an unsupported entry type.");
            }
            if (gnuExtension || paxExtension) {
                extensionDepth++;
                if (extensionDepth > GameDataImportPolicy.MAX_TAR_EXTENSION_DEPTH) {
                    throw new IOException("The TAR archive contains too many consecutive extension headers.");
                }
            } else {
                extensionDepth = 0;
            }
            if (gnuExtension) {
                metadataBytes = GameDataImportPolicy.addTarMetadataBytes(
                    metadataBytes, entrySize,
                    GameDataImportPolicy.MAX_TAR_GNU_NAME_BYTES);
            } else if (paxExtension) {
                metadataBytes = GameDataImportPolicy.addTarMetadataBytes(
                    metadataBytes, entrySize,
                    GameDataImportPolicy.MAX_TAR_PAX_HEADER_BYTES);
            }

            entryCount++;
            GameDataImportPolicy.checkArchiveEntryBudget(entryCount,
                expandedBytes, entrySize);
            expandedBytes += entrySize;
            long padding = (TAR_BLOCK_SIZE - entrySize % TAR_BLOCK_SIZE)
                % TAR_BLOCK_SIZE;
            if (paxExtension) {
                bufferedPayload = readSourceFully((int) entrySize);
                rejectUnsafePaxHeaders(bufferedPayload);
                payloadAndPaddingRemaining = padding;
            } else {
                payloadAndPaddingRemaining = entrySize + padding;
            }
            return true;
        }

        private byte[] readSourceFully(int byteCount) throws IOException {
            byte[] contents = new byte[byteCount];
            int offset = 0;
            while (offset < contents.length) {
                int count = source.read(contents, offset,
                    contents.length - offset);
                if (count < 0) {
                    throw new EOFException("The TAR archive ended inside extension metadata.");
                }
                if (count == 0) {
                    int value = source.read();
                    if (value < 0) {
                        throw new EOFException("The TAR archive ended inside extension metadata.");
                    }
                    contents[offset++] = (byte) value;
                } else {
                    offset += count;
                }
            }
            return contents;
        }

        private static void rejectUnsafePaxHeaders(byte[] contents)
            throws IOException {
            int recordOffset = 0;
            while (recordOffset < contents.length) {
                int cursor = recordOffset;
                int recordLength = 0;
                boolean foundDigit = false;
                while (cursor < contents.length && contents[cursor] != ' ') {
                    int character = contents[cursor] & 0xff;
                    if (character < '0' || character > '9') {
                        throw new IOException("The TAR archive contains malformed PAX metadata.");
                    }
                    int digit = character - '0';
                    if (recordLength > (contents.length - digit) / 10) {
                        throw new IOException("The TAR archive contains malformed PAX metadata.");
                    }
                    recordLength = recordLength * 10 + digit;
                    foundDigit = true;
                    cursor++;
                }
                if (!foundDigit || cursor >= contents.length
                    || recordLength <= 0
                    || recordLength > contents.length - recordOffset) {
                    throw new IOException("The TAR archive contains malformed PAX metadata.");
                }
                int recordEnd = recordOffset + recordLength;
                int keyStart = cursor + 1;
                int valueEnd = recordEnd - 1;
                if (keyStart >= valueEnd || contents[valueEnd] != '\n') {
                    throw new IOException("The TAR archive contains malformed PAX metadata.");
                }
                int equals = keyStart;
                while (equals < valueEnd && contents[equals] != '=') {
                    equals++;
                }
                if (equals == keyStart || equals >= valueEnd) {
                    throw new IOException("The TAR archive contains malformed PAX metadata.");
                }

                int valueStart = equals + 1;
                if (matchesAscii(contents, keyStart, equals, "size")) {
                    throw new IOException("PAX size overrides are not supported.");
                }
                if (startsWithAscii(contents, keyStart, equals,
                    "GNU.sparse.")) {
                    throw new IOException("GNU sparse PAX metadata is not supported.");
                }
                if (matchesAscii(contents, keyStart, equals,
                    "SCHILY.realsize")) {
                    throw new IOException("Sparse PAX metadata is not supported.");
                }
                if (matchesAscii(contents, keyStart, equals,
                    "SCHILY.filetype")
                    && matchesAscii(contents, valueStart, valueEnd, "sparse")) {
                    throw new IOException("Sparse PAX metadata is not supported.");
                }
                recordOffset = recordEnd;
            }
        }

        private static boolean matchesAscii(byte[] contents, int start,
            int end, String expected) {
            if (end - start != expected.length()) {
                return false;
            }
            for (int index = 0; index < expected.length(); index++) {
                if ((contents[start + index] & 0xff) != expected.charAt(index)) {
                    return false;
                }
            }
            return true;
        }

        private static boolean startsWithAscii(byte[] contents, int start,
            int end, String expected) {
            if (end - start < expected.length()) {
                return false;
            }
            for (int index = 0; index < expected.length(); index++) {
                if ((contents[start + index] & 0xff) != expected.charAt(index)) {
                    return false;
                }
            }
            return true;
        }

        private static long parseTarSize(byte[] headerBytes)
            throws IOException {
            try {
                long value = TarUtils.parseOctalOrBinary(headerBytes,
                    TAR_SIZE_OFFSET, TAR_SIZE_LENGTH);
                if (value < 0) {
                    throw new IOException("The TAR archive contains a negative size.");
                }
                return value;
            } catch (IllegalArgumentException exception) {
                throw new IOException("The TAR archive contains an invalid size.",
                    exception);
            }
        }

        private boolean isZeroHeader() {
            for (byte value : header) {
                if (value != 0) {
                    return false;
                }
            }
            return true;
        }

    }
}
