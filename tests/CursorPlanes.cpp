#include "Cursor.hpp"
#include "shared.hpp"
#include <aquamarine/backend/DRM.hpp>
#include <drm_mode.h>
#include <vector>

using namespace Aquamarine;
using namespace Hyprutils::Memory;

static CSharedPointer<SDRMPlane> plane(uint32_t id, uint64_t type, uint32_t possibleCrtcs, uint32_t attached = 0) {
    auto result           = makeShared<SDRMPlane>();
    result->id            = id;
    result->type          = type;
    result->possibleCrtcs = possibleCrtcs;
    result->initialCrtcID = attached;
    return result;
}

int main() {
    int                                    ret            = 0;
    const auto                             primary        = plane(35, DRM_PLANE_TYPE_PRIMARY, 1, 53);
    const auto                             firstOverlay   = plane(41, DRM_PLANE_TYPE_OVERLAY, 1);
    const auto                             lastOverlay    = plane(47, DRM_PLANE_TYPE_OVERLAY, 1);
    const auto                             cursor         = plane(63, DRM_PLANE_TYPE_CURSOR, 3);
    const auto                             attachedCursor = plane(69, DRM_PLANE_TYPE_CURSOR, 3, 53);
    std::vector<CSharedPointer<SDRMPlane>> planes{primary, firstOverlay, lastOverlay};
    std::vector<CSharedPointer<SDRMPlane>> assigned;
    const auto                             selected = [&](uint32_t crtcID = 53, uint32_t crtcIndex = 0, bool atomic = true) {
        const auto result = selectCursorPlane(planes, assigned, crtcID, crtcIndex, atomic);
        return result ? result->id : 0;
    };

    // DCP's two overlays: select the first, not the highest z-order.
    EXPECT(selected(), 41U);
    EXPECT(selected(53, 0, false), 0U);
    EXPECT(selected(54, 1), 0U);
    EXPECT(selected(53, 32), 0U);

    lastOverlay->initialCrtcID = 53;
    EXPECT(selected(), 47U);
    assigned.push_back(lastOverlay);
    EXPECT(selected(), 41U);
    assigned.push_back(firstOverlay);
    EXPECT(selected(), 0U);
    assigned.clear();

    // A dedicated cursor wins even over an already-attached overlay.
    planes.push_back(cursor);
    EXPECT(selected(), 63U);
    EXPECT(selected(53, 0, false), 63U);
    planes.push_back(attachedCursor);
    EXPECT(selected(), 69U);
    EXPECT(selected(54, 1), 63U);

    // Sequential CRTC assignment never lends a plane to two outputs.
    assigned.push_back(attachedCursor);
    EXPECT(selected(), 63U);
    assigned.push_back(cursor);
    EXPECT(selected(54, 1), 0U);
    EXPECT(selected(), 47U);
    EXPECT(selected(53, 0, false), 0U);

    // CRTC compatibility must take precedence over existing attachment.
    attachedCursor->possibleCrtcs = 2;
    assigned.clear();
    EXPECT(selected(), 63U);
    planes.clear();
    EXPECT(selected(), 0U);
    return ret;
}
