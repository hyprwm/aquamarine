// Checks that every property blob CDRMAtomicImpl creates is either destroyed or
// still owned by the CRTC, using the fake libdrm/libseat calls defined below.

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <fcntl.h>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include <xf86drm.h>
#include <xf86drmMode.h>
extern "C" {
#include <libseat.h>
}

// the backend, session and their constructors are private; this harness builds
// them by hand without a seat or a GPU, so it is compiled with -fno-access-control.
#include <aquamarine/backend/Backend.hpp>
#include <aquamarine/backend/DRM.hpp>
#include <aquamarine/backend/drm/Atomic.hpp>
#include <aquamarine/backend/Session.hpp>

#include "shared.hpp"

using namespace Aquamarine;
using namespace Hyprutils::Memory;
#define SP CSharedPointer

constexpr size_t                  LUT_ENTRIES     = 256;
constexpr size_t                  LUT_BYTES       = LUT_ENTRIES * sizeof(drm_color_lut);
constexpr size_t                  LUTS_PER_COMMIT = 2; // gamma and degamma

static uint32_t                   g_nextBlob = 100;
static std::map<uint32_t, size_t> g_liveBlobs;
static int                        g_badDestroys = 0;
static std::vector<int>           g_commitResults;
static size_t                     g_minLutsAtCommit = std::numeric_limits<size_t>::max();
static int                        g_commits         = 0;

// other heads' MODE_ID blobs belong to the kernel, so they never enter g_liveBlobs.
constexpr uint32_t                         MODE_ID_PROP     = 2;
constexpr uint32_t                         KERNEL_BLOB_BASE = 9000;
static std::map<uint32_t, drmModeModeInfo> g_kernelModes;

static size_t                              liveLuts() {
    size_t n = 0;
    for (const auto& [id, size] : g_liveBlobs) {
        if (size != LUT_BYTES)
            continue;
        n++;
    }
    return n;
}

extern "C" {
int drmModeCreatePropertyBlob(int, const void*, size_t size, uint32_t* id) {
    *id              = g_nextBlob++;
    g_liveBlobs[*id] = size;
    return 0;
}

int drmModeDestroyPropertyBlob(int, uint32_t id) {
    if (!g_liveBlobs.erase(id)) {
        g_badDestroys++;
        return -ENOENT;
    }
    return 0;
}

int drmModeAtomicCommit(int, drmModeAtomicReqPtr, uint32_t, void*) {
    g_commits++;
    g_minLutsAtCommit = std::min(g_minLutsAtCommit, liveLuts());
    if (g_commitResults.empty())
        return 0;
    const int NEXT = g_commitResults.front();
    g_commitResults.erase(g_commitResults.begin());
    return NEXT;
}

drmModeObjectPropertiesPtr drmModeObjectGetProperties(int, uint32_t obj, uint32_t) {
    if (!g_kernelModes.contains(obj))
        return nullptr;
    auto* props        = new drmModeObjectProperties{};
    props->count_props = 1;
    props->props       = new uint32_t[1]{
        MODE_ID_PROP,
    };
    props->prop_values = new uint64_t[1]{
        KERNEL_BLOB_BASE + obj,
    };
    return props;
}

void drmModeFreeObjectProperties(drmModeObjectPropertiesPtr props) {
    if (!props)
        return;
    delete[] props->props;
    delete[] props->prop_values;
    delete props;
}

drmModePropertyBlobPtr drmModeGetPropertyBlob(int, uint32_t id) {
    if (id < KERNEL_BLOB_BASE || !g_kernelModes.contains(id - KERNEL_BLOB_BASE))
        return nullptr;
    auto* blob   = new drmModePropertyBlobRes{};
    blob->id     = id;
    blob->length = sizeof(drmModeModeInfo);
    blob->data   = new drmModeModeInfo(g_kernelModes.at(id - KERNEL_BLOB_BASE));
    return blob;
}

void drmModeFreePropertyBlob(drmModePropertyBlobPtr blob) {
    if (!blob)
        return;
    delete sc<drmModeModeInfo*>(blob->data);
    delete blob;
}

int libseat_open_device(struct libseat*, const char*, int* fd) {
    *fd = open("/dev/null", O_RDWR | O_CLOEXEC);
    return 1;
}

int libseat_close_device(struct libseat*, int) {
    return 0;
}
}

// never imports; constructing CDRMFB directly still gives a non-null mainFB.
class CFakeBuffer : public IBuffer {
  public:
    eBufferCapability caps() override {
        return BUFFER_CAPABILITY_NONE;
    }
    eBufferType type() override {
        return BUFFER_TYPE_DMABUF;
    }
    void update(const Hyprutils::Math::CRegion&) override {
        ;
    }
    bool isSynchronous() override {
        return false;
    }
    bool good() override {
        return true;
    }
};

static SP<IBuffer> g_buffer;
static SP<CDRMFB>  g_fb;

struct SFixture {
    SP<CBackend>       backend;
    SP<CDRMBackend>    drm;
    SP<SDRMConnector>  conn;
    SP<CDRMAtomicImpl> impl;
};

static std::vector<SFixture> g_keepAlive;

static SP<SDRMConnector>     makeHead(const SP<CDRMBackend>& drm, uint32_t crtcID, uint32_t connID, const std::string& name) {
    auto crtc                  = makeShared<SDRMCRTC>();
    crtc->id                   = crtcID;
    crtc->backend              = drm;
    crtc->props.values.active  = 1;
    crtc->props.values.mode_id = MODE_ID_PROP;
    crtc->primary              = makeShared<SDRMPlane>();
    crtc->primary->id          = crtcID + 10;

    auto conn                  = makeShared<SDRMConnector>();
    conn->self                 = conn;
    conn->id                   = connID;
    conn->backend              = drm;
    conn->crtc                 = std::move(crtc);
    conn->props.values.crtc_id = 8;
    conn->szName               = name;
    conn->output               = SP<CDRMOutput>(new CDRMOutput(name, drm, conn));
    return conn;
}

static SFixture makeFixture() {
    SFixture f;
    f.backend          = SP<CBackend>(new CBackend());
    f.backend->session = SP<CSession>(new CSession());
    f.drm              = SP<CDRMBackend>(new CDRMBackend(f.backend));
    f.drm->self        = f.drm;
    f.drm->gpu         = makeShared<CSessionDevice>(f.backend->session, "/dev/null");

    f.conn                              = makeHead(f.drm, 50, 70, "FAKE-1");
    auto& crtc                          = f.conn->crtc;
    crtc->props.values.gamma_lut        = 3;
    crtc->props.values.degamma_lut      = 4;
    crtc->props.values.ctm              = 5;
    crtc->primary->props.values.fb_id   = 6;
    crtc->primary->props.values.crtc_id = 7;

    f.impl   = makeShared<CDRMAtomicImpl>(f.drm);
    g_buffer = makeShared<CFakeBuffer>(); // CDRMFB only keeps a weak ref
    g_fb     = SP<CDRMFB>(new CDRMFB(g_buffer, f.drm));
    g_keepAlive.push_back(f);
    return f;
}

static void addOtherHead(SFixture& f) {
    auto            other = makeHead(f.drm, 51, 71, "FAKE-2");

    drmModeModeInfo mode           = {};
    mode.hdisplay                  = 1920;
    mode.vdisplay                  = 1080;
    mode.vrefresh                  = 60;
    g_kernelModes[other->crtc->id] = mode;

    f.drm->connectors = {
        f.conn,
        other,
    };
}

static std::vector<uint16_t> identityLut() {
    std::vector<uint16_t> lut(LUT_ENTRIES * 3);
    for (size_t i = 0; i < lut.size(); ++i)
        lut.at(i) = sc<uint16_t>((i / 3) * 257);
    return lut;
}

enum eCommitKind : uint8_t {
    COMMIT_PAGEFLIP,
    COMMIT_MODESET,
    COMMIT_TEST_ONLY,
};

static SDRMConnectorCommitData lutCommit(eCommitKind kind) {
    SDRMConnectorCommitData data;
    data.enabled                = true;
    data.mainFB                 = g_fb;
    data.blocking               = true;
    data.modeset                = kind == COMMIT_MODESET;
    data.test                   = kind == COMMIT_TEST_ONLY;
    data.committed              = COutputState::AQ_OUTPUT_STATE_GAMMA_LUT | COutputState::AQ_OUTPUT_STATE_DEGAMMA_LUT;
    data.outputState.gammaLut   = identityLut();
    data.outputState.degammaLut = identityLut();
    return data;
}

static size_t orphans(const SFixture& f) {
    const auto&        a = f.conn->crtc->atomic;
    std::set<uint32_t> owned{
        a.modeID,
        a.gammaLut,
        a.ctm,
        a.hdr,
    };
    size_t n = 0;
    for (const auto& [id, size] : g_liveBlobs) {
        if (owned.contains(id))
            continue;
        n++;
    }
    return n;
}

static void resetFakes() {
    g_liveBlobs.clear();
    g_badDestroys = 0;
    g_commitResults.clear();
    g_minLutsAtCommit = std::numeric_limits<size_t>::max();
    g_commits         = 0;
    g_kernelModes.clear();
}

static void expectBlobsBalanced(const SFixture& f, int& ret) {
    EXPECT(orphans(f), 0);
    EXPECT(g_minLutsAtCommit, LUTS_PER_COMMIT);
    EXPECT(g_badDestroys, 0);
}

int main() {
    int ret = 0;

    for (const auto& [kind, label] : std::vector<std::pair<eCommitKind, std::string>>{
             {COMMIT_PAGEFLIP, "commits"},
             {COMMIT_MODESET, "modesets"},
             {COMMIT_TEST_ONLY, "test-only commits"},
         }) {
        std::cout << "-- 10 " << label << " carrying a degamma lut\n";
        resetFakes();
        auto f = makeFixture();
        for (int i = 0; i < 10; ++i) {
            auto data = lutCommit(kind);
            f.impl->commit(f.conn, data);
        }
        expectBlobsBalanced(f, ret);
    }

    {
        std::cout << "-- 10 failing commits carrying a degamma lut (rollback)\n";
        resetFakes();
        auto f = makeFixture();
        for (int i = 0; i < 10; ++i) {
            g_commitResults = {
                -EINVAL,
            };
            auto data = lutCommit(COMMIT_PAGEFLIP);
            f.impl->commit(f.conn, data);
        }
        expectBlobsBalanced(f, ret);
    }

    for (const bool retryPasses : {
             true,
             false,
         }) {
        std::cout << "-- failed commit retried at a lower max_bpc, retry " << (retryPasses ? "passes (apply)" : "fails too (rollback)") << "\n";
        resetFakes();
        auto f                       = makeFixture();
        f.conn->props.values.max_bpc = 9;
        f.conn->maxBpcBounds         = {
            8,
            10,
        };
        g_commitResults = {
            -EINVAL,
            retryPasses ? 0 : -EINVAL,
        };
        auto data = lutCommit(COMMIT_PAGEFLIP);
        EXPECT(f.impl->commit(f.conn, data), retryPasses);
        EXPECT(g_commits, 2);
        expectBlobsBalanced(f, ret);
    }

    for (const bool retryPasses : {
             true,
             false,
         }) {
        std::cout << "-- failed modeset retried with the other head restated, retry " << (retryPasses ? "passes (apply)" : "fails too (rollback)") << "\n";
        resetFakes();
        auto f = makeFixture();
        addOtherHead(f);
        g_commitResults = {
            -EINVAL,
            retryPasses ? 0 : -EINVAL,
        };
        auto data = lutCommit(COMMIT_MODESET);
        EXPECT(f.impl->commit(f.conn, data), retryPasses);
        EXPECT(g_commits, 2);
        expectBlobsBalanced(f, ret);
    }

    for (const bool submitted : {
             true,
             false,
         }) {
        std::cout << "-- async commit thread, " << (submitted ? "submitted (apply)" : "rejected (rollback)") << "\n";
        resetFakes();
        auto     f     = makeFixture();
        auto     data  = lutCommit(COMMIT_PAGEFLIP);
        uint32_t flags = 0;
        auto     req   = f.impl->prepareAsync(f.conn, data, flags);
        EXPECT(!!req, true);
        if (!req)
            continue;

        g_commitResults = {
            submitted ? 0 : -EINVAL,
        };
        const auto RESULT = req->submitAsync(f.drm->gpu->fd, flags, 1);
        if (RESULT.submitted)
            req->apply(data);
        else
            req->rollback(data);
        req.reset();
        expectBlobsBalanced(f, ret);
    }

    // ~CDRMBackend disconnects every connector, which needs a real KMS device.
    for (auto& f : g_keepAlive) {
        f.drm->connectors.clear();
    }

    return ret;
}
