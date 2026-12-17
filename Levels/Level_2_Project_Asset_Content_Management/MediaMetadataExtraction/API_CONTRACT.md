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

Defaults are 512 MiB maximum source size, 8 MiB aggregate retained metadata and provenance bytes, 4096 metadata tags, 256 streams, 8192 provenance fields, 16 KiB per ordinary tag value, and 4 MiB ICC profile bytes. Callers can lower or raise these limits. ICC hex payloads use the dedicated ICC byte limit.

The provider may read decoder-internal structures beyond the returned metadata budget. The current WIC/MF APIs are synchronous; the duration budget is checked after provider return and cancellation cannot interrupt a blocked provider call.

## Media-kind detection

The extractor reads a fixed 16-byte prefix and recognizes a bounded set of signatures. The signature takes precedence over declaredKind. AudioVideo represents containers whose streams cannot be classified from the prefix alone; Audio or Video caller hints are accepted as compatible. Unknown signatures remain unsupported; extensions are not used as proof, but a known extension hint that disagrees with the signature produces an ExtensionKindMismatch diagnostic.

## Field provenance

The result includes bounded field provenance for the fields currently exposed by WIC and Media Foundation. Each record identifies the field, provider, source namespace/key, raw and normalized string representation, unit, status and optional source stream index. For currently supported scalar fields, raw and normalized values are equal because no separate normalization is applied yet. WIC metadata query values remain string representations; their original PROPVARIANT types are not yet preserved.

Current validation marks incomplete frame-rate numerator/denominator pairs and video streams with only one nonzero dimension as Invalid, emits a structured diagnostic, preserves the raw reported values, and downgrades the overall result to Partial. A zero/zero rational remains Missing rather than being fabricated.

## Compatibility

ExtractAssetMetadata(path, MediaKind, AssetMetadata&) remains a module-local bool adapter. The former AssetType overload is retained by AssetRegistry itself in AssetRegistry.hpp/.cpp and delegates to MediaKind; the old registry type is deliberately not part of this module's public headers.

## SHA-256

The AssetMetadata::sha256 field is retained for compatibility with registry persistence. This module leaves it untouched. AssetRegistry computes and assigns the digest.
