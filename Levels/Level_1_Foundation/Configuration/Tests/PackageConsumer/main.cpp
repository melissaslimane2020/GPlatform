#include <GPlatform/Configuration/Configuration.hpp>

int main() {
    GPlatform::Configuration::ConfigurationService service;
    return service.Snapshot().revision == 0 ? 0 : 1;
}
