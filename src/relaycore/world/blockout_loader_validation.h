#pragma once

#include "relaycore/world/blockout_level.h"

namespace RelayCore::detail
{
    void validate_loaded_blockout_level(const BlockoutLevel& level);
    void validate_derived_prop_colliders(const BlockoutLevel& level);
} // namespace RelayCore::detail
