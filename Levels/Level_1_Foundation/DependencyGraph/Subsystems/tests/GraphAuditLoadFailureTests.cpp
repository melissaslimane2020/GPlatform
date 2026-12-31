#include "GPlatform/DependencyGraph/DependencyGraph.hpp"
#include <cassert>
#include <sstream>
#include <string>

using namespace GPlatform::DependencyGraph;

int main() {
    {
        auto trail = CreateGraphAuditTrail();
        std::stringstream stream;
        const auto saved = trail->Save(stream);
        assert(saved);
        const auto loaded = GraphAuditTrail::Load(stream);
        assert(loaded);
        assert(loaded.Value()->Entries().empty());
        assert(loaded.Value()->Verify());
    }

    {
        std::stringstream invalid("NOT-A-GRAPH-AUDIT 0");
        const auto loaded = GraphAuditTrail::Load(invalid);
        assert(!loaded);
        assert(loaded.Failure().code == ErrorCode::InvalidArgument);
    }

    {
        std::stringstream oversized("GPGAUD01 1000001");
        const auto loaded = GraphAuditTrail::Load(oversized);
        assert(!loaded);
        assert(loaded.Failure().code == ErrorCode::InvalidArgument);
    }

    {
        // A valid header followed by an incomplete entry must never be accepted.
        std::stringstream truncated("GPGAUD01 1\n1 7 0 \"actor\"");
        const auto loaded = GraphAuditTrail::Load(truncated);
        assert(!loaded);
        assert(loaded.Failure().code == ErrorCode::InvalidArgument);
    }

    {
        // Corruption in a serialized vector is also a malformed record.
        std::stringstream malformedVector(
            "GPGAUD01 1\n1 7 0 \"actor\" \"snapshot.committed\" "
            "\"snapshot-1\" \"\" \"\" \"0000000000000000\" "
            "1 \"source\" 2 \"only-one\" 0 0 0\n");
        const auto loaded = GraphAuditTrail::Load(malformedVector);
        assert(!loaded);
        assert(loaded.Failure().code == ErrorCode::InvalidArgument);
    }

    return 0;
}
