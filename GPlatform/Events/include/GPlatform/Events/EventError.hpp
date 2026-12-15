#pragma once
#include <stdexcept>
namespace GPlatform::Events {class EventError:public std::runtime_error{public:using std::runtime_error::runtime_error;};class EventValidationError:public EventError{public:using EventError::EventError;};}
