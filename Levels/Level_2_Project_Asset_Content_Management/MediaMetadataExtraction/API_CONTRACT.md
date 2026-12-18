# Media Metadata Extraction API Contract

## Entry point

    MetadataExtractionResult ExtractMetadata(const MetadataExtractionRequest& request);

The request owns a source path, an optional declared MediaKind hint, and extraction options. The extractor returns a value-owned result. It does not mutate the source or compute content identity. The result reports the provider identity and schema version; exact Windows component version reporting is not yet part of the contract.

## Outcomes

- Success: provider returned usable metadata and no configured output bound truncated it.
- Partial: usable metadata was returned, but one or more metadata values were omitted by output bounds.
- Unsupported: bounded signature inspection did not identify an implemented media kind.
- InvalidInput: path, source type, or input-size validation failed.
- Cancelled: cancellation was observed at a cooperative checkpoint.
- TimedOut: total extraction elapsed time exceeded the requested duration budget. This is classified after synchronous provider calls return; it is post-hoc deadline reporting, not preemption.
- Failed: the selected Windows provider did not produce usable metadata.

## Input and output limits

Defaults are 512 MiB maximum source size, 8 MiB aggregate retained metadata and provenance bytes, 4096 metadata tags, 256 streams, 8192 provenance fields, 16 KiB per ordinary tag value, and 4 MiB ICC profile bytes. Callers may lower these limits. Hard ceilings are 4 GiB input, 64 MiB retained metadata, 4096 tags, 4096 streams, 8192 provenance fields, 1 MiB per ordinary tag value and 4 MiB ICC bytes; requests above a hard ceiling are rejected as InvalidOptions. ICC hex and binary payloads use the dedicated ICC byte limit.

The provider may read decoder-internal structures beyond the returned metadata budget. The current WIC/MF APIs are synchronous; the duration budget is checked after provider return and cancellation cannot interrupt a blocked provider call.

## Media-kind detection

The extractor reads a fixed 16-byte prefix and recognizes a bounded set of signatures. The signature takes precedence over declaredKind. AudioVideo represents containers whose streams cannot be classified from the prefix alone; Audio or Video caller hints are accepted as compatible. Unknown signatures remain unsupported; extensions are not used as proof, but a known extension hint that disagrees with the signature produces an ExtensionKindMismatch diagnostic.

## Field provenance

The schema-2 metadata model defines MetadataValue as a closed variant of UTF-8 string, signed 64-bit integer, unsigned 64-bit integer, double, boolean, or bounded binary bytes. MetadataTag retains namespace, key, native PROPVARIANT type name, typed value and safe raw text. WIC query values are converted from their original PROPVARIANT types where supported; other safe values retain a string fallback with the original VARTYPE recorded. ICC profiles are retained as bounded binary typed values as well as the legacy hexadecimal compatibility tag. AssetMetadata keeps metadataTags as a compatibility string view.

MetadataFieldProvenance is part of the shared MediaMetadata.hpp contract and is stored once inside AssetMetadata, which is carried by MetadataExtractionResult. AssetRegistry persists typed tags and provenance in asset-index format v6. Text payloads in v6 are hex-encoded so embedded line breaks cannot corrupt line-oriented index records; binary values use the same bounded encoding. Media Foundation stream provenance uses the identifier returned by IMFStreamDescriptor::GetStreamIdentifier, not merely the descriptor enumeration position. The reader remains compatible with v5 and v4 indexes; old records without provenance are re-extracted instead of being treated as schema-current. Provider values remain unchanged in their original tags. Field-specific normalized companions are stored separately; provenance continues to identify the original provider namespace/key and raw value.

Current validation marks incomplete frame-rate numerator/denominator pairs and video streams with only one nonzero dimension as Invalid, emits a structured diagnostic, preserves the raw reported values, and downgrades the overall result to Partial. A zero/zero rational remains Missing rather than being fabricated.

## Compatibility

ExtractAssetMetadata(path, MediaKind, AssetMetadata&) remains a module-local bool adapter. The former AssetType overload is retained by AssetRegistry itself in AssetRegistry.hpp/.cpp and delegates to MediaKind; the old registry type is deliberately not part of this module's public headers.

## SHA-256

The AssetMetadata::sha256 field is retained for compatibility with registry persistence. This module leaves it untouched. AssetRegistry computes and assigns the digest.

## Extended media descriptors (schema 2 source contract)

Media Foundation stream records additionally retain provider-reported average bitrate, audio channel mask, video primaries, transfer function, YUV matrix, nominal range, and a PQ/HLG transfer-function HDR indicator. Missing attributes remain zero/empty. Average bitrate remains a provider-reported average in bits/s, not a measured instantaneous bitrate. Audio channel masks are decoded into speaker-layout labels while preserving unknown mask bits and explicitly marking absent masks as unspecified. Transfer-function identifiers are classified as PQ, HLG, or SDR; this is not proof of HDR mastering metadata. The asset-level bitrate is a convenience maximum across reported streams. Per-stream duration is reserved in the value model but is not populated until a reliable stream-specific duration source is available.

WIC-exposed metadata retains the original typed provider tag and may additionally receive a field-specific normalized companion from the independent EXIF, IPTC, and XMP parsers. Implemented fields include EXIF orientation (including WIC numeric tag 274), EXIF date/time tags (including 306/36867/36868), exposure/f-number/focal-length rationals (including 33434/33437/37386), IPTC compact DateCreated (kept as a date-only value) and caption text, and XMP title/subject/description/creator/date fields (including validated fractional seconds and timezone suffixes). Invalid dates, invalid orientation values, and zero-denominator rationals do not produce normalized companions. Original tags remain unchanged; normalized companions identify `GPlatform.FieldNormalizer` as their source and preserve the exact provider text in `rawText`. Unsupported namespaces and semantics remain raw rather than being guessed.

ICC profiles retain their original bounded binary payload and expose parsed header descriptors (device class, color space, connection space, version, rendering intent, declared size). Header parsing validates the ICC signature, declared size, and rendering-intent range; it does not parse the complete tag table or transform pixels.


## Stream-scoped metadata and persistence v7

`MediaStreamMetadata::duration100ns` is measured independently by reading that stream through `IMFSourceReader::ReadSample` and taking the maximum sample timestamp plus sample duration. The value is published only after end-of-stream and only when every returned sample supplied a valid duration. A bounded incomplete scan or a stream without usable sample durations leaves the field unset. The source presentation duration remains a separate `AssetMetadata::duration100ns` value. Stream records also persist average bitrate, audio channel mask, color primaries, transfer function, YUV matrix, nominal range and HDR-transfer classification. AssetRegistry writes v7 and reads v4, v5 and v6. The v7 stream suffix is not interpreted when reading v6 records.


Per-stream duration measurement is bounded to 1,000,000 Source Reader calls per stream. Reaching the cap before end-of-stream marks the result truncated and leaves that stream duration unset; the extractor never substitutes the container presentation duration for an individual stream duration.
