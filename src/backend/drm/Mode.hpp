#pragma once

#include <xf86drmMode.h>

namespace Aquamarine {
    inline bool sameModeTimings(const drmModeModeInfo& a, const drmModeModeInfo& b) {
        return a.clock == b.clock && a.hdisplay == b.hdisplay && a.hsync_start == b.hsync_start && a.hsync_end == b.hsync_end && a.htotal == b.htotal &&
            a.hskew == b.hskew && a.vdisplay == b.vdisplay && a.vsync_start == b.vsync_start && a.vsync_end == b.vsync_end && a.vtotal == b.vtotal &&
            a.vscan == b.vscan && a.flags == b.flags;
    }
}
