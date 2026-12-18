# Media Metadata Extraction — Format Support Matrix

This matrix describes implemented signature routing and provider paths. It does not claim that every decoder/codec variant is supported on every Windows installation. All runtime fixture verification remains pending.

| Family | Signature routing implemented | Provider path | Extraction currently implemented | Verification |
|---|---|---|---|---|
| PNG | PNG signature | WIC | First-frame dimensions, typed WIC metadata query values, bounded binary ICC when exposed | 1x1 and tEXt typed-value fixtures added; execution pending |
| JPEG | JPEG SOI signature | WIC | First-frame dimensions, WIC metadata query values, ICC when exposed | Pending |
| GIF | GIF87a/GIF89a | WIC | First-frame dimensions and exposed metadata; no frame inventory | Pending |
| BMP | BM | WIC | First-frame dimensions and exposed metadata | Pending |
| TIFF | Little-/big-endian TIFF magic | WIC | First-frame dimensions and exposed metadata | Pending |
| ICO | ICO magic | WIC | First-frame dimensions and exposed metadata | Pending |
| WebP | RIFF/WEBP | WIC | Decoder-dependent first-frame dimensions and exposed metadata | Pending |
| WAV | RIFF/WAVE | Media Foundation | Duration and exposed audio stream properties | Generated PCM WAV integration fixture added; execution pending |
| FLAC | fLaC | Media Foundation | Duration and exposed audio stream properties | Pending |
| Ogg | OggS | Media Foundation | Duration and exposed audio stream properties | Pending |
| M4A | ISO BMFF ftyp with M4A/M4B/M4P brand | Media Foundation | Duration and exposed audio stream properties | Pending |
| MP3 | ID3 or MPEG audio frame sync | Media Foundation | Duration and exposed audio stream properties | Pending |
| AIFF | FORM/AIFF | Media Foundation | Duration and exposed audio stream properties | Pending |
| MP4/MOV family | ISO BMFF ftyp signature | Media Foundation | Duration, stream inventory, exposed audio/video properties; kind is AudioVideo unless an M4A-family audio brand is present | Pending |
| AVI | RIFF/AVI | Media Foundation | Duration, stream inventory, exposed audio/video properties | Generated single-frame and four-track (two audio/two video) AVI integration fixtures with distinct dimensions, sample rates, channel counts and durations added; execution pending |
| Matroska/WebM | EBML signature | Media Foundation | Duration, stream inventory, exposed audio/video properties | Pending |
| ASF/WMV | ASF header GUID | Media Foundation | Duration, stream inventory, exposed audio/video properties | Pending |

## Not implemented here

PDF/Office documents, 3D metadata, complete EXIF/IPTC/XMP schema coverage and namespace-specific semantic mapping, complete container validation, all codec profiles, container/codec-independent per-stream duration guarantees, full ICC tag-table interpretation, HDR mastering-display/light-level metadata, language/disposition, and animated frame timing are not implemented by this module. The current source adds independent field parsers for exposed EXIF/IPTC/XMP orientation, date, rational and descriptive-text values; validates ICC header descriptors; classifies Media Foundation PQ/HLG transfer functions; decodes channel masks; normalizes provider-average bitrate units; and measures stream-scoped duration. This remains partial coverage, not full metadata standard conformance.

A signature match selects a provider but is not a complete structural validation. Provider success and expected metadata must be demonstrated by Windows fixtures before a format is promoted to verified support.

## Engineering harnesses

- `GPLATFORM_MEDIA_METADATA_BUILD_FUZZER`: opt-in Clang/libFuzzer harness. It writes bounded fuzz inputs to isolated temporary files and exercises signature routing plus the selected WIC/Media Foundation provider. Run only on an isolated Windows fuzz worker with a disposable corpus.
- `GPLATFORM_MEDIA_METADATA_ENABLE_SANITIZERS`: opt-in AddressSanitizer and, with Clang, UndefinedBehaviorSanitizer instrumentation.
- `GPLATFORM_MEDIA_METADATA_BUILD_BENCHMARKS`: opt-in repeatable benchmark against a caller-supplied real media file. It reports elapsed time and usable-result counts; it does not embed synthetic performance claims.
