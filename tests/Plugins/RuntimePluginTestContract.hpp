#pragma once

struct RuntimePluginTestEvent
{
    int* observed = nullptr;
    int increment = 0;
    bool requestFailure = false;
};
