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
