# Media Metadata Extraction — Official Architecture, Gap Analysis & Implementation Roadmap

**System:** MediaMetadataExtraction  
**Level:** Level 2 — Project, Asset & Content Management  
**Canonical location:** `Levels/Level_2_Project_Asset_Content_Management/MediaMetadataExtraction/`  
**Document status:** Architecture and implementation plan; implementation status updated 2026-12-17  
**Assessment baseline:** Repository `main`, inspected on 2026-12-16  
**Authority:** This document defines the intended architecture and acceptance criteria. It does not claim that planned components already exist.

## Implementation status update — 2026-12-17

The 2026-12-16 assessment below remains the historical baseline. The following implementation has since been committed to main. Status is **Implemented, verification pending** until the supported Windows/MSVC build and tests are actually run.

### Implemented in source

- Added the missing module-owned CMake target, public alias, source registration and test registration. GPlatformRuntime links the module target; the extractor source is no longer compiled into Runtime as a second copy. The module target is part of the runtime install/export set.
- Replaced the extractor's AssetRegistry-owned AssetType dependency with module-owned MediaKind, including AudioVideo for ambiguous containers. Kept the AssetType compatibility overload in AssetRegistry itself.
- Added MetadataExtractionRequest, MetadataExtractionOptions, MetadataExtractionResult, typed outcomes, diagnostics, schema version, provider identity, elapsed/resource metrics and field-level provenance for currently exposed WIC/MF fields.
- Advanced the extraction schema to version 2. Added MetadataValue alternatives for string, signed/unsigned integer, double, boolean and binary bytes; WIC preserves supported PROPVARIANT values and records the native VARTYPE, with a safe string fallback for unsupported variants. ICC profiles are also retained as bounded typed binary data.
- Added bounded signature routing for the implemented image/audio/video families. Extensions and caller-declared kinds are hints; known mismatches are diagnosed. Unknown signatures are not guessed from extensions.
- Added a read-only source handle, final-component reparse-point rejection, regular-file checks and an input-byte limit.
- Added hard request ceilings aligned with AssetRegistry persistence limits; caller budgets above those ceilings are rejected before opening the source.
- Bounded WIC tag enumeration and fixed-buffer PROPVARIANT string conversion; bounded ICC retention, Media Foundation stream enumeration, provenance field count, per-value bytes and aggregate returned metadata/provenance bytes.
- Added cooperative cancellation checks between WIC tag and Media Foundation stream operations. Added deterministic Media Foundation source shutdown. Synchronous provider calls remain non-preemptible.
- Added structural validation for incomplete frame-rate rationals and one-sided video dimensions; invalid source values are preserved with Invalid field status and the overall result becomes Partial.
- Kept SHA-256 exclusively in AssetRegistry. The extractor leaves the hash field empty. AssetRegistry uses the typed result and retains a consumer-owned AssetType compatibility adapter.
- Moved MetadataFieldProvenance into the shared MediaMetadata model and included it in AssetMetadata. AssetRegistry now writes typed metadata and provenance in index v6, reads v5/v4 indexes, and re-extracts legacy records that have no provenance.
- Added module contract/security tests with a valid 1x1 PNG fixture, malformed/truncated and misleading-extension cases, input bounds, cancellation, symlink/reparse-point rejection, directory rejection, provenance and partial-result assertions. Extended the AssetRegistry security test with a WIC extraction fixture, exact SHA-256 assertion and legacy adapter assertion.
- Added a PNG tEXt fixture for WIC typed-string extraction and aggregate typed-value budget enforcement. Added a registry persistence round-trip test for all six MetadataValue alternatives and field provenance. Added generated valid PCM WAV and uncompressed single-frame AVI fixtures for Media Foundation audio/video integration assertions; execution remains pending.
- Media Foundation stream inventory now maps presentation descriptor entries through IMFStreamDescriptor::GetStreamIdentifier before querying the Source Reader.

### Not yet verified

- No Windows/MSVC configure, compile, CTest, runtime fixture execution, benchmark, fuzz run or sanitizer run is claimed.
- The embedded PNG fixture's chunk checksums were checked as source data, but this is not a WIC runtime test result.

### Remaining implementation gaps

- Complete EXIF/IPTC/XMP namespace mapping and field-specific normalization rules, ICC profile descriptor parsing, and complete color/orientation/multi-frame metadata.
- Runtime qualification of Media Foundation stream identifier mapping, plus bitrate, channel layout, per-stream duration, rotation, language, color/HDR and codec profile data.
- Full diagnostics association on registry records and exact Windows component/provider version reporting.
- Project-root canonical path policy, parent reparse/hardlink policy, file-change/hash snapshot consistency, complete decoder-internal allocation limits and true preemptive provider deadlines.
- Full Windows COM/MF lifecycle and concurrency qualification.
- PDF/Office and 3D providers, batch integration through Level 1 scheduling, cache, progress, telemetry and broader import/browser consumers.
- Runtime execution of the new WAV/AVI fixtures on Windows/MSVC, broader audio/video positive fixtures, malformed-media corpus, fuzzing, benchmarks, install consumer build, and verified format support promotion.

No placeholder providers or empty future source files were added. The format matrix intentionally marks runtime verification as pending.

---

## 1. Executive purpose

MediaMetadataExtraction is the single authoritative GPlatform system responsible for reading technical and descriptive metadata from media assets and returning a typed, provenance-aware metadata result.

It is not an asset database, asset identity service, media decoder, thumbnail generator, transcoder, media library UI, or project file manager. Its job is to inspect a media source safely, identify what can be established from that source, and publish reliable metadata through a stable public contract.

The target is a production-grade subsystem that can serve the editor, Asset Registry, import pipeline, media browser, video/audio tools, asset validation, search, duplicate detection, reporting, and future content workflows without creating competing metadata implementations.

### 1.1 Mission

- Extract metadata from supported media formats using explicit, testable format/platform providers.
- Preserve original technical facts and distinguish them from normalized or derived values.
- Report missing, unsupported, malformed, conflicting, or partially available metadata explicitly.
- Avoid fabricated values: an unavailable property must remain unavailable, not be represented as a plausible guess.
- Provide stable, versionable C++20 contracts to consumers.
- Support bounded, cancellable, observable batch processing without owning the batch scheduler.
- Keep extraction deterministic where the input and provider behavior are deterministic.
- Protect the editor and runtime from malformed, oversized, hostile, or resource-exhausting media.
- Remain extensible to new formats and platform backends without changing consumer code unnecessarily.

### 1.2 What success means

A consumer should be able to submit a permitted asset source and receive:
1. a clear detection result;
2. a structured metadata document;
3. field-level availability and provenance;
4. warnings and errors that explain incomplete extraction;
5. provider and schema version information;
6. resource and timing diagnostics where requested.

The consumer must not need to know whether the metadata came from WIC, Media Foundation, a future parser, or another approved provider.

---

## 2. Current repository baseline — verified observations

This section records only facts visible in the inspected repository files. It is not a claim that a complete build or runtime audit was performed.

### 2.1 Existing files and responsibilities

| Existing path | Observed responsibility | Observed status |
|---|---|---|
| `include/GPlatform/Project/MediaMetadata.hpp` | Declares `MediaStreamMetadata` and `AssetMetadata` value types | Present |
| `include/GPlatform/Project/MediaMetadataExtractor.hpp` | Declares `ExtractAssetMetadata(path, AssetType, AssetMetadata&)` | Present |
| `src/MediaMetadataExtractor.cpp` | Implements WIC image extraction and Media Foundation audio/video probing | Present |
| `README.md` | Describes ownership, supported extraction path, layout and Level 2 boundaries | Present |
| `ARCHITECTURE_FILE_MAP.md` | Maps the current public types, API, implementation and build registration | Present |
| `CHANGELOG.md` | Records the 2026-12-16 ownership migration | Present |

The module's README identifies WIC as the image metadata backend and Media Foundation as the audio/video metadata backend. The implementation source confirms those API families are used.

### 2.2 Existing metadata model

The current `MediaStreamMetadata` contains:
- stream index;
- major media type;
- codec name;
- width and height;
- frame-rate numerator and denominator;
- sample rate;
- channel count;
- bits per sample.

The current `AssetMetadata` contains:
- duration in 100-nanosecond units;
- primary width and height;
- primary frame-rate rational;
- primary audio sample rate, channel count and sample precision;
- video and audio codec strings;
- a SHA-256 string field;
- string key/value metadata tags;
- stream metadata collection;
- image/media availability flags.

The current contract comment says zero or empty means unavailable and that values are not estimated when a decoder does not expose them.

### 2.3 Existing extraction behavior

**Images**
- Creates a WIC imaging factory.
- Opens a WIC decoder from a file path.
- Reads the first frame and its dimensions.
- Enumerates metadata query names, with a maximum of 4096 enumerated entries.
- Converts query values to strings and stores non-empty values subject to a per-value size check.
- Attempts to read an ICC profile and stores its bytes as hexadecimal text, with a 4 MiB source-profile limit.
- Sets `imageMetadataAvailable` after successful frame/dimension extraction.

**Audio and video**
- Starts Media Foundation and creates a source reader.
- Attempts to obtain a presentation descriptor and stream count.
- Enumerates stream media types and records major type, subtype/codec, video dimensions, frame-rate rational, audio sample rate, channels and sample precision when exposed.
- Reads presentation duration when available.
- Reads first video and first audio stream properties into the primary convenience fields.
- Uses empty/zero fields when a queried value is not available.

**Platform**
- The implementation includes Windows, WIC and Media Foundation headers and is currently Windows-specific.
- The repository root README describes GPlatform as a native Windows x64 C++20/Win32/CMake editor foundation.
- The root build has Windows/MSVC requirements for the full editor/runtime.

### 2.4 Existing ownership and integration

The inspected Level 2 README states:
- MediaMetadataExtraction is the sole owner of media metadata value types and extraction implementation.
- Asset Registry owns asset identity, indexing, persistence and metadata association.
- Media Library owns project file operations and asynchronous thumbnail/waveform processing.
- Neither Asset Registry nor Media Library should contain a second metadata extraction implementation.

The Asset Registry public header currently includes `GPlatform/Project/MediaMetadata.hpp`, and its `AssetRecord` embeds an `AssetMetadata` value. It also exposes asset scanning, lookup, query, duplicate lookup by SHA-256, and byte loading.

The inspected `src/CMakeLists.txt` invokes `add_subdirectory(.../MediaMetadataExtraction)`, links its build subdirectory into the runtime composition, and installs the module's public `include/GPlatform/` directory. This confirms intended runtime integration at the parent CMake level.

### 2.5 Important verification boundary

The inspected paths include a reference to the module-level `CMakeLists.txt`, but fetching that exact path from the current `main` snapshot returned 404. Therefore, its presence and contents are not verified by this audit. The parent build's `add_subdirectory` call requires that file (or an equivalent supported CMake entry point) to exist. Treat this as a blocking build-integration item until the actual path is verified and the configure/build is performed.

No build, test suite, Windows runtime execution, sample-media validation, performance benchmark, or security test is claimed in this document.

---

## 3. Gap analysis

The table distinguishes confirmed observations from recommended work. A missing feature in this table means it was not found in the inspected public model/implementation, not proof that no related code exists anywhere else in the repository.

| Area | Current observation | Gap / required action | Priority |
|---|---|---|---|
| Module build boundary | Parent CMake calls module `add_subdirectory`; exact module CMake file was not retrievable | Verify/add module-owned CMake target, dependencies, aliases, install and test integration | P0 |
| Public result contract | Boolean + mutable output object | Replace with typed result/status, diagnostics, provenance and cancellation-aware options | P0 |
| Error model | Failures generally collapse into false/empty fields | Add structured error codes, warnings, per-provider and per-field status | P0 |
| Input safety | Path-based opening and some local bounds exist | Add file size, extension/signature mismatch, path policy, timeouts, aggregate metadata limits and hostile-file tests | P0 |
| Metadata provenance | Values are stored without source attribution | Track provider, source tag/stream, confidence class, schema/provider version and extraction time | P1 |
| Typed tags | Tags are string pairs | Preserve typed values, raw representation, namespace and normalized representation | P1 |
| Image coverage | First WIC frame and dimensions/tags/ICC | Multi-frame inventory, orientation, color properties, EXIF/IPTC/XMP normalization and format coverage tests | P1 |
| Video coverage | Duration, codecs, stream basics, dimensions and frame rate | Bitrate, pixel format, color primaries/transfer/matrix/range, aspect ratios, rotation, time base, language, stream disposition, HDR metadata | P1 |
| Audio coverage | Codec, sample rate, channels, bits per sample | Bitrate, channel layout, sample format, duration per stream, language, tags, loudness only as a separate analysis capability | P1 |
| Documents | No document provider in the inspected implementation | PDF and office-document metadata providers with strict parser isolation and format-specific tests | P2 |
| 3D and interchange assets | No model/scene metadata provider in this module | Define metadata-only integration with existing importers (e.g. Assimp); do not duplicate geometry import | P2 |
| Hashing | SHA-256 field exists in model | Define ownership and evidence: Registry or dedicated content-identity service computes it; extractor must not imply it was computed when empty | P0 |
| Stream identity | Numeric stream index | Add stable per-source stream descriptors, stream kind, language, role, codec parameters and source index mapping | P1 |
| Normalization | No explicit normalization layer | Add canonical units, rational handling, timestamp normalization, color-space vocabulary and tag mapping | P1 |
| Batch extraction | Single-file public function | Add batch facade only if required, using Level 1 job/cancellation contracts; do not own a second scheduler | P2 |
| Incremental cache | No cache contract visible | Add cache keyed by verified content identity + provider/schema version; invalidate on content/provider changes | P2 |
| Observability | No structured diagnostics contract visible | Add counters, durations, provider outcomes, cache statistics and safe logging | P1 |
| Testing | No module-owned test files were verified in the inspected paths | Add deterministic unit, integration, fixture, fuzz, malformed-file, regression and performance tests | P0 |
| Cross-platform | Current implementation is Windows API-specific | Keep Windows as the supported baseline; design provider interfaces so other backends can be added without promising unsupported platforms | P2 |
| API compatibility | No explicit schema/API version in current model | Add schema versioning and documented compatibility policy | P1 |
| Documentation | README, file map and changelog exist | Add this architecture plan, format support matrix, API contract and operational/security guides | P1 |

---

## 4. Target architecture

Use a layered, provider-based design. The public contract must not expose WIC, Media Foundation, COM interfaces, decoder-specific objects, or third-party parser types.

### 4.1 Logical data flow

```text
Consumer (Asset Registry / Import Pipeline / Content Browser / Media Tools)
        |
        v
MediaMetadataExtractor public facade
        |
        +--> Input policy and source validation
        |
        +--> Media type / container detection
        |
        +--> Provider selection and capability negotiation
        |       |
        |       +--> Image provider (WIC initially)
        |       +--> Audio/video provider (Media Foundation initially)
        |       +--> Future document provider
        |       +--> Future 3D/interchange metadata adapter
        |
        +--> Raw metadata collection
        |
        +--> Typed parsing and normalization
        |
        +--> Validation / conflict detection / provenance
        |
        +--> Metadata result + diagnostics
        |
        v
Consumer-owned association, persistence, indexing and workflows
```

### 4.2 Architectural layers

1. **Public API layer** — stable request, options, result, status, diagnostics and metadata models.
2. **Input boundary** — path/source validation, size policy, file identity snapshot and safe open policy.
3. **Detection layer** — content-signature and container detection; extension is a hint, not proof.
4. **Provider registry** — selects an available provider based on detected content and capabilities.
5. **Provider adapters** — WIC, Media Foundation and future isolated format parsers.
6. **Raw metadata layer** — preserves source values and namespaces before normalization.
7. **Normalization layer** — maps raw fields to canonical typed fields and units.
8. **Validation layer** — checks ranges, rational denominators, dimensions, timestamps, tag limits and contradictory values.
9. **Provenance/diagnostics layer** — explains where every reported field came from and why fields are missing.
10. **Optional cache/batch facade** — uses content identity and Level 1 scheduling facilities; it does not own asset persistence or a separate job system.

### 4.3 Dependency rules

- MediaMetadataExtraction is a Level 2 system and may consume Level 1 contracts and documented acyclic Level 2 contracts only.
- It must not depend on Level 3 or higher.
- It must not depend on Asset Registry for its core extraction implementation. The current API's use of `AssetType` from `AssetRegistry.hpp` couples the extractor to the registry. Replace this with a module-owned `MediaKind`/detected-type contract or a neutral request type; let Asset Registry map its asset type to the extractor request.
- Asset Registry may depend on MediaMetadataExtraction's public metadata contract.
- MediaMetadataExtraction must not persist registry records, assign asset IDs, scan project libraries, or manage project files.
- Media Library/Content Browser may request extraction through the public API but must not duplicate provider code.
- Higher-level systems integrate through public contracts and host composition; no upward dependency is allowed.
- No circular CMake target or header dependency is permitted.

---

## 5. Recommended public API and data model

The following is a target design, not code currently present. Exact naming may be adapted to repository conventions while preserving semantics.

### 5.1 Request

A request should contain:
- source path or an approved read-only source abstraction;
- optional declared media kind (a hint only);
- extraction profile (Fast, Standard, Thorough);
- requested metadata categories;
- maximum input bytes;
- maximum metadata bytes and tag count;
- maximum extraction duration;
- whether embedded profiles/blobs may be retained;
- cancellation token;
- optional content identity supplied by a trusted caller;
- provider allow/deny policy where required.

The extractor should not accept arbitrary command strings or invoke a shell.

### 5.2 Result

Prefer a value-returning result over a Boolean plus mutable output:

- `MetadataExtractionResult`
  - outcome: Success, Partial, Unsupported, InvalidInput, Cancelled, TimedOut, Failed;
  - `AssetMetadata`;
  - diagnostics collection;
  - detected media/container kind;
  - provider identity/version;
  - metadata schema version;
  - elapsed time and bounded resource metrics.

A successful extraction may be partial. A malformed file should not be reported as successful merely because one field was readable.

### 5.3 Field status and provenance

Every important normalized field should be traceable to:
- source provider;
- source namespace/tag/stream index;
- original raw value (when safe and useful);
- normalized value;
- unit;
- status: Present, Missing, Unsupported, Invalid, Conflicting, Truncated, Redacted;
- normalization rule/version.

Do not encode unavailable, invalid and unsupported as the same zero value. Preserve compatibility convenience fields only as derived views.

### 5.4 Typed metadata categories

**Common**
- detected format/container and MIME type;
- file size (if requested and sourced from the filesystem);
- duration with exact rational/time-base semantics where applicable;
- creation/modification timestamps with timezone/offset provenance;
- embedded title, creator, description, rights, keywords and software;
- content identity only when actually computed by its designated owner.

**Image**
- width, height, frame count, orientation;
- pixel/color model, bit depth, channel count and alpha;
- DPI/resolution where present;
- EXIF, IPTC and XMP namespaces;
- ICC profile descriptor and optionally bounded profile bytes;
- animation/frame timing for supported animated formats;
- color primaries/transfer characteristics where available.

**Video**
- container duration and per-stream duration;
- stream inventory and stable source indices;
- codec, profile, level and codec configuration summary;
- width/height, sample/display aspect ratio;
- frame rate as numerator/denominator, average and nominal values when distinct;
- pixel format, bit depth, chroma subsampling;
- bitrate where actually exposed;
- rotation/display transform;
- color primaries, transfer, matrix and range;
- HDR static/dynamic metadata where parser/provider exposes it;
- language, title, default/forced disposition and time base when available.

**Audio**
- codec/profile, sample format and bit depth;
- sample rate and channel layout (not channel count alone);
- bitrate where available;
- per-stream duration and time base;
- language/title/disposition and embedded tags;
- optional loudness analysis must be a separate explicitly requested analysis, not metadata extraction by implication.

**Documents (future provider)**
- PDF title/author/subject/keywords/creator/producer/creation dates/page count;
- office document core properties and format version;
- embedded content and active content must never be executed during metadata inspection.

**3D/interchange assets (future adapter)**
- container/format/version;
- scene, node, mesh, material, animation and skin counts;
- coordinate system and units if reliably represented;
- texture references and dependency inventory;
- importer/provider provenance.
This is metadata-only. Geometry import, mesh conversion and material construction remain owned by the relevant importer/content systems.

### 5.5 Rational and time correctness

- Preserve frame rates and aspect ratios as numerator/denominator pairs.
- Reject zero denominators and overflow before conversion.
- Do not silently convert variable frame rate into a single exact constant.
- Keep source timestamps and normalized UTC/offset interpretation separately.
- Distinguish container duration from stream duration.
- Never round away precision in the authoritative representation.

---

## 6. Provider design

### 6.1 Provider contract

Each provider should:
- declare supported content kinds, containers and capabilities;
- accept a bounded request and cancellation context;
- return raw typed fields plus provider diagnostics;
- never mutate the source file;
- avoid global mutable state;
- release platform resources on every exit path;
- obey memory, metadata-size and time budgets;
- distinguish unsupported content from corrupt input and provider failure;
- be independently unit/integration testable.

### 6.2 Initial Windows providers

**WIC Image Provider**
- Retain WIC as the initial Windows image backend.
- Enumerate supported decoder/container capabilities rather than assuming every extension is supported.
- Add explicit multi-frame policy and tests.
- Preserve EXIF orientation as metadata and expose normalized display dimensions separately if needed.
- Preserve typed tag values and namespaces; do not flatten all data to strings.
- Bound tag count, per-tag size and aggregate metadata size.
- Treat ICC profile bytes as binary data, not an unbounded hexadecimal string in the main result.

**Media Foundation Audio/Video Provider**
- Retain Media Foundation for the current Windows baseline.
- Verify stream-index mapping against the presentation descriptor and source-reader semantics.
- Record provider limitations and missing attributes.
- Add per-stream duration/bitrate/color/format metadata where the API exposes them.
- Make MF startup/shutdown and COM apartment behavior safe under concurrent extraction.
- Avoid repeatedly starting/stopping global platform services in a way that creates contention; use a tested lifecycle strategy.
- Ensure every COM/MF object is released deterministically.

### 6.3 Future provider expansion

Add providers only with real implementation and fixture coverage. Candidate additions:
- FFmpeg-backed audio/video metadata provider for broader container/codec coverage, subject to licensing, packaging, and security review;
- ExifTool or a dedicated parser adapter for rich EXIF/IPTC/XMP support, subject to deployment and licensing review;
- PDF/document metadata parser;
- glTF/GLB and other 3D metadata adapter using existing importer contracts;
- platform-specific providers only when the platform is actually supported and tested.

A provider name in a registry or README is not proof of support. A format is supported only when detection, extraction, error behavior and fixtures pass the acceptance suite.

---

## 7. Proposed module file map

Keep all authoritative implementation and documentation owned by this system inside this directory.

```text
MediaMetadataExtraction/
├── CMakeLists.txt
├── README.md
├── CHANGELOG.md
├── ARCHITECTURE_FILE_MAP.md
├── SYSTEM_ARCHITECTURE_AND_ROADMAP.md
├── FORMAT_SUPPORT_MATRIX.md
├── API_CONTRACT.md
├── SECURITY_AND_RESOURCE_LIMITS.md
├── include/
│   └── GPlatform/Project/MediaMetadata/
│       ├── MetadataTypes.hpp
│       ├── MetadataRequest.hpp
│       ├── MetadataResult.hpp
│       ├── MetadataDiagnostics.hpp
│       ├── MetadataProvenance.hpp
│       ├── MetadataExtractor.hpp
│       ├── MetadataProvider.hpp
│       ├── MetadataCapabilities.hpp
│       └── MetadataSchemaVersion.hpp
├── src/
│   ├── MetadataExtractor.cpp
│   ├── MetadataDetection.cpp
│   ├── MetadataNormalization.cpp
│   ├── MetadataValidation.cpp
│   ├── MetadataProvenance.cpp
│   ├── MetadataDiagnostics.cpp
│   ├── MetadataProviderRegistry.cpp
│   ├── MetadataResourcePolicy.cpp
│   └── providers/
│       ├── windows/
│       │   ├── WicImageMetadataProvider.cpp
│       │   ├── MediaFoundationMetadataProvider.cpp
│       │   ├── ComApartmentScope.cpp
│       │   └── MediaFoundationRuntimeScope.cpp
│       ├── documents/
│       │   └── [future real provider]
│       └── interchange/
│           └── [future real provider]
├── tests/
│   ├── unit/
│   │   ├── MetadataNormalizationTests.cpp
│   │   ├── MetadataValidationTests.cpp
│   │   ├── MetadataProvenanceTests.cpp
│   │   └── MetadataResultTests.cpp
│   ├── integration/
│   │   ├── WicImageMetadataProviderTests.cpp
│   │   ├── MediaFoundationMetadataProviderTests.cpp
│   │   └── MetadataExtractorIntegrationTests.cpp
│   ├── security/
│   │   ├── MalformedMediaTests.cpp
│   │   ├── MetadataResourceLimitTests.cpp
│   │   └── PathAndInputPolicyTests.cpp
│   ├── fixtures/
│   │   ├── images/
│   │   ├── audio/
│   │   ├── video/
│   │   ├── documents/
│   │   └── expected/
│   └── performance/
│       └── MetadataExtractionBenchmarks.cpp
└── docs/
    ├── PROVIDER_AUTHORING.md
    ├── METADATA_SCHEMA.md
    └── TROUBLESHOOTING.md
```

**Important:** bracketed future provider entries are placeholders in this plan, not files to create as empty stubs. Add a file only when its implementation is real and integrated. If the repository prefers fewer files, combine closely related implementation units without weakening the ownership boundaries.

### 7.1 Build target expectations

The module should expose a namespaced target such as `GPlatformMediaMetadataExtraction` and alias `GPlatform::MediaMetadataExtraction`.

The target should:
- own its source files and public include directory;
- link only required platform libraries and lower-level dependencies;
- expose no private platform headers through public headers;
- register tests only under the repository's test option;
- install public headers from the canonical module directory;
- avoid compiling the same implementation again through `GPlatformRuntime`;
- keep provider-specific dependencies private unless a public ABI truly requires them.

The module CMake file is a P0 item because the inspected parent `src/CMakeLists.txt` calls `add_subdirectory` for this path.

---

## 8. Extraction lifecycle

The target single-file lifecycle is:

1. **Request validation** — validate request options, path policy, cancellation and configured limits.
2. **Source snapshot** — obtain safe file facts and detect changes during processing where relevant.
3. **Content detection** — inspect signatures/container structure; extension is advisory only.
4. **Provider negotiation** — select a provider that declares support for the detected content and requested fields.
5. **Bounded extraction** — parse only permitted metadata; do not decode full media frames unless a separately approved capability requires it.
6. **Raw capture** — retain raw typed values and source namespaces within resource limits.
7. **Normalization** — map to canonical units and vocabulary without discarding original values.
8. **Validation** — reject impossible/overflowing values and flag contradictions.
9. **Provenance assembly** — associate each reported field with its source and provider.
10. **Result finalization** — Success/Partial/Unsupported/Invalid/Cancelled/TimedOut/Failed plus diagnostics.
11. **Consumer handoff** — return immutable/value-owned data; consumer decides persistence, indexing and UI.
12. **Observability** — emit safe diagnostic events without logging private metadata values or sensitive paths by default.

A failure on one stream should not erase valid results from unrelated streams. The overall result should be Partial when the contract permits useful partial data and diagnostics explain the failure.

---

## 9. Performance and scalability

- Metadata probing must not decode or transcode the complete media payload by default.
- Prefer metadata/header reads and decoder APIs designed for inspection.
- Apply bounded concurrency through the Level 1 Job System or caller-owned scheduler; do not create an independent global thread pool.
- Support cancellation at provider boundaries and during loops over tags/streams.
- Use immutable results and avoid shared mutable provider state.
- Apply configurable limits for file bytes, tag count, tag size, aggregate metadata bytes, frame/stream count, profile bytes and wall-clock time.
- Cache only when a trustworthy content identity is available. Include provider version and metadata schema version in cache keys.
- Never trust modification time alone as a content identity.
- Do not store huge binary metadata blobs in the normal metadata record. Use bounded side storage or omit them with an explicit status.
- Benchmark cold and warm extraction, large collections, high stream counts, malformed inputs and cache hit/miss behavior.
- Track p50/p95/p99 latency, peak memory, provider failure rates and cancellation latency.

---

## 10. Security and robustness

Treat every media file as untrusted input, including files with trusted extensions and files inside a project.

Required controls:
- content-based detection and extension mismatch reporting;
- bounded file reads and bounded parser output;
- bounded recursion/depth for container structures;
- overflow-safe arithmetic for dimensions, durations, rates and byte counts;
- strict validation of rational denominators and enum values;
- no shell execution, script execution, macro execution or automatic external resource fetching;
- no writes to source media;
- path policy and symlink/reparse-point handling delegated to approved file-access policy;
- safe handling of malformed Unicode and invalid tag encodings;
- provider timeouts/cancellation and recoverable per-file failures;
- no sensitive metadata values in normal logs;
- optional redaction of GPS, personal names, device identifiers and other privacy-sensitive fields for display/export consumers;
- fuzzing and regression fixtures for parser boundaries;
- deterministic resource cleanup on all failure paths.

Do not treat a successful decoder object creation as proof that all metadata is trustworthy. Validate the resulting fields independently.

---

## 11. Testing and quality gates

### 11.1 Unit tests
- default/empty result semantics;
- typed values and serialization compatibility;
- rational arithmetic and denominator validation;
- time-base and timestamp conversion;
- normalization mappings;
- field provenance and status transitions;
- conflict resolution rules;
- metadata size and count limits;
- cancellation and timeout result semantics.

### 11.2 Provider integration tests
Use small redistributable fixtures with documented expected results:
- JPEG, PNG, TIFF, BMP and supported WIC formats;
- multi-frame image samples where supported;
- WAV, MP3, AAC/M4A and other explicitly supported audio samples;
- MP4/MOV/WMV and other explicitly supported video containers;
- files with multiple audio/video streams;
- variable frame-rate samples;
- rotated video and files with color/HDR metadata;
- files with missing tags and unusual but valid metadata.

Each fixture should record the expected provider, expected fields, known unavailable fields and acceptable platform variation.

### 11.3 Negative and security tests
- zero-byte file;
- random bytes with media extension;
- valid signature with truncated payload;
- corrupted container index/header;
- huge tag count and huge tag values;
- malformed strings and invalid encodings;
- invalid dimensions and arithmetic overflow;
- zero frame-rate denominator;
- excessive stream/frame counts;
- invalid or oversized ICC profile;
- file changed during extraction;
- unreadable file and permission failure;
- cancellation during provider enumeration;
- timeout and provider failure;
- path traversal/symlink/reparse-point policy tests.

### 11.4 Regression and compatibility
- golden metadata fixtures for each provider version;
- schema migration tests;
- public API compile tests for Asset Registry and Import Pipeline consumers;
- tests proving no duplicate extractor implementation remains in other modules;
- tests proving one file failure does not abort an entire batch;
- install/consumer test for public headers and exported target.

### 11.5 Performance tests
Set measurable baselines only after collecting real data on declared hardware and fixture sets. Avoid invented throughput targets. Record:
- files/second by media category;
- latency percentiles;
- peak working set;
- cancellation response;
- cache hit/miss costs;
- scaling under bounded concurrency.

---

## 12. Integration contracts with GPlatform

| Consumer | Permitted interaction | Must remain owned by consumer |
|---|---|---|
| AssetRegistry (Level 2) | Requests metadata and stores returned metadata with an asset record | Asset GUID/ID, indexing, persistence, duplicate grouping, project association |
| AssetImportPipeline (Level 2) | Requests metadata during import validation/enrichment | Import orchestration, conversion, destination creation, import transaction |
| AsyncMediaProcessing (Level 2) | Uses metadata as input for thumbnail/waveform scheduling decisions | Async task lifecycle, thumbnail/waveform generation, caches for derived media |
| Media Library / Content Browser | Displays and filters returned metadata | File operations, UI state, project browsing |
| Level 8 Video Editing | Reads technical stream metadata through a public contract | Timeline, decoding, editing, playback, rendering and export |
| Level 7 Audio | Reads audio stream metadata through a public contract | Audio engine, DSP, playback and workstation state |
| Level 4/5 content and rendering systems | Consume model/texture metadata when available | Import, geometry, materials, GPU resources and rendering |

### 12.1 Critical SHA-256 ownership rule

The current `AssetMetadata` has a `sha256` field and Asset Registry exposes duplicate lookup by SHA-256. The architecture must define one authoritative content-hash owner. Recommended: Asset Registry or a lower-level content-identity service computes and verifies the digest; MediaMetadataExtraction reports it only when a trusted caller supplies it or a separately approved hashing capability actually computes it. Never populate the field with an unverified value or make consumers infer that a hash was calculated merely because the field exists.

### 12.2 No hidden side effects

Extraction must not:
- rename, move, rewrite, repair or delete source files;
- persist asset records;
- create thumbnails or waveforms;
- mutate project manifests;
- start UI operations;
- update unrelated editor state.

---

## 13. Implementation roadmap

### Phase 0 — Build and ownership correctness (P0)
- Verify the exact module directory and its contents on `main`.
- Add/fix the module-owned `CMakeLists.txt` required by the parent `add_subdirectory`.
- Ensure the target owns the extractor source and public headers exactly once.
- Resolve the extractor-to-AssetRegistry type dependency by introducing a neutral media-kind/request contract.
- Confirm Asset Registry consumes the public metadata model without duplicate definitions.
- Confirm installation and include paths.
- Add a focused module build/test target.

**Exit criteria:** CMake configuration succeeds on the supported Windows/MSVC toolchain; target ownership is unambiguous; no duplicate source compilation or circular dependency exists.

### Phase 1 — Contract and correctness (P0/P1)
- Introduce typed request/result/status/diagnostics.
- Preserve compatibility adapter for current callers during migration.
- Add provenance and field-level status.
- Add typed metadata values and normalization.
- Clarify hash ownership.
- Add unit tests for result semantics, rational/time correctness and validation.

**Exit criteria:** consumers can distinguish full, partial, unsupported, invalid, cancelled and failed outcomes without guessing from zero values.

### Phase 2 — Harden current WIC/MF providers (P1)
- Review COM and Media Foundation lifetime/concurrency behavior.
- Verify stream enumeration and index mapping.
- Add aggregate metadata limits and cancellation.
- Add per-stream fields and correct source provenance.
- Improve image orientation, multi-frame behavior and ICC handling.
- Add color/HDR, bitrate and format properties when genuinely available.
- Build a reproducible fixture corpus.

**Exit criteria:** all declared supported formats pass positive and negative provider tests; unsupported properties are explicitly reported.

### Phase 3 — Normalization and format coverage (P1/P2)
- Define the format support matrix.
- Add container/signature detection.
- Add EXIF/IPTC/XMP namespace mapping and typed values.
- Add document and 3D metadata providers only after dependency/licensing/security review.
- Add schema versioning and migration policy.

**Exit criteria:** every format marked supported has test fixtures, expected metadata and documented limitations.

### Phase 4 — Batch, cache and observability (P2)
- Add optional batch facade using Level 1 scheduling contracts.
- Add progress/cancellation semantics.
- Add cache keyed by content identity + provider/schema version.
- Add diagnostics and performance instrumentation.
- Define memory/concurrency budgets.

**Exit criteria:** large-library scans are bounded, cancellable, measurable and do not block the UI thread.

### Phase 5 — Production qualification (P0 release gate)
- Run full Windows/MSVC build and module tests.
- Run integration tests for Asset Registry, import pipeline and media processing.
- Run security/fuzz regression suite.
- Run performance benchmarks on declared hardware.
- Verify install/export consumer test.
- Review documentation against actual implementation.
- Publish a support matrix with verified formats and platform limitations.

**Exit criteria:** all release gates pass with recorded evidence. No feature is marked complete based only on a declaration, stub, UI element or successful compile of unrelated targets.

---

## 14. Definition of Done

A feature is complete only when all applicable conditions are true:

- implementation exists in the canonical module;
- public contract is documented;
- provider selection and consumer integration are real;
- errors and partial results are explicit;
- input/resource limits are enforced;
- tests cover success, failure and edge cases;
- CMake target and installation are integrated;
- no duplicate implementation exists elsewhere;
- compatibility impact on higher-level consumers is documented;
- build/test/runtime evidence is recorded accurately.

Use these status labels in future reports:

- **Implemented and verified** — code, integration and required verification evidence exist.
- **Implemented, verification pending** — code and integration exist, but required build/tests have not been run.
- **Partial** — only a subset of the behavior exists.
- **Planned** — architecture or work item only; no implementation claim.
- **Blocked** — an identified dependency or defect prevents completion.
- **Unsupported** — deliberately not supported by the current product/platform.

Never report “complete”, “production-ready”, “tested”, “working” or “integrated” without evidence matching the claim.

---

## 15. Immediate action list

1. **P0:** Verify and add the module-level `CMakeLists.txt` because parent `src/CMakeLists.txt` already calls `add_subdirectory` for this module.
2. **P0:** Inspect the current Asset Registry and module include dependencies; remove the extractor's dependency on the registry-owned `AssetType` by defining a neutral request/media-kind contract.
3. **P0:** Add module-owned tests and fixtures; no test files were verified in the inspected module paths.
4. **P0:** Establish typed extraction outcomes and structured diagnostics instead of a Boolean-only result.
5. **P0:** Define the authoritative SHA-256 owner and prevent unverified hash claims.
6. **P1:** Add provenance, field status, typed tags and normalization.
7. **P1:** Harden WIC/MF provider lifetimes, stream enumeration, bounds and cancellation.
8. **P1:** Publish a format support matrix based on verified fixtures.
9. **P2:** Add batch/cache/telemetry only through Level 1 and consumer-owned contracts.
10. **P2:** Expand document and 3D metadata only after implementation, dependency, licensing and security reviews.

---

## 16. Architectural decisions to preserve

- One authoritative implementation exists only in this module.
- The module extracts metadata; it does not own assets, projects, files, media decoding workflows, thumbnails, waveforms or UI.
- Platform APIs remain behind private provider adapters.
- The public contract is typed, versioned, provenance-aware and independent of provider implementation details.
- Unknown data remains unknown; no guessed metadata.
- A partial result is a first-class outcome.
- Every parser/provider operates under explicit resource limits.
- Batch processing uses Level 1 scheduling infrastructure and remains cancellable.
- Asset identity and SHA-256 ownership are explicit and singular.
- Level 2 contracts are consumed upward; no dependency on higher levels.
- Documentation and status reports must reflect verified reality, not intended architecture.

---

## 17. Repository governance and change constraints

This system's canonical home is:

`Levels/Level_2_Project_Asset_Content_Management/MediaMetadataExtraction/`

All system-owned source, public headers, tests, build files and documentation must remain under this directory. A consumer may include/link the public contract, but must not maintain a parallel authoritative extractor or metadata model.

For GPlatform repository changes:
- Official repository: `https://github.com/melissaslimane2020/GPlatform`.
- All commits and pushes must target `main` only.
- Do not create or switch to another branch.
- After a push, do not run, rerun, dispatch or otherwise trigger GitHub Actions/workflows. Workflow execution is reserved for the user.
- Do not claim a build, test, runtime check or visual verification unless it was actually performed.
- Keep implementation changes real and integrated; do not add fake stubs or placeholder files to make the architecture appear complete.

---

## 18. External technical references for implementation review

Use the official platform/API documentation and applicable media-format specifications during implementation:
- Microsoft Windows Imaging Component (WIC) documentation.
- Microsoft Media Foundation documentation, including Source Reader, media types and presentation descriptors.
- Microsoft COM initialization and apartment-threading documentation.
- EXIF, IPTC and XMP specifications for image metadata.
- ICC profile specification for embedded color profiles.
- ISO Base Media File Format / QuickTime, Matroska and RIFF/WAVE specifications where relevant.
- ID3 and FLAC metadata specifications for audio tags.
- PDF and OOXML core-properties specifications if document metadata is added.

These references are implementation inputs, not evidence that a format is already supported by GPlatform.

---

**End of architecture and roadmap document.**


## Stream metadata persistence update

The current persistence writer is index v7. It extends each stream record with average bitrate, channel mask, independent duration, color primaries, transfer function, YUV matrix, nominal range and HDR-transfer classification. The reader retains explicit v4/v5/v6 compatibility paths. Media Foundation stream duration is measured by consuming samples for the stream identifier returned by `IMFStreamDescriptor::GetStreamIdentifier`; missing or incomplete measurements remain zero and are represented as missing provenance rather than copied from the container duration.

The registry test fixture now covers four independent stream records (two audio and two video) and verifies that stream duration and audio/video properties remain attached to their originating stream through repeated serialization. This is a persistence-contract fixture, not a multi-track media container or a Media Foundation runtime test.
