package com.frictionalgames.amnesia;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

import java.io.IOException;
import java.util.Arrays;

public final class UpdateCheckPolicyTest {
    private static final String RELEASE_PAGE =
        "https://github.com/FridiNaTor1/HPL2-handyman/releases/tag/1.6";
    private static final String ARM64_APK =
        "https://github.com/FridiNaTor1/HPL2-handyman/releases/download/1.6/"
            + "Amnesia-Android-arm64-v8a-release.apk";
    private static final String X86_APK =
        "https://github.com/FridiNaTor1/HPL2-handyman/releases/download/1.6/"
            + "Amnesia-Android-x86_64-release.apk";

    @Test
    public void offersOnlyNewerStableUnskippedVersions() {
        assertTrue(UpdateCheckPolicy.shouldOffer(
            "1.5", "v1.6.0", false, false, ""));
        assertTrue(UpdateCheckPolicy.shouldOffer(
            "1.5.0-rc.2", "1.5", false, false, ""));

        assertFalse(UpdateCheckPolicy.shouldOffer(
            "1.5.0", "1.5", false, false, ""));
        assertFalse(UpdateCheckPolicy.shouldOffer(
            "1.5.1", "1.5", false, false, ""));
        assertFalse(UpdateCheckPolicy.shouldOffer(
            "1.5", "1.6", true, false, ""));
        assertFalse(UpdateCheckPolicy.shouldOffer(
            "1.5", "1.6-beta.1", false, true, ""));
        assertFalse(UpdateCheckPolicy.shouldOffer(
            "1.5", "1.6", false, false, "v1.6.0"));
        assertFalse(UpdateCheckPolicy.shouldOffer(
            "1.5", "1.6", false, false, "1.7"));
        assertTrue(UpdateCheckPolicy.shouldOffer(
            "1.5", "1.6.1", false, false, "1.6"));
    }

    @Test
    public void malformedOrOverflowingVersionsFailClosed() {
        assertFalse(UpdateCheckPolicy.shouldOffer(
            "development", "1.6", false, false, ""));
        assertFalse(UpdateCheckPolicy.shouldOffer(
            "1.5", "release-1.6", false, false, ""));
        assertFalse(UpdateCheckPolicy.shouldOffer(
            "1.5", "9223372036854775808.0", false, false, ""));
        assertFalse(UpdateCheckPolicy.shouldOffer(
            "1.5", "1.06", false, false, ""));
        assertEquals("1.5.0", UpdateCheckPolicy.canonicalVersion("v1.5"));
    }

    @Test
    public void selectsOnlyExactCompatibleAndroidReleaseApks() {
        String chosen = UpdateCheckPolicy.chooseAndroidDownload(Arrays.asList(
            new UpdateCheckPolicy.Asset(
                "Amnesia-Android-arm64-v8a-release-unsigned.apk", ARM64_APK),
            new UpdateCheckPolicy.Asset(
                "Amnesia-Android-arm64-v8a-debug.apk", ARM64_APK),
            new UpdateCheckPolicy.Asset(
                "Amnesia-Android-x86_64-release.apk", X86_APK),
            new UpdateCheckPolicy.Asset(
                "Amnesia-Android-arm64-v8a-release.apk", ARM64_APK)
        ), new String[] {"arm64-v8a", "armeabi-v7a"});

        assertEquals(ARM64_APK, chosen);
        assertEquals("", UpdateCheckPolicy.chooseAndroidDownload(Arrays.asList(
            new UpdateCheckPolicy.Asset(
                "Amnesia-Android-x86_64-release.apk", X86_APK)
        ), new String[] {"arm64-v8a"}));
        assertEquals(X86_APK, UpdateCheckPolicy.chooseAndroidDownload(Arrays.asList(
            new UpdateCheckPolicy.Asset(
                "Amnesia-Android-x86_64-release.apk", X86_APK),
            new UpdateCheckPolicy.Asset(
                "Amnesia-Android-arm64-v8a-release.apk", ARM64_APK)
        ), new String[] {"x86_64"}));
    }

    @Test
    public void rejectsMisleadingAssetNamesAndUrlBasenameMismatches() {
        assertEquals("", UpdateCheckPolicy.chooseAndroidDownload(Arrays.asList(
            new UpdateCheckPolicy.Asset(
                "Amnesia-Android-arm64-v8a-release-copy.apk", ARM64_APK),
            new UpdateCheckPolicy.Asset(
                "Official-Amnesia-Android-arm64-v8a-release.apk", ARM64_APK),
            new UpdateCheckPolicy.Asset(
                "Amnesia-Android-arm64-v8a-release.apk", X86_APK)
        ), new String[] {"arm64-v8a"}));

        assertFalse(UpdateCheckPolicy.isTrustedAndroidDownload(
            "https://github.com/FridiNaTor1/HPL2-handyman/releases/download/"
                + "1.6/Amnesia-Android-arm64-v8a-release-copy.apk"));
        assertFalse(UpdateCheckPolicy.isTrustedAndroidDownload(
            "https://github.com/FridiNaTor1/HPL2-handyman/releases/download/"
                + "1.6/Amnesia-Android-universal-release.apk"));
    }

    @Test
    public void rejectsUntrustedOrAmbiguousReleaseUrls() {
        assertTrue(UpdateCheckPolicy.isTrustedReleasePage(RELEASE_PAGE));
        assertTrue(UpdateCheckPolicy.isTrustedAndroidDownload(ARM64_APK));

        assertFalse(UpdateCheckPolicy.isTrustedAndroidDownload(
            ARM64_APK.replace("https://", "http://")));
        assertFalse(UpdateCheckPolicy.isTrustedAndroidDownload(
            "https://github.com.evil.example/FridiNaTor1/HPL2-handyman/"
                + "releases/download/1.6/update.apk"));
        assertFalse(UpdateCheckPolicy.isTrustedAndroidDownload(
            "https://github.com/another/project/releases/download/1.6/update.apk"));
        assertFalse(UpdateCheckPolicy.isTrustedAndroidDownload(
            "https://github.com/FridiNaTor1/HPL2-handyman/releases/download/"
                + "1.6/update.txt"));
        assertFalse(UpdateCheckPolicy.isTrustedAndroidDownload(
            "https://github.com/FridiNaTor1/HPL2-handyman/releases/download/"
                + "1.6/update.apk"));
        assertFalse(UpdateCheckPolicy.isTrustedAndroidDownload(
            "https://github.com/FridiNaTor1/HPL2-handyman/releases/download/"
                + "1.6/%2e%2e/update.apk"));
        assertFalse(UpdateCheckPolicy.isTrustedReleasePage(
            "https://github.com/FridiNaTor1/HPL2-handyman/releases/tag/1.6?raw=1"));
    }

    @Test
    public void parsesARealisticBoundedGitHubReleaseRecord() throws Exception {
        GitHubReleaseClient.Release release = GitHubReleaseClient.parseRelease(
            releaseJson(false, false, RELEASE_PAGE, ARM64_APK),
            new String[] {"arm64-v8a"});

        assertEquals("1.6", release.tagName);
        assertFalse(release.draft);
        assertFalse(release.preRelease);
        assertEquals(RELEASE_PAGE, release.releasePageUrl);
        assertEquals(ARM64_APK, release.androidDownloadUrl);
    }

    @Test(expected = IOException.class)
    public void rejectsReleasePageOutsideTheExpectedRepository() throws Exception {
        GitHubReleaseClient.parseRelease(releaseJson(false, false,
            "https://example.com/releases/tag/1.6", ARM64_APK),
            new String[] {"arm64-v8a"});
    }

    @Test(expected = IOException.class)
    public void rejectsWronglyTypedReleaseIdentityFields() throws Exception {
        GitHubReleaseClient.parseRelease(
            releaseJson(false, false, RELEASE_PAGE, ARM64_APK)
                .replace("\"draft\":false", "\"draft\":\"false\""),
            new String[] {"arm64-v8a"});
    }

    @Test
    public void keepsDraftAndPrereleaseFlagsForFailClosedPolicy() throws Exception {
        GitHubReleaseClient.Release release = GitHubReleaseClient.parseRelease(
            releaseJson(true, true, RELEASE_PAGE, ARM64_APK),
            new String[] {"arm64-v8a"});

        assertTrue(release.draft);
        assertTrue(release.preRelease);
        assertFalse(UpdateCheckPolicy.shouldOffer(
            "1.5", release.tagName, release.draft, release.preRelease, ""));
    }

    private static String releaseJson(boolean draft, boolean preRelease,
            String page, String apk) {
        return "{"
            + "\"tag_name\":\"1.6\","
            + "\"html_url\":\"" + page + "\","
            + "\"draft\":" + draft + ","
            + "\"prerelease\":" + preRelease + ","
            + "\"assets\":["
            + "{\"name\":\"SHA256SUMS\","
            + "\"browser_download_url\":\""
            + "https://github.com/FridiNaTor1/HPL2-handyman/releases/download/"
            + "1.6/SHA256SUMS\"},"
            + "{\"name\":\"Amnesia-Android-arm64-v8a-release.apk\","
            + "\"browser_download_url\":\"" + apk + "\"}"
            + "]}"
        ;
    }
}
