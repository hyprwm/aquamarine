#include "Cursor.hpp"
#include <aquamarine/backend/DRM.hpp>
#include <algorithm>
#include <drm_mode.h>

using namespace Aquamarine;
using namespace Hyprutils::Memory;

CSharedPointer<SDRMPlane> Aquamarine::selectCursorPlane(std::span<const CSharedPointer<SDRMPlane>> planes, std::span<const CSharedPointer<SDRMPlane>> assigned, uint32_t crtcID,
                                                        uint32_t crtcIndex, bool atomic) {
    if (crtcIndex >= 32)
        return nullptr;

    // KWin's cursor assignment: dedicated cursor first, then overlay. Within
    // either class prefer a plane already attached to this CRTC, then the first.
    const auto findPlane = [&](uint64_t type) {
        CSharedPointer<SDRMPlane> first;
        for (const auto& plane : planes) {
            if (plane->type != type || !(plane->possibleCrtcs & (1U << crtcIndex)) || std::ranges::find(assigned, plane) != assigned.end())
                continue;
            if (plane->initialCrtcID == crtcID)
                return plane;
            if (!first)
                first = plane;
        }
        return first;
    };

    if (const auto cursor = findPlane(DRM_PLANE_TYPE_CURSOR))
        return cursor;
    return atomic ? findPlane(DRM_PLANE_TYPE_OVERLAY) : nullptr;
}
