package com.frictionalgames.amnesia;

import java.net.URI;
import java.net.URISyntaxException;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.Locale;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Pure validation and version policy for the optional startup update check. */
final class UpdateCheckPolicy {
    static final String RELEASE_API_URL =
        "https://api.github.com/repos/FridiNaTor1/HPL2-handyman/releases/latest";

    private static final String GITHUB_HOST = "github.com";
    private static final String RELEASE_DOWNLOAD_PREFIX =
        "/FridiNaTor1/HPL2-handyman/releases/download/";
    private static final String RELEASE_PAGE_PREFIX =
        "/FridiNaTor1/HPL2-handyman/releases/tag/";
    private static final String ANDROID_ASSET_PREFIX = "Amnesia-Android-";
    private static final String ANDROID_ASSET_SUFFIX = "-release.apk";
    private static final String[] DOCUMENTED_ANDROID_ASSET_ABIS = {
        "arm64-v8a",
        "x86_64"
    };
    private static final Pattern VERSION_PATTERN = Pattern.compile(
        "^[vV]?([0-9]+)(?:\\.([0-9]+))?(?:\\.([0-9]+))?"
            + "(?:-([0-9A-Za-z-]+(?:\\.[0-9A-Za-z-]+)*))?"
            + "(?:\\+([0-9A-Za-z-]+(?:\\.[0-9A-Za-z-]+)*))?$"
    );

    static final class Asset {
        final String name;
        final String downloadUrl;

        Asset(String name, String downloadUrl) {
            this.name = name;
            this.downloadUrl = downloadUrl;
        }
    }

    private static final class Version implements Comparable<Version> {
        final long major;
        final long minor;
        final long patch;
        final List<String> preRelease;

        Version(long major, long minor, long patch, List<String> preRelease) {
            this.major = major;
            this.minor = minor;
            this.patch = patch;
            this.preRelease = preRelease;
        }

        @Override
        public int compareTo(Version other) {
            int comparison = Long.compare(major, other.major);
            if (comparison == 0) {
                comparison = Long.compare(minor, other.minor);
            }
            if (comparison == 0) {
                comparison = Long.compare(patch, other.patch);
            }
            if (comparison != 0) {
                return comparison;
            }

            if (preRelease.isEmpty() || other.preRelease.isEmpty()) {
                if (preRelease.isEmpty() == other.preRelease.isEmpty()) {
                    return 0;
                }
                return preRelease.isEmpty() ? 1 : -1;
            }

            int sharedCount = Math.min(preRelease.size(), other.preRelease.size());
            for (int index = 0; index < sharedCount; index++) {
                String left = preRelease.get(index);
                String right = other.preRelease.get(index);
                boolean leftNumeric = isNumericIdentifier(left);
                boolean rightNumeric = isNumericIdentifier(right);
                if (leftNumeric && rightNumeric) {
                    comparison = compareNumericIdentifiers(left, right);
                } else if (leftNumeric != rightNumeric) {
                    comparison = leftNumeric ? -1 : 1;
                } else {
                    comparison = left.compareTo(right);
                }
                if (comparison != 0) {
                    return comparison;
                }
            }
            return Integer.compare(preRelease.size(), other.preRelease.size());
        }

        String canonical() {
            StringBuilder value = new StringBuilder();
            value.append(major).append('.').append(minor).append('.').append(patch);
            if (!preRelease.isEmpty()) {
                value.append('-');
                for (int index = 0; index < preRelease.size(); index++) {
                    if (index > 0) {
                        value.append('.');
                    }
                    value.append(preRelease.get(index));
                }
            }
            return value.toString();
        }
    }

    private UpdateCheckPolicy() {
    }

    static boolean shouldOffer(String installedVersion, String releaseTag,
            boolean draft, boolean preRelease, String skippedVersion) {
        if (draft || preRelease) {
            return false;
        }

        Version installed = parseVersion(installedVersion);
        Version released = parseVersion(releaseTag);
        if (installed == null || released == null || released.compareTo(installed) <= 0) {
            return false;
        }

        Version skipped = parseVersion(skippedVersion);
        return skipped == null || released.compareTo(skipped) > 0;
    }

    static String canonicalVersion(String versionText) {
        Version version = parseVersion(versionText);
        return version == null ? "" : version.canonical();
    }

    static String chooseAndroidDownload(List<Asset> assets, String[] supportedAbis) {
        if (assets == null || supportedAbis == null || supportedAbis.length == 0) {
            return "";
        }

        int bestScore = -1;
        String bestUrl = "";
        for (Asset asset : assets) {
            int score = androidAssetScore(asset, supportedAbis);
            if (score > bestScore) {
                bestScore = score;
                bestUrl = asset.downloadUrl;
            }
        }
        return bestUrl;
    }

    static boolean isTrustedReleasePage(String url) {
        String rawPath = trustedGitHubPath(url);
        if (!rawPath.startsWith(RELEASE_PAGE_PREFIX)) {
            return false;
        }
        String tag = rawPath.substring(RELEASE_PAGE_PREFIX.length());
        return isSafePathSegment(tag);
    }

    static boolean isTrustedAndroidDownload(String url) {
        return !trustedAndroidDownloadFileName(url).isEmpty();
    }

    private static String trustedAndroidDownloadFileName(String url) {
        String rawPath = trustedGitHubPath(url);
        if (!rawPath.startsWith(RELEASE_DOWNLOAD_PREFIX)) {
            return "";
        }
        String remainder = rawPath.substring(RELEASE_DOWNLOAD_PREFIX.length());
        int separator = remainder.indexOf('/');
        if (separator <= 0 || separator != remainder.lastIndexOf('/')) {
            return "";
        }
        String tag = remainder.substring(0, separator);
        String fileName = remainder.substring(separator + 1);
        return isSafePathSegment(tag) && isSafePathSegment(fileName)
            && isDocumentedAndroidAssetName(fileName) ? fileName : "";
    }

    private static int androidAssetScore(Asset asset, String[] supportedAbis) {
        if (asset == null || asset.name == null || asset.downloadUrl == null) {
            return -1;
        }
        String urlFileName = trustedAndroidDownloadFileName(asset.downloadUrl);
        if (urlFileName.isEmpty() || !asset.name.equals(urlFileName)) {
            return -1;
        }

        for (int index = 0; index < supportedAbis.length; index++) {
            String abi = supportedAbis[index];
            if (!isDocumentedAndroidAssetAbi(abi)) {
                continue;
            }
            String expectedName = ANDROID_ASSET_PREFIX + abi + ANDROID_ASSET_SUFFIX;
            if (asset.name.equals(expectedName)) {
                return 200 - Math.min(index, 99);
            }
        }
        return -1;
    }

    private static boolean isDocumentedAndroidAssetName(String name) {
        for (String abi : DOCUMENTED_ANDROID_ASSET_ABIS) {
            if (name.equals(ANDROID_ASSET_PREFIX + abi + ANDROID_ASSET_SUFFIX)) {
                return true;
            }
        }
        // The current Gradle packaging contract produces exactly one ABI per
        // APK, so there is no documented universal release asset yet.
        return false;
    }

    private static boolean isDocumentedAndroidAssetAbi(String abi) {
        if (abi == null) {
            return false;
        }
        for (String documentedAbi : DOCUMENTED_ANDROID_ASSET_ABIS) {
            if (abi.equals(documentedAbi)) {
                return true;
            }
        }
        return false;
    }

    private static String trustedGitHubPath(String url) {
        if (url == null || url.length() > 4096) {
            return "";
        }
        try {
            URI uri = new URI(url);
            if (!"https".equalsIgnoreCase(uri.getScheme())
                    || !GITHUB_HOST.equalsIgnoreCase(uri.getHost())
                    || uri.getPort() != -1 || uri.getUserInfo() != null
                    || uri.getQuery() != null || uri.getFragment() != null) {
                return "";
            }
            String rawPath = uri.getRawPath();
            return rawPath == null ? "" : rawPath;
        } catch (URISyntaxException exception) {
            return "";
        }
    }

    private static boolean isSafePathSegment(String segment) {
        if (segment.isEmpty() || ".".equals(segment) || "..".equals(segment)
                || segment.indexOf('/') >= 0 || segment.indexOf('\\') >= 0) {
            return false;
        }
        String lower = segment.toLowerCase(Locale.ROOT);
        return !lower.contains("%2f") && !lower.contains("%5c");
    }

    private static Version parseVersion(String text) {
        if (text == null || text.length() == 0 || text.length() > 96) {
            return null;
        }
        Matcher matcher = VERSION_PATTERN.matcher(text);
        if (!matcher.matches()) {
            return null;
        }

        try {
            long major = parseCoreNumber(matcher.group(1));
            long minor = matcher.group(2) == null ? 0 : parseCoreNumber(matcher.group(2));
            long patch = matcher.group(3) == null ? 0 : parseCoreNumber(matcher.group(3));
            if (major < 0 || minor < 0 || patch < 0) {
                return null;
            }

            List<String> identifiers = new ArrayList<>();
            String preRelease = matcher.group(4);
            if (preRelease != null) {
                Collections.addAll(identifiers, preRelease.split("\\."));
                for (String identifier : identifiers) {
                    if (identifier.isEmpty()
                            || (isNumericIdentifier(identifier)
                                && identifier.length() > 1
                                && identifier.charAt(0) == '0')) {
                        return null;
                    }
                }
            }
            return new Version(major, minor, patch,
                Collections.unmodifiableList(identifiers));
        } catch (NumberFormatException exception) {
            return null;
        }
    }

    private static long parseCoreNumber(String text) {
        if (text.length() > 1 && text.charAt(0) == '0') {
            return -1;
        }
        return Long.parseLong(text);
    }

    private static boolean isNumericIdentifier(String value) {
        if (value.isEmpty()) {
            return false;
        }
        for (int index = 0; index < value.length(); index++) {
            char character = value.charAt(index);
            if (character < '0' || character > '9') {
                return false;
            }
        }
        return true;
    }

    private static int compareNumericIdentifiers(String left, String right) {
        int comparison = Integer.compare(left.length(), right.length());
        return comparison == 0 ? left.compareTo(right) : comparison;
    }
}
