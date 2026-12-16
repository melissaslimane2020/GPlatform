#include "GPlatform/Recording/Mp4Validator.hpp"

#include <cassert>

int main()
{
    GPlatform::Creator::Detail::Mp4ValidationReport report{};
    const HRESULT result = GPlatform::Creator::Detail::ValidateFinalizedMp4(
        {}, 0, 1080, 30, 1, 0, report);

    assert(result == E_INVALIDARG);
    assert(!report.valid);
    assert(!report.error.empty());
    return 0;
}
