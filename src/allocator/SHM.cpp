#include <aquamarine/allocator/SHM.hpp>
#include <aquamarine/backend/Backend.hpp>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <cstdint>
#include <format>

using namespace Aquamarine;
using namespace Hyprutils::Memory;
#define SP CSharedPointer

Aquamarine::CSHMBuffer::CSHMBuffer(const SAllocatorBufferParams& params, CWeakPointer<CSHMAllocator> allocator_) : allocator(allocator_) {
    const auto width = static_cast<uint32_t>(params.size.x);
    const auto height = static_cast<uint32_t>(params.size.y);
    if (!width || !height || width > static_cast<uint32_t>(INT32_MAX / 4) || height > static_cast<uint32_t>(INT32_MAX))
        return;

    const uint32_t format = params.format == DRM_FORMAT_INVALID ? DRM_FORMAT_XRGB8888 : params.format;
    switch (format) {
        case DRM_FORMAT_XRGB8888:
        case DRM_FORMAT_ARGB8888:
        case DRM_FORMAT_XBGR8888:
        case DRM_FORMAT_ABGR8888: break;
        default:
            if (allocator->backend)
                allocator->backend->log(AQ_LOG_ERROR, std::format("SHM: unsupported format 0x{:x}", format));
            return;
    }

    const uint32_t stride = width * 4;
    length = static_cast<size_t>(stride) * height;
    if (length / stride != height)
        return;

    char path[] = "/dev/shm/aquamarine-shm-XXXXXX";
    const int fd = mkstemp(path);
    if (fd < 0)
        return;
    unlink(path);
    if (ftruncate(fd, static_cast<off_t>(length)) < 0) {
        close(fd);
        return;
    }

    void* mapping = mmap(nullptr, length, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (mapping == MAP_FAILED) {
        close(fd);
        return;
    }

    data = static_cast<uint8_t*>(mapping);
    std::memset(data, 0, length);
    size = params.size;
    attrs = SSHMAttrs{.success = true, .fd = fd, .format = format, .size = params.size, .stride = static_cast<int>(stride), .offset = 0};
}

Aquamarine::CSHMBuffer::~CSHMBuffer() {
    events.destroy.emit();
    if (data)
        munmap(data, length);
    if (attrs.success)
        close(attrs.fd);
}

eBufferCapability Aquamarine::CSHMBuffer::caps() { return BUFFER_CAPABILITY_DATAPTR; }
eBufferType Aquamarine::CSHMBuffer::type() { return BUFFER_TYPE_SHM; }
void Aquamarine::CSHMBuffer::update(const Hyprutils::Math::CRegion& damage) {}
bool Aquamarine::CSHMBuffer::isSynchronous() { return true; }
bool Aquamarine::CSHMBuffer::good() { return attrs.success && data; }
SSHMAttrs Aquamarine::CSHMBuffer::shm() { return attrs; }
std::tuple<uint8_t*, uint32_t, size_t> Aquamarine::CSHMBuffer::beginDataPtr(uint32_t flags) { return {data, attrs.format, length}; }
void Aquamarine::CSHMBuffer::endDataPtr() {}

Aquamarine::CSHMAllocator::CSHMAllocator(CWeakPointer<CBackend> backend_) : backend(backend_) {}
SP<CSHMAllocator> Aquamarine::CSHMAllocator::create(CWeakPointer<CBackend> backend) {
    auto allocator = SP<CSHMAllocator>(new CSHMAllocator(backend));
    allocator->self = allocator;
    return allocator;
}
SP<IBuffer> Aquamarine::CSHMAllocator::acquire(const SAllocatorBufferParams& params, SP<CSwapchain> swapchain) {
    auto buffer = SP<CSHMBuffer>(new CSHMBuffer(params, self));
    if (!buffer->good())
        return nullptr;

    if (auto backend = getBackend())
        backend->log(AQ_LOG_DEBUG, "Acquired SHM buffer");

    return SP<IBuffer>(buffer);
}
SP<CBackend> Aquamarine::CSHMAllocator::getBackend() { return backend.lock(); }
int Aquamarine::CSHMAllocator::drmFD() { return -1; }
eAllocatorType Aquamarine::CSHMAllocator::type() { return AQ_ALLOCATOR_TYPE_SHM; }
