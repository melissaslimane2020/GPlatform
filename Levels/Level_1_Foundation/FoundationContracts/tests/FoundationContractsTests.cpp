#include <GPlatform/Foundation/Foundation.hpp>

#include <cassert>
#include <cstdint>
#include <type_traits>
#include <unordered_set>

namespace {
struct UserTag;
struct ProjectTag;
using UserId = GPlatform::Foundation::StrongId<UserTag, std::uint64_t>;
using ProjectId = GPlatform::Foundation::StrongId<ProjectTag, std::uint64_t>;

void testResultValueAndError() {
    using GPlatform::Foundation::Error;
    using GPlatform::Foundation::ErrorCode;
    using GPlatform::Foundation::Result;

    auto success = Result<int, Error>::success(42);
    assert(success.has_value());
    assert(success.value() == 42);

    auto failure = Result<int, Error>::failure(
        Error::make(ErrorCode::Unavailable, "Test", "temporary failure", true));
    assert(!failure);
    assert(failure.error().code == ErrorCode::Unavailable);
    assert(failure.error().retryable);
}

void testVoidResult() {
    using GPlatform::Foundation::Error;
    using GPlatform::Foundation::ErrorCode;
    using GPlatform::Foundation::Result;

    auto success = Result<void, Error>::success();
    assert(success);
    success.value();

    auto failure = Result<void, Error>::failure(
        Error::make(ErrorCode::Cancelled, "Test", "cancelled"));
    assert(!failure);
    assert(failure.error().code == ErrorCode::Cancelled);
}

void testStrongIds() {
    static_assert(!std::is_convertible_v<UserId, ProjectId>);
    static_assert(!std::is_convertible_v<std::uint64_t, UserId>);
    const UserId user{7};
    const ProjectId project{7};
    assert(user.valid() && project.valid());
    assert(user.value() == project.value());
    assert(user != UserId{8});

    std::unordered_set<UserId> ids;
    ids.insert(user);
    assert(ids.contains(UserId{7}));
    assert(!ids.contains(UserId{}));
}

void testVersionOrdering() {
    using GPlatform::Foundation::Version;
    assert((Version{1, 2, 0} < Version{1, 2, 1}));
    assert((Version{2, 0, 0} > Version{1, 99, 99}));
    assert((Version{1, 2, 3} == Version{1, 2, 3}));
}
} // namespace

int main() {
    testResultValueAndError();
    testVoidResult();
    testStrongIds();
    testVersionOrdering();
}
