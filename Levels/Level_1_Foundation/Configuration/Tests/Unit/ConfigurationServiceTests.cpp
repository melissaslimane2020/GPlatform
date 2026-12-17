#include "GPlatform/Configuration/Configuration.hpp"

#include <cassert>
#include <cstdint>
#include <string>

using namespace GPlatform::Configuration;

namespace {
void TestPathAndValidation() {
    auto path = ConfigurationPath::Parse("graphics.vsync");
    assert(path);
    assert(path.Value().Segments().size() == 2);

    ConfigurationService service;
    ConfigurationRule rule;
    rule.path = path.Value();
    rule.expected_type = "boolean";
    assert(service.Define(rule));
    assert(service.Set(path.Value(), true));

    const auto value = service.Get(path.Value());
    assert(value.has_value());
    assert(std::get<bool>(value->Data()));
}

void TestTransactionAndSnapshot() {
    ConfigurationService service;
    ConfigurationTransaction transaction;
    transaction.Set("audio.volume", 0.75);
    assert(service.Commit(transaction));
    assert(transaction.Committed());

    const auto snapshot = service.Snapshot();
    assert(snapshot.revision == 1);
    const auto value = snapshot.values.find("audio.volume");
    assert(value != snapshot.values.end());
    assert(std::get<double>(value->second.Data()) == 0.75);
}

void TestScalarSerializationRoundTrip() {
    ConfigurationValue::Object values;
    values.emplace("enabled", ConfigurationValue(true));
    values.emplace("count", ConfigurationValue(std::int64_t{42}));
    values.emplace("ratio", ConfigurationValue(0.625));
    values.emplace("label", ConfigurationValue(std::string("line 1\\nline=2")));
    values.emplace("unset", ConfigurationValue{});

    ConfigurationSerializer serializer;
    const auto encoded = serializer.Serialize(values);
    assert(encoded);

    ConfigurationDeserializer deserializer;
    const auto decoded = deserializer.Deserialize(encoded.Value());
    assert(decoded);
    assert(decoded.Value() == values);
}
} // namespace

int main() {
    TestPathAndValidation();
    TestTransactionAndSnapshot();
    TestScalarSerializationRoundTrip();
    return 0;
}
