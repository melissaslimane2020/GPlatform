#include "GPlatform/Project/AssetReferenceResolver.hpp"

#include <algorithm>
#include <cctype>
#include <system_error>
#include <array>
#include <limits>
#include <iterator>
#include <stdexcept>
#include <utility>
#include <Windows.h>
#include <bcrypt.h>

namespace GPlatform::Project
{
    namespace
    {
        bool SameReference(const AssetReference& left, const AssetReference& right) noexcept
        {
            return left.assetGuid == right.assetGuid &&
                left.expectedType == right.expectedType &&
                left.lastKnownRelativePath == right.lastKnownRelativePath &&
                left.contentSha256 == right.contentSha256 &&
                left.registryNamespace.projectId.value == right.registryNamespace.projectId.value;
        }

        bool SameReferences(const std::vector<AssetReference>& left,
            const std::vector<AssetReference>& right) noexcept
        {
            if (left.size() != right.size()) return false;
            for (std::size_t i = 0; i < left.size(); ++i)
                if (!SameReference(left[i], right[i])) return false;
            return true;
        }

        AssetReference MakeReboundReference(const AssetReference& before,
            const AssetReferenceResolution& resolution)
        {
            AssetReference after = before;
            after.assetGuid = resolution.asset.id;
            after.lastKnownRelativePath = resolution.asset.relativePath;
            after.registryNamespace = resolution.registryNamespace;
            if (const auto digest = NormalizeSha256(resolution.asset.metadata.sha256))
                after.contentSha256 = *digest;
            else
                after.contentSha256.clear();
            return after;
        }

        bool IsWithin(const std::filesystem::path& candidate,
            const std::filesystem::path& parent) noexcept
        {
            auto child = candidate.begin();
            auto base = parent.begin();
            for (; base != parent.end(); ++base, ++child)
            {
                if (child == candidate.end() || *child != *base) return false;
            }
            return true;
        }

        bool IsSafeRelative(const std::filesystem::path& path) noexcept
        {
            if (path.empty() || path.is_absolute() || path.has_root_name() || path.has_root_directory())
                return false;
            for (const auto& part : path)
                if (part == ".." || part == ".") return false;
            return true;
        }

        bool IsFinalHandlePathWithin(const std::filesystem::path& root,
            const std::filesystem::path& expectedPath, std::wstring finalPath) noexcept
        {
            try
            {
                if (finalPath.rfind(L"\\\\?\\UNC\\", 0) == 0)
                    finalPath = L"\\\\" + finalPath.substr(8);
                else if (finalPath.rfind(L"\\\\?\\", 0) == 0)
                    finalPath.erase(0, 4);

                auto rootText = root.lexically_normal().native();
                auto expectedText = expectedPath.lexically_normal().native();
                auto finalText = std::filesystem::path(finalPath).lexically_normal().native();
                while (rootText.size() > 1 && (rootText.back() == L'\\' || rootText.back() == L'/'))
                    rootText.pop_back();
                if (finalText.size() <= rootText.size() ||
                    rootText.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
                    return false;
                if (CompareStringOrdinal(finalText.data(), static_cast<int>(rootText.size()),
                    rootText.data(), static_cast<int>(rootText.size()), TRUE) != CSTR_EQUAL)
                    return false;
                if (finalText[rootText.size()] != L'\\' && finalText[rootText.size()] != L'/')
                    return false;
                return expectedText.size() == finalText.size() &&
                    CompareStringOrdinal(expectedText.data(), static_cast<int>(expectedText.size()),
                        finalText.data(), static_cast<int>(finalText.size()), TRUE) == CSTR_EQUAL;
            }
            catch (...) { return false; }
        }

        bool HasNoReparseComponents(const std::filesystem::path& projectRoot,
            const std::filesystem::path& relativePath) noexcept
        {
            try
            {
                HANDLE current = CreateFileW(projectRoot.c_str(), FILE_READ_ATTRIBUTES,
                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                    FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
                if (current == INVALID_HANDLE_VALUE) return false;

                FILE_ATTRIBUTE_TAG_INFO info{};
                bool safe = GetFileInformationByHandleEx(current, FileAttributeTagInfo, &info, sizeof(info)) &&
                    (info.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0 &&
                    (info.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                CloseHandle(current);
                if (!safe) return false;

                auto prefix = projectRoot;
                for (auto it = relativePath.begin(); it != relativePath.end(); ++it)
                {
                    prefix /= *it;
                    const bool finalComponent = std::next(it) == relativePath.end();
                    const DWORD flags = FILE_FLAG_OPEN_REPARSE_POINT |
                        (finalComponent ? 0 : FILE_FLAG_BACKUP_SEMANTICS);
                    HANDLE component = CreateFileW(prefix.c_str(), FILE_READ_ATTRIBUTES,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                        OPEN_EXISTING, flags, nullptr);
                    if (component == INVALID_HANDLE_VALUE) return false;
                    info = {};
                    safe = GetFileInformationByHandleEx(component, FileAttributeTagInfo, &info, sizeof(info)) &&
                        (info.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0;
                    if (!finalComponent)
                        safe = safe && (info.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                    else
                        safe = safe && (info.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
                    CloseHandle(component);
                    if (!safe) return false;
                }
                return true;
            }
            catch (...) { return false; }
        }

        std::optional<std::string> HashOpenHandle(HANDLE handle) noexcept
        {
            BCRYPT_ALG_HANDLE algorithm = nullptr;
            BCRYPT_HASH_HANDLE hash = nullptr;
            try
            {
                DWORD objectLength = 0, resultLength = 0;
                std::vector<UCHAR> object;
                std::array<UCHAR, 32> digest{};
                if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
                    return std::nullopt;
                if (BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH,
                    reinterpret_cast<PUCHAR>(&objectLength), sizeof(objectLength), &resultLength, 0) < 0 ||
                    objectLength == 0)
                {
                    BCryptCloseAlgorithmProvider(algorithm, 0);
                    return std::nullopt;
                }
                object.resize(objectLength);
                if (BCryptCreateHash(algorithm, &hash, object.data(), objectLength, nullptr, 0, 0) < 0)
                {
                    BCryptCloseAlgorithmProvider(algorithm, 0);
                    return std::nullopt;
                }

                LARGE_INTEGER zero{};
                if (!SetFilePointerEx(handle, zero, nullptr, FILE_BEGIN))
                    throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
                std::array<UCHAR, 256 * 1024> buffer{};
                for (;;)
                {
                    DWORD read = 0;
                    if (!ReadFile(handle, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr))
                        throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
                    if (read == 0) break;
                    if (BCryptHashData(hash, buffer.data(), read, 0) < 0)
                        throw std::runtime_error("BCryptHashData failed for the opened asset handle");
                }
                if (BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) < 0)
                    throw std::runtime_error("BCryptFinishHash failed for the opened asset handle");
                if (!SetFilePointerEx(handle, zero, nullptr, FILE_BEGIN))
                    throw std::system_error(static_cast<int>(GetLastError()), std::system_category());

                static constexpr char digits[] = "0123456789abcdef";
                std::string output(digest.size() * 2, '0');
                for (std::size_t i = 0; i < digest.size(); ++i)
                {
                    output[i * 2] = digits[digest[i] >> 4];
                    output[i * 2 + 1] = digits[digest[i] & 0x0f];
                }
                BCryptDestroyHash(hash);
                BCryptCloseAlgorithmProvider(algorithm, 0);
                return output;
            }
            catch (...)
            {
                if (hash) BCryptDestroyHash(hash);
                if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
                LARGE_INTEGER zero{};
                (void)SetFilePointerEx(handle, zero, nullptr, FILE_BEGIN);
                return std::nullopt;
            }
        }


        void PopulateResolutionDiagnostics(AssetReferenceResolution& result,
            const AssetReference& reference) noexcept
        {
            try
            {
                result.provenance.registryGeneration = result.registryGeneration;
                result.provenance.registryNamespace = result.registryNamespace;
                result.provenance.requestedGuid = reference.assetGuid;
                result.provenance.requestedRelativePath = reference.lastKnownRelativePath.generic_string();
                if (const auto digest = NormalizeSha256(reference.contentSha256))
                    result.provenance.requestedSha256 = *digest;
                else
                    result.provenance.requestedSha256 = reference.contentSha256;
                result.provenance.candidateCount = result.candidateCount;
                if (result.provenance.path == AssetResolutionPath::None &&
                    result.status != AssetReferenceStatus::Missing &&
                    result.status != AssetReferenceStatus::Ambiguous &&
                    result.status != AssetReferenceStatus::Cancelled)
                    result.provenance.path = AssetResolutionPath::Rejected;
                if (result.IsResolved())
                {
                    result.provenance.matchedGuid = result.asset.id;
                    result.provenance.matchedRelativePath = result.asset.relativePath.generic_string();
                    if (const auto digest = NormalizeSha256(result.asset.metadata.sha256))
                        result.provenance.matchedSha256 = *digest;
                }

                AssetResolutionDiagnostic diagnostic{};
                switch (result.status)
                {
                case AssetReferenceStatus::ResolvedByGuid:
                    diagnostic.code = AssetResolutionDiagnosticCode::ResolvedByGuid;
                    diagnostic.severity = AssetResolutionDiagnosticSeverity::Info;
                    diagnostic.message = "Resolved by persistent asset GUID.";
                    diagnostic.recoveryAction = "No recovery required.";
                    break;
                case AssetReferenceStatus::ResolvedByPath:
                    diagnostic.code = AssetResolutionDiagnosticCode::ResolvedByLegacyPath;
                    diagnostic.severity = AssetResolutionDiagnosticSeverity::Warning;
                    diagnostic.message = "Resolved through the legacy relative-path fallback.";
                    diagnostic.recoveryAction = "Rebind the reference to persist the current GUID and project namespace.";
                    break;
                case AssetReferenceStatus::RecoveredByContent:
                    diagnostic.code = AssetResolutionDiagnosticCode::RecoveredByContent;
                    diagnostic.severity = AssetResolutionDiagnosticSeverity::Warning;
                    diagnostic.message = "Recovered by a unique verified SHA-256 content match.";
                    diagnostic.recoveryAction = "Review the recovered asset and rebind the reference to its current GUID and path.";
                    break;
                case AssetReferenceStatus::Missing:
                    diagnostic.code = AssetResolutionDiagnosticCode::ReferenceMissing;
                    diagnostic.message = "No matching asset was found using the enabled resolution strategies.";
                    diagnostic.recoveryAction = "Restore the asset or provide a current GUID, safe path, or verified SHA-256 digest.";
                    break;
                case AssetReferenceStatus::Ambiguous:
                    diagnostic.code = AssetResolutionDiagnosticCode::MultipleContentCandidates;
                    diagnostic.message = "More than one safe asset matches the supplied content digest.";
                    diagnostic.recoveryAction = "Disambiguate the reference explicitly; do not automatically rebind.";
                    break;
                case AssetReferenceStatus::TypeMismatch:
                    diagnostic.code = AssetResolutionDiagnosticCode::ExpectedTypeMismatch;
                    diagnostic.message = "Matching identity evidence conflicts with the expected asset type.";
                    diagnostic.recoveryAction = "Verify the expected type or correct the reference; recovery across a GUID conflict requires explicit policy opt-in.";
                    break;
                case AssetReferenceStatus::ContentMismatch:
                    diagnostic.code = AssetResolutionDiagnosticCode::ContentIdentityMismatch;
                    diagnostic.message = "The asset identity was found, but its verified content digest differs.";
                    diagnostic.recoveryAction = "Treat the reference as stale or tampered; verify the intended asset before enabling migration recovery.";
                    break;
                case AssetReferenceStatus::UnsafePath:
                    diagnostic.code = AssetResolutionDiagnosticCode::UnsafeReferencePath;
                    diagnostic.message = "The reference path is unsafe or resolves outside the configured asset root.";
                    diagnostic.recoveryAction = "Use a normalized project-relative path inside the asset directory and remove reparse-point escapes.";
                    break;
                case AssetReferenceStatus::HashMalformed:
                    diagnostic.code = AssetResolutionDiagnosticCode::InvalidContentHash;
                    diagnostic.message = "The supplied SHA-256 value is not exactly 64 hexadecimal characters.";
                    diagnostic.recoveryAction = "Replace it with a valid SHA-256 digest or clear it only for an intentionally legacy reference.";
                    break;
                case AssetReferenceStatus::HashUnavailable:
                    diagnostic.code = AssetResolutionDiagnosticCode::RegistryContentHashUnavailable;
                    diagnostic.message = "The registry does not contain a usable SHA-256 digest for the candidate.";
                    diagnostic.recoveryAction = "Rescan the asset registry and verify that content hashing completed.";
                    break;
                case AssetReferenceStatus::InvalidRegistryContext:
                    diagnostic.code = AssetResolutionDiagnosticCode::InvalidRegistryContext;
                    diagnostic.message = "The resolver root or captured registry namespace is invalid.";
                    diagnostic.recoveryAction = "Configure an existing project root and asset directory, then scan the registry.";
                    break;
                case AssetReferenceStatus::IoError:
                    diagnostic.code = AssetResolutionDiagnosticCode::RegistryIoFailure;
                    diagnostic.message = "An I/O or unexpected processing failure prevented a reliable resolution decision.";
                    diagnostic.recoveryAction = "Inspect filesystem permissions and registry state, then retry.";
                    break;
                case AssetReferenceStatus::Cancelled:
                    diagnostic.code = AssetResolutionDiagnosticCode::OperationCancelled;
                    diagnostic.severity = AssetResolutionDiagnosticSeverity::Warning;
                    diagnostic.message = "Resolution was not attempted because the batch was cancelled.";
                    diagnostic.recoveryAction = "Retry the item in a new validation batch.";
                    break;
                case AssetReferenceStatus::NamespaceMismatch:
                    diagnostic.code = AssetResolutionDiagnosticCode::ProjectNamespaceMismatch;
                    diagnostic.message = "The reference belongs to a different project namespace or legacy namespaces are disallowed.";
                    diagnostic.recoveryAction = "Use the reference with its originating project or perform an explicit, reviewed migration.";
                    break;
                }
                result.diagnostics.clear();
                result.diagnostics.push_back(std::move(diagnostic));
            }
            catch (...)
            {
                result.diagnostics.clear();
            }
        }

        enum class AssetPathState { Safe, Missing, Unsafe, IoError };

        AssetPathState ClassifyAssetPath(const std::filesystem::path& relativePath,
            const std::filesystem::path& projectRoot,
            const std::filesystem::path& assetRoot) noexcept
        {
            try
            {
                if (!IsSafeRelative(relativePath)) return AssetPathState::Unsafe;
                std::error_code error;
                const auto candidate = std::filesystem::canonical(projectRoot / relativePath, error);
                if (error)
                    return error == std::errc::no_such_file_or_directory
                        ? AssetPathState::Missing : AssetPathState::IoError;
                if (!IsWithin(candidate, assetRoot)) return AssetPathState::Unsafe;
                const auto status = std::filesystem::status(candidate, error);
                if (error) return AssetPathState::IoError;
                return std::filesystem::is_regular_file(status)
                    ? AssetPathState::Safe : AssetPathState::Missing;
            }
            catch (...) { return AssetPathState::IoError; }
        }
    }

    std::optional<std::string> NormalizeSha256(std::string_view value) noexcept
    {
        try
        {
            if (value.size() != 64) return std::nullopt;
            std::string normalized;
            normalized.reserve(value.size());
            for (const unsigned char ch : value)
            {
                if (!std::isxdigit(ch)) return std::nullopt;
                normalized.push_back(static_cast<char>(std::tolower(ch)));
            }
            return normalized;
        }
        catch (...) { return std::nullopt; }
    }

    AssetReferenceResolver::AssetReferenceResolver(const AssetRegistry& registry,
        std::filesystem::path projectRoot, std::filesystem::path assetDirectory)
        : m_registry(registry)
    {
        try
        {
            if (!IsSafeRelative(assetDirectory)) return;
            std::error_code error;
            const auto absoluteRoot = std::filesystem::absolute(std::move(projectRoot), error);
            if (error) return;
            m_projectRoot = std::filesystem::canonical(absoluteRoot, error);
            if (error || !std::filesystem::is_directory(m_projectRoot, error) || error) return;

            m_assetRoot = std::filesystem::canonical(m_projectRoot / assetDirectory, error);
            if (error || !std::filesystem::is_directory(m_assetRoot, error) || error) return;
            if (!IsWithin(m_assetRoot, m_projectRoot)) return;
            m_contextValid = true;
        }
        catch (...) { m_contextValid = false; }
    }

    SecureAssetHandle::~SecureAssetHandle()
    {
        if (m_handle) CloseHandle(reinterpret_cast<HANDLE>(m_handle));
    }

    SecureAssetHandle::SecureAssetHandle(SecureAssetHandle&& other) noexcept
        : m_handle(std::exchange(other.m_handle, nullptr))
    {
    }

    SecureAssetHandle& SecureAssetHandle::operator=(SecureAssetHandle&& other) noexcept
    {
        if (this == &other) return *this;
        if (m_handle) CloseHandle(reinterpret_cast<HANDLE>(m_handle));
        m_handle = std::exchange(other.m_handle, nullptr);
        return *this;
    }

    bool SecureAssetHandle::ReadAll(std::vector<std::byte>& output,
        std::size_t maximumBytes) const noexcept
    {
        output.clear();
        if (!m_handle) return false;
        const auto handle = reinterpret_cast<HANDLE>(m_handle);
        LARGE_INTEGER size{};
        if (!GetFileSizeEx(handle, &size) || size.QuadPart < 0 ||
            static_cast<unsigned long long>(size.QuadPart) > maximumBytes ||
            static_cast<unsigned long long>(size.QuadPart) > output.max_size())
            return false;
        try
        {
            output.resize(static_cast<std::size_t>(size.QuadPart));
            LARGE_INTEGER zero{};
            if (!SetFilePointerEx(handle, zero, nullptr, FILE_BEGIN)) { output.clear(); return false; }
            std::size_t offset = 0;
            while (offset < output.size())
            {
                const auto remaining = output.size() - offset;
                const DWORD request = static_cast<DWORD>(std::min<std::size_t>(remaining, 1024 * 1024));
                DWORD read = 0;
                if (!ReadFile(handle, output.data() + offset, request, &read, nullptr) || read == 0)
                {
                    output.clear();
                    (void)SetFilePointerEx(handle, zero, nullptr, FILE_BEGIN);
                    return false;
                }
                offset += read;
            }
            return SetFilePointerEx(handle, zero, nullptr, FILE_BEGIN) != FALSE;
        }
        catch (...) { output.clear(); return false; }
    }

    bool AssetReferenceResolver::OpenResolvedAsset(const AssetReference& reference,
        SecureAssetHandle& output, AssetReferenceResolution* resolution,
        const ResolutionPolicy& policy) const noexcept
    {
        HANDLE handle = INVALID_HANDLE_VALUE;
        try
        {
            auto resolved = Resolve(reference, policy);
            const auto fail = [&](AssetReferenceStatus status)
            {
                if (handle != INVALID_HANDLE_VALUE)
                {
                    CloseHandle(handle);
                    handle = INVALID_HANDLE_VALUE;
                }
                resolved.status = status;
                PopulateResolutionDiagnostics(resolved, reference);
                if (resolution) *resolution = resolved;
                return false;
            };

            if (!resolved.IsResolved())
            {
                if (resolution) *resolution = resolved;
                return false;
            }

            const auto expectedDigest = NormalizeSha256(resolved.asset.metadata.sha256);
            if (!expectedDigest) return fail(AssetReferenceStatus::HashUnavailable);
            const auto absolutePath = m_projectRoot / resolved.asset.relativePath;
            std::error_code canonicalError;
            const auto expectedCanonicalPath = std::filesystem::canonical(absolutePath, canonicalError);
            if (canonicalError)
                return fail(AssetReferenceStatus::IoError);
            if (!IsWithin(expectedCanonicalPath, m_assetRoot) ||
                !HasNoReparseComponents(m_projectRoot, resolved.asset.relativePath))
                return fail(AssetReferenceStatus::UnsafePath);

            handle = CreateFileW(absolutePath.c_str(), GENERIC_READ, FILE_SHARE_READ,
                nullptr, OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN,
                nullptr);
            if (handle == INVALID_HANDLE_VALUE)
                return fail(AssetReferenceStatus::IoError);

            FILE_ATTRIBUTE_TAG_INFO attributes{};
            if (!GetFileInformationByHandleEx(handle, FileAttributeTagInfo, &attributes, sizeof(attributes)) ||
                (attributes.FileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) != 0 ||
                GetFileType(handle) != FILE_TYPE_DISK)
                return fail(AssetReferenceStatus::UnsafePath);

            std::wstring finalPath(32768, L'\\0');
            const DWORD finalLength = GetFinalPathNameByHandleW(handle, finalPath.data(),
                static_cast<DWORD>(finalPath.size()), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
            if (finalLength == 0 || finalLength >= finalPath.size())
                return fail(AssetReferenceStatus::IoError);
            finalPath.resize(finalLength);
            if (!IsFinalHandlePathWithin(m_assetRoot, expectedCanonicalPath, std::move(finalPath)))
                return fail(AssetReferenceStatus::UnsafePath);

            const auto actualDigest = HashOpenHandle(handle);
            if (!actualDigest) return fail(AssetReferenceStatus::IoError);
            if (*actualDigest != *expectedDigest)
                return fail(AssetReferenceStatus::ContentMismatch);

            // Copy the result before transferring handle ownership; if the caller's
            // result object throws during assignment, the local handle is still closed.
            if (resolution) *resolution = resolved;
            output = SecureAssetHandle(handle);
            handle = INVALID_HANDLE_VALUE;
            return true;
        }
        catch (...)
        {
            if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
            if (resolution)
            {
                AssetReferenceResolution failed{};
                failed.status = AssetReferenceStatus::IoError;
                PopulateResolutionDiagnostics(failed, reference);
                *resolution = std::move(failed);
            }
            return false;
        }
    }

    AssetReferenceResolution AssetReferenceResolver::Resolve(
        const AssetReference& reference, const ResolutionPolicy& policy) const noexcept
    {
        try
        {
            const auto snapshot = m_registry.CaptureSnapshot();
            if (!snapshot)
            {
                AssetReferenceResolution failed{};
                failed.status = AssetReferenceStatus::IoError;
                PopulateResolutionDiagnostics(failed, reference);
                return failed;
            }
            return ResolveAgainstSnapshot(reference, policy, *snapshot);
        }
        catch (...)
        {
            AssetReferenceResolution failed{};
            failed.status = AssetReferenceStatus::IoError;
            PopulateResolutionDiagnostics(failed, reference);
            return failed;
        }
    }

    AssetReferenceResolution AssetReferenceResolver::ResolveAgainstSnapshot(
        const AssetReference& reference, const ResolutionPolicy& policy,
        const AssetRegistrySnapshot& snapshot) const noexcept
    {
        AssetReferenceResolution result{};
        result.registryGeneration = snapshot.generation;
        const auto finalize = [&]() noexcept
        {
            PopulateResolutionDiagnostics(result, reference);
            return std::move(result);
        };
        try
        {
            result.registryNamespace = snapshot.registryNamespace;
            if (!m_contextValid)
            {
                result.status = AssetReferenceStatus::InvalidRegistryContext;
                return finalize();
            }

            if (!snapshot.registryNamespace.IsValid())
            {
                result.status = AssetReferenceStatus::InvalidRegistryContext;
                return finalize();
            }
            if (reference.registryNamespace.IsValid())
            {
                if (reference.registryNamespace != snapshot.registryNamespace)
                {
                    result.status = AssetReferenceStatus::NamespaceMismatch;
                    return finalize();
                }
            }
            else if (!reference.registryNamespace.projectId.value.empty() ||
                !policy.allowLegacyNamespace)
            {
                result.status = AssetReferenceStatus::NamespaceMismatch;
                return finalize();
            }

            std::optional<std::string> digest;
            if (!reference.contentSha256.empty())
            {
                digest = NormalizeSha256(reference.contentSha256);
                if (!digest)
                {
                    result.status = AssetReferenceStatus::HashMalformed;
                    return finalize();
                }
            }

            if (!reference.lastKnownRelativePath.empty() &&
                !IsSafeRelative(reference.lastKnownRelativePath))
            {
                result.status = AssetReferenceStatus::UnsafePath;
                return finalize();
            }

            bool guidConflict = false;
            AssetReferenceStatus guidConflictStatus = AssetReferenceStatus::Missing;
            if (!reference.assetGuid.empty())
            {
                result.provenance.attemptedPaths.push_back(AssetResolutionPath::Guid);
                if (const auto* byGuid = snapshot.FindById(reference.assetGuid))
                {
                    if (reference.expectedType != AssetType::Unknown &&
                        byGuid->type != reference.expectedType)
                    {
                        if (!policy.allowRecoveryAfterGuidConflict)
                        {
                            result.status = AssetReferenceStatus::TypeMismatch;
                            result.candidateCount = 1;
                            return finalize();
                        }
                        guidConflict = true;
                        guidConflictStatus = AssetReferenceStatus::TypeMismatch;
                    }
                    if (digest && !guidConflict)
                    {
                        const auto indexedDigest = NormalizeSha256(byGuid->metadata.sha256);
                        if (!indexedDigest)
                        {
                            result.status = AssetReferenceStatus::HashUnavailable;
                            result.candidateCount = 1;
                            return finalize();
                        }
                        if (*indexedDigest != *digest)
                        {
                            if (!policy.allowRecoveryAfterGuidConflict)
                            {
                                result.status = AssetReferenceStatus::ContentMismatch;
                                result.candidateCount = 1;
                                return finalize();
                            }
                            guidConflict = true;
                            guidConflictStatus = AssetReferenceStatus::ContentMismatch;
                        }
                    }

                    if (!guidConflict)
                    {
                        const auto pathState = ClassifyAssetPath(byGuid->relativePath, m_projectRoot, m_assetRoot);
                        if (pathState != AssetPathState::Safe)
                        {
                            result.status = pathState == AssetPathState::Unsafe ? AssetReferenceStatus::UnsafePath :
                                (pathState == AssetPathState::Missing ? AssetReferenceStatus::Missing : AssetReferenceStatus::IoError);
                            return finalize();
                        }
                        result.status = AssetReferenceStatus::ResolvedByGuid;
                        result.provenance.path = AssetResolutionPath::Guid;
                        result.asset = *byGuid;
                        result.candidateCount = 1;
                        return finalize();
                    }
                }
            }

            if (guidConflict && !digest)
            {
                result.status = guidConflictStatus;
                result.candidateCount = 1;
                return finalize();
            }

            if (!guidConflict && policy.allowLegacyPath && !reference.lastKnownRelativePath.empty())
            {
                result.provenance.attemptedPaths.push_back(AssetResolutionPath::LegacyPath);
                if (const auto* byPath = snapshot.FindByPath(reference.lastKnownRelativePath))
                {
                    if (reference.expectedType != AssetType::Unknown &&
                        byPath->type != reference.expectedType)
                    {
                        result.status = AssetReferenceStatus::TypeMismatch;
                        result.candidateCount = 1;
                        return finalize();
                    }
                    if (digest)
                    {
                        const auto indexedDigest = NormalizeSha256(byPath->metadata.sha256);
                        if (!indexedDigest)
                        {
                            result.status = AssetReferenceStatus::HashUnavailable;
                            result.candidateCount = 1;
                            return finalize();
                        }
                        if (*indexedDigest != *digest)
                        {
                            result.status = AssetReferenceStatus::ContentMismatch;
                            result.candidateCount = 1;
                            return finalize();
                        }
                    }
                    const auto pathState = ClassifyAssetPath(byPath->relativePath, m_projectRoot, m_assetRoot);
                    if (pathState != AssetPathState::Safe)
                    {
                        result.status = pathState == AssetPathState::Unsafe ? AssetReferenceStatus::UnsafePath :
                            (pathState == AssetPathState::Missing ? AssetReferenceStatus::Missing : AssetReferenceStatus::IoError);
                        return finalize();
                    }
                    result.status = AssetReferenceStatus::ResolvedByPath;
                    result.provenance.path = AssetResolutionPath::LegacyPath;
                    result.asset = *byPath;
                    result.candidateCount = 1;
                    return finalize();
                }
            }

            if (policy.allowContentRecovery && digest)
            {
                result.provenance.attemptedPaths.push_back(AssetResolutionPath::ContentSha256);
                bool typeMismatch = false;
                bool unsafeCandidate = false;
                bool ioFailure = false;
                if (const auto* indices = snapshot.FindBySha256(*digest))
                {
                    for (const auto index : *indices)
                    {
                        if (index >= snapshot.assets.size()) continue;
                        const auto& candidate = snapshot.assets[index];
                        if (reference.expectedType != AssetType::Unknown &&
                            candidate.type != reference.expectedType)
                        {
                            typeMismatch = true;
                            continue;
                        }
                        const auto pathState = ClassifyAssetPath(candidate.relativePath, m_projectRoot, m_assetRoot);
                        if (pathState == AssetPathState::Unsafe) { unsafeCandidate = true; continue; }
                        if (pathState == AssetPathState::IoError) { ioFailure = true; continue; }
                        if (pathState != AssetPathState::Safe) continue;
                        ++result.candidateCount;
                        if (result.candidateCount == 1) result.asset = candidate;
                    }
                }
                if (result.candidateCount == 1)
                {
                    result.status = AssetReferenceStatus::RecoveredByContent;
                    result.provenance.path = AssetResolutionPath::ContentSha256;
                    return finalize();
                }
                if (result.candidateCount > 1)
                {
                    result.status = AssetReferenceStatus::Ambiguous;
                    return finalize();
                }
                if (typeMismatch)
                {
                    result.status = AssetReferenceStatus::TypeMismatch;
                    return finalize();
                }
                if (unsafeCandidate)
                {
                    result.status = AssetReferenceStatus::UnsafePath;
                    return finalize();
                }
                if (ioFailure)
                {
                    result.status = AssetReferenceStatus::IoError;
                    return finalize();
                }
            }

            result.status = guidConflict ? guidConflictStatus : AssetReferenceStatus::Missing;
            return finalize();
        }
        catch (...)
        {
            result.status = AssetReferenceStatus::IoError;
            result.candidateCount = 0;
            return finalize();
        }
    }

    bool AssetReferenceResolver::ResolveAndRebind(AssetReference& reference,
        AssetReferenceResolution* resolution, const ResolutionPolicy& policy) const noexcept
    {
        try
        {
            // Resolution metadata is only a preflight. Pin and hash the exact file
            // object before changing the caller's durable identity, otherwise a file
            // modified since the last Registry scan could be rebound using stale bytes.
            SecureAssetHandle pinnedAsset;
            AssetReferenceResolution verified{};
            if (!OpenResolvedAsset(reference, pinnedAsset, &verified, policy))
            {
                if (resolution) *resolution = std::move(verified);
                return false;
            }

            const auto digest = NormalizeSha256(verified.asset.metadata.sha256);
            if (!digest)
            {
                verified.status = AssetReferenceStatus::HashUnavailable;
                PopulateResolutionDiagnostics(verified, reference);
                if (resolution) *resolution = std::move(verified);
                return false;
            }

            AssetReference updated = reference;
            updated.assetGuid = verified.asset.id;
            updated.lastKnownRelativePath = verified.asset.relativePath;
            updated.registryNamespace = verified.registryNamespace;
            updated.contentSha256 = *digest;

            // Keep the validated handle alive through the reference assignment so
            // Windows sharing rules prevent replacement/rename of the pinned object.
            reference = std::move(updated);
            if (resolution) *resolution = std::move(verified);
            return true;
        }
        catch (...) { return false; }
    }

    bool AssetReferenceResolver::BuildRebindPlan(
        const std::vector<AssetReference>& references, RebindPlan& plan,
        const ResolutionPolicy& policy, bool allowPartial) const noexcept
    {
        try
        {
            const auto snapshot = m_registry.CaptureSnapshot();
            if (!snapshot)
            {
                RebindPlan failed{};
                failed.status = RebindPlanStatus::InvalidSnapshot;
                plan = std::move(failed);
                return false;
            }

            RebindPlan candidate{};
            candidate.registryIdentity = &m_registry;
            candidate.registryGeneration = snapshot->generation;
            candidate.registryNamespace = snapshot->registryNamespace;
            candidate.sourceReferences = references;
            candidate.allowPartial = allowPartial;
            candidate.preview.reserve(references.size());
            candidate.entries.reserve(references.size());

            std::size_t unresolved = 0;
            for (std::size_t i = 0; i < references.size(); ++i)
            {
                auto resolution = ResolveAgainstSnapshot(references[i], policy, *snapshot);
                candidate.preview.push_back(resolution);
                if (!resolution.IsResolved())
                {
                    ++unresolved;
                    continue;
                }

                auto updated = MakeReboundReference(references[i], resolution);
                if (!SameReference(references[i], updated))
                {
                    RebindPlanEntry entry{};
                    entry.referenceIndex = i;
                    entry.before = references[i];
                    entry.after = std::move(updated);
                    entry.resolution = std::move(resolution);
                    candidate.entries.push_back(std::move(entry));
                }
            }

            if (unresolved != 0 && !allowPartial)
                candidate.status = RebindPlanStatus::UnresolvedReferences;
            else
                candidate.status = candidate.entries.empty()
                    ? RebindPlanStatus::NoChanges : RebindPlanStatus::Ready;

            plan = std::move(candidate);
            return true;
        }
        catch (...)
        {
            plan.status = RebindPlanStatus::InvalidSnapshot;
            return false;
        }
    }

    bool AssetReferenceResolver::ApplyRebindPlan(
        std::vector<AssetReference>& references, RebindPlan& plan) const noexcept
    {
        try
        {
            if (plan.applied || plan.status == RebindPlanStatus::Applied)
                return false;
            if (plan.status != RebindPlanStatus::Ready &&
                plan.status != RebindPlanStatus::NoChanges)
                return false;
            if (plan.preview.size() != plan.sourceReferences.size() ||
                (plan.status == RebindPlanStatus::Ready && plan.entries.empty()) ||
                (plan.status == RebindPlanStatus::NoChanges && !plan.entries.empty()))
                return false;

            std::size_t unresolved = 0;
            for (const auto& preview : plan.preview)
            {
                if (preview.registryGeneration != plan.registryGeneration ||
                    preview.registryNamespace != plan.registryNamespace)
                    return false;
                if (!preview.IsResolved()) ++unresolved;
            }
            if (unresolved != 0 && !plan.allowPartial)
                return false;

            const auto snapshot = m_registry.CaptureSnapshot();
            if (plan.registryIdentity != &m_registry || !snapshot ||
                snapshot->generation != plan.registryGeneration ||
                snapshot->registryNamespace != plan.registryNamespace)
            {
                plan.status = RebindPlanStatus::StaleRegistry;
                return false;
            }
            if (!SameReferences(references, plan.sourceReferences))
            {
                plan.status = RebindPlanStatus::StaleReferences;
                return false;
            }

            auto staged = references;
            // Retain every verified file handle until after the vector swap. This
            // closes the gap between checking content and committing its new identity.
            std::vector<SecureAssetHandle> pinnedAssets;
            pinnedAssets.reserve(plan.entries.size());
            std::size_t previousIndex = 0;
            bool firstEntry = true;
            for (const auto& entry : plan.entries)
            {
                if (entry.referenceIndex >= staged.size() ||
                    (!firstEntry && entry.referenceIndex <= previousIndex) ||
                    !SameReference(entry.before, plan.sourceReferences[entry.referenceIndex]) ||
                    !SameReference(staged[entry.referenceIndex], entry.before) ||
                    !entry.resolution.IsResolved() ||
                    entry.resolution.registryGeneration != plan.registryGeneration ||
                    entry.resolution.registryNamespace != plan.registryNamespace ||
                    !plan.preview[entry.referenceIndex].IsResolved() ||
                    plan.preview[entry.referenceIndex].asset.id != entry.resolution.asset.id)
                {
                    plan.status = RebindPlanStatus::StaleReferences;
                    return false;
                }
                const auto expectedAfter = MakeReboundReference(entry.before, entry.resolution);
                if (!SameReference(expectedAfter, entry.after))
                    return false;

                // A Registry generation does not change when a file is edited in
                // place. Re-open the planned identity through the secure adapter and
                // verify the live bytes against the captured digest before applying.
                AssetReference verificationReference{};
                verificationReference.assetGuid = entry.resolution.asset.id;
                verificationReference.expectedType = entry.resolution.asset.type;
                verificationReference.lastKnownRelativePath = entry.resolution.asset.relativePath;
                verificationReference.contentSha256 = entry.resolution.asset.metadata.sha256;
                verificationReference.registryNamespace = entry.resolution.registryNamespace;

                ResolutionPolicy verificationPolicy{};
                verificationPolicy.allowLegacyPath = false;
                verificationPolicy.allowContentRecovery = false;
                verificationPolicy.allowRecoveryAfterGuidConflict = false;
                verificationPolicy.allowLegacyNamespace = false;

                SecureAssetHandle pinnedAsset;
                AssetReferenceResolution verification{};
                if (!OpenResolvedAsset(verificationReference, pinnedAsset,
                    &verification, verificationPolicy) ||
                    verification.registryGeneration != plan.registryGeneration ||
                    verification.registryNamespace != plan.registryNamespace ||
                    verification.asset.id != entry.resolution.asset.id ||
                    verification.asset.relativePath != entry.resolution.asset.relativePath)
                {
                    plan.status = RebindPlanStatus::StaleAsset;
                    return false;
                }

                const auto expectedDigest = NormalizeSha256(entry.resolution.asset.metadata.sha256);
                const auto actualDigest = NormalizeSha256(verification.asset.metadata.sha256);
                if (!expectedDigest || !actualDigest || *expectedDigest != *actualDigest)
                {
                    plan.status = RebindPlanStatus::StaleAsset;
                    return false;
                }

                pinnedAssets.push_back(std::move(pinnedAsset));
                staged[entry.referenceIndex] = entry.after;
                previousIndex = entry.referenceIndex;
                firstEntry = false;
            }

            // Prepare the undo image before the no-throw swaps. No caller-visible
            // reference is changed if any allocation/copy above fails.
            auto appliedImage = staged;
            references.swap(staged);
            plan.appliedReferences.swap(appliedImage);
            plan.applied = true;
            plan.status = RebindPlanStatus::Applied;
            return true;
        }
        catch (...)
        {
            return false;
        }
    }

    bool AssetReferenceResolver::UndoRebindPlan(
        std::vector<AssetReference>& references, RebindPlan& plan) const noexcept
    {
        try
        {
            if (!plan.applied || plan.status != RebindPlanStatus::Applied ||
                !SameReferences(references, plan.appliedReferences))
                return false;

            auto restored = plan.sourceReferences;
            references.swap(restored);
            plan.applied = false;
            plan.status = RebindPlanStatus::Undone;
            return true;
        }
        catch (...)
        {
            return false;
        }
    }

    std::vector<AssetReferenceResolution> AssetReferenceResolver::Validate(
        const std::vector<AssetReference>& references, const ResolutionPolicy& policy) const
    {
        return Validate(references, policy, BatchValidationOptions{});
    }

    std::vector<AssetReferenceResolution> AssetReferenceResolver::Validate(
        const std::vector<AssetReference>& references, const ResolutionPolicy& policy,
        const BatchValidationOptions& options) const
    {
        std::vector<AssetReferenceResolution> results;
        results.reserve(references.size());
        const auto snapshot = m_registry.CaptureSnapshot();
        if (!snapshot)
        {
            results.resize(references.size());
            for (std::size_t i = 0; i < results.size(); ++i)
            {
                results[i].status = AssetReferenceStatus::IoError;
                PopulateResolutionDiagnostics(results[i], references[i]);
            }
            return results;
        }

        const auto total = references.size();
        std::size_t completed = 0;
        for (const auto& reference : references)
        {
            if (options.cancellationFlag &&
                options.cancellationFlag->load(std::memory_order_acquire))
            {
                while (results.size() < total)
                {
                    AssetReferenceResolution cancelled{};
                    cancelled.status = AssetReferenceStatus::Cancelled;
                    cancelled.registryGeneration = snapshot->generation;
                    cancelled.registryNamespace = snapshot->registryNamespace;
                    PopulateResolutionDiagnostics(cancelled, references[results.size()]);
                    results.push_back(std::move(cancelled));
                }
                break;
            }

            results.push_back(ResolveAgainstSnapshot(reference, policy, *snapshot));
            ++completed;
            if (options.progress) options.progress(completed, total);
        }
        return results;
    }
}
