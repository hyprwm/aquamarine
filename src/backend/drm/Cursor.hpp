#pragma once

#include <hyprutils/memory/SharedPtr.hpp>
#include <cstdint>
#include <span>

namespace Aquamarine {
    struct SDRMPlane;

    Hyprutils::Memory::CSharedPointer<SDRMPlane> selectCursorPlane(std::span<const Hyprutils::Memory::CSharedPointer<SDRMPlane>> planes,
                                                                   std::span<const Hyprutils::Memory::CSharedPointer<SDRMPlane>> assigned, uint32_t crtcID, uint32_t crtcIndex,
                                                                   bool atomic);
}
