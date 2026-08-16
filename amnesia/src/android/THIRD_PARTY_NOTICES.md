# Android third-party notices

The Android application's local archive import support has the following
resolved runtime dependencies:

| Maven artifact | Version | License | Packaged notice |
| --- | --- | --- | --- |
| `org.apache.commons:commons-compress` | 1.28.0 | Apache License 2.0 | [`NOTICE-commons-compress-1.28.0.txt`](app/src/main/assets/third_party/apache-commons/NOTICE-commons-compress-1.28.0.txt) |
| `commons-codec:commons-codec` | 1.19.0 | Apache License 2.0 | [`NOTICE-commons-codec-1.19.0.txt`](app/src/main/assets/third_party/apache-commons/NOTICE-commons-codec-1.19.0.txt) |
| `commons-io:commons-io` | 2.20.0 | Apache License 2.0 | [`NOTICE-commons-io-2.20.0.txt`](app/src/main/assets/third_party/apache-commons/NOTICE-commons-io-2.20.0.txt) |
| `org.apache.commons:commons-lang3` | 3.18.0 | Apache License 2.0 | [`NOTICE-commons-lang3-3.18.0.txt`](app/src/main/assets/third_party/apache-commons/NOTICE-commons-lang3-3.18.0.txt) |

The complete [`Apache License 2.0`](app/src/main/assets/third_party/apache-commons/LICENSE-2.0.txt)
and each artifact's `META-INF/NOTICE.txt` are copied from the resolved JARs.
Gradle packages these files into the APK under
`assets/third_party/apache-commons/`.
