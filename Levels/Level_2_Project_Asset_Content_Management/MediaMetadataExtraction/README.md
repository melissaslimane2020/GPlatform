# Media Metadata Extraction

## نظام استخراج بيانات الوسائط

This is the single authoritative owner of GPlatform media metadata models and extraction implementation.

### Responsibilities
- Extract image dimensions and decoder-exposed image metadata through Windows Imaging Component (WIC).
- Extract audio/video duration, stream inventory, codecs, dimensions, frame-rate rational values, sample rate, channel count and sample precision through Media Foundation when exposed by the decoder.
- Preserve metadata tags and available ICC profile information for images.
- Represent unavailable values as zero/empty and never invent values when a decoder does not report them.
- Expose a shared metadata contract to Asset Registry and other consumers without owning asset identity or library file operations.

### Layout
- `include/GPlatform/Project/MediaMetadata.hpp`: shared metadata value types.
- `include/GPlatform/Project/MediaMetadataExtractor.hpp`: extraction API.
- `src/MediaMetadataExtractor.cpp`: WIC and Media Foundation extraction implementation.
- `CMakeLists.txt`: registers the implementation and public include directory with GPlatformRuntime.

### Ownership boundary
Asset Registry owns asset identity, indexing, persistence and metadata association. It consumes the public metadata contract and calls this module's extraction API. Media Library owns project file operations and asynchronous thumbnails/waveform processing. Neither module may contain a second metadata extraction implementation or duplicate the metadata value types.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 2 may depend on systems in Level 2 and all lower levels (Levels 1 through 1). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
