#pragma once
#include "GPlatform/Events/EventMiddleware.hpp"
namespace GPlatform::Diagnostics::Integrations {[[nodiscard]] GPlatform::Events::EventMiddleware MakeEventBusDiagnosticsMiddleware();}
