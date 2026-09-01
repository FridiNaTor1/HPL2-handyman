package com.frictionalgames.amnesia;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

import javax.net.ssl.HttpsURLConnection;

/** Bounded, read-only client for this project's public GitHub release record. */
final class GitHubReleaseClient {
    private static final int CONNECT_TIMEOUT_MILLIS = 4000;
    private static final int READ_TIMEOUT_MILLIS = 5000;
    private static final int MAX_RESPONSE_BYTES = 256 * 1024;
    private static final int MAX_RELEASE_ASSETS = 128;

    static final class Release {
        final String tagName;
        final boolean draft;
        final boolean preRelease;
        final String releasePageUrl;
        final String androidDownloadUrl;

        Release(String tagName, boolean draft, boolean preRelease,
                String releasePageUrl, String androidDownloadUrl) {
            this.tagName = tagName;
            this.draft = draft;
            this.preRelease = preRelease;
            this.releasePageUrl = releasePageUrl;
            this.androidDownloadUrl = androidDownloadUrl;
        }
    }

    private GitHubReleaseClient() {
    }

    static Release fetchLatest(String[] supportedAbis) throws IOException {
        URL endpoint = new URL(UpdateCheckPolicy.RELEASE_API_URL);
        HttpsURLConnection connection = (HttpsURLConnection)endpoint.openConnection();
        try {
            connection.setConnectTimeout(CONNECT_TIMEOUT_MILLIS);
            connection.setReadTimeout(READ_TIMEOUT_MILLIS);
            connection.setUseCaches(false);
            connection.setInstanceFollowRedirects(false);
            connection.setRequestProperty("Accept", "application/vnd.github+json");
            connection.setRequestProperty("X-GitHub-Api-Version", "2022-11-28");
            connection.setRequestProperty("User-Agent", "Amnesia-Handyman-Android");
            connection.setRequestProperty("Connection", "close");

            if (connection.getResponseCode() != HttpsURLConnection.HTTP_OK) {
                throw new IOException("GitHub release request returned HTTP "
                    + connection.getResponseCode());
            }

            String contentType = connection.getContentType();
            if (contentType == null
                    || (!contentType.startsWith("application/json")
                        && !contentType.startsWith("application/vnd.github+json"))) {
                throw new IOException("GitHub release response was not JSON");
            }

            long contentLength = connection.getContentLengthLong();
            if (contentLength > MAX_RESPONSE_BYTES) {
                throw new IOException("GitHub release response exceeded its size limit");
            }

            byte[] response;
            try (InputStream input = connection.getInputStream()) {
                response = readBounded(input, MAX_RESPONSE_BYTES);
            }
            return parseRelease(new String(response, StandardCharsets.UTF_8),
                supportedAbis);
        } finally {
            connection.disconnect();
        }
    }

    static Release parseRelease(String response, String[] supportedAbis)
            throws IOException {
        if (response == null
                || response.getBytes(StandardCharsets.UTF_8).length > MAX_RESPONSE_BYTES) {
            throw new IOException("GitHub release response exceeded its size limit");
        }

        try {
            JSONObject root = new JSONObject(response);
            String tagName = boundedString(root, "tag_name", 96);
            String releasePageUrl = boundedString(root, "html_url", 4096);
            boolean draft = requiredBoolean(root, "draft");
            boolean preRelease = requiredBoolean(root, "prerelease");
            if (tagName.isEmpty() || !UpdateCheckPolicy.isTrustedReleasePage(releasePageUrl)) {
                throw new IOException("GitHub release record contained invalid identity fields");
            }

            JSONArray assetArray = root.optJSONArray("assets");
            if (assetArray == null || assetArray.length() > MAX_RELEASE_ASSETS) {
                throw new IOException("GitHub release record contained an invalid asset list");
            }

            List<UpdateCheckPolicy.Asset> assets = new ArrayList<>();
            for (int index = 0; index < assetArray.length(); index++) {
                JSONObject asset = assetArray.optJSONObject(index);
                if (asset == null) {
                    continue;
                }
                String name = boundedString(asset, "name", 256);
                String downloadUrl = boundedString(asset, "browser_download_url", 4096);
                if (!name.isEmpty() && !downloadUrl.isEmpty()) {
                    assets.add(new UpdateCheckPolicy.Asset(name, downloadUrl));
                }
            }

            String androidDownloadUrl = UpdateCheckPolicy.chooseAndroidDownload(
                assets, supportedAbis);
            return new Release(tagName, draft, preRelease, releasePageUrl,
                androidDownloadUrl);
        } catch (JSONException exception) {
            throw new IOException("GitHub release response was malformed", exception);
        }
    }

    private static String boundedString(JSONObject object, String key, int maxLength)
            throws IOException {
        Object rawValue = object.opt(key);
        if (!(rawValue instanceof String)) {
            throw new IOException("GitHub release record contained an invalid field type");
        }
        String value = (String)rawValue;
        if (value.length() > maxLength) {
            throw new IOException("GitHub release field exceeded its size limit");
        }
        return value;
    }

    private static boolean requiredBoolean(JSONObject object, String key)
            throws IOException {
        Object value = object.opt(key);
        if (!(value instanceof Boolean)) {
            throw new IOException("GitHub release record contained an invalid field type");
        }
        return (Boolean)value;
    }

    private static byte[] readBounded(InputStream input, int maximumBytes)
            throws IOException {
        ByteArrayOutputStream output = new ByteArrayOutputStream(16 * 1024);
        byte[] buffer = new byte[8192];
        int total = 0;
        for (int read = input.read(buffer); read >= 0; read = input.read(buffer)) {
            if (read == 0) {
                continue;
            }
            total += read;
            if (total > maximumBytes) {
                throw new IOException("GitHub release response exceeded its size limit");
            }
            output.write(buffer, 0, read);
        }
        return output.toByteArray();
    }
}
