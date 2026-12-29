#include <algorithm>
#include <aquamarine/allocator/Swapchain.hpp>
#include <aquamarine/backend/Backend.hpp>
#include "FormatUtils.hpp"

using namespace Aquamarine;
using namespace Hyprutils::Memory;
using namespace Hyprutils::Math;
#define SP CSharedPointer

SP<CSwapchain> Aquamarine::CSwapchain::create(SP<IAllocator> allocator_, SP<IBackendImplementation> backendImpl_) {
    auto p  = SP<CSwapchain>(new CSwapchain(allocator_, backendImpl_));
    p->self = p;
    return p;
}

Aquamarine::CSwapchain::CSwapchain(SP<IAllocator> allocator_, SP<IBackendImplementation> backendImpl_) : allocator(allocator_), backendImpl(backendImpl_) {
    if (!allocator || !backendImpl)
        return;
}

bool Aquamarine::CSwapchain::reconfigure(const SSwapchainOptions& options_) {
    if (!allocator)
        return false;

    if (options_.size == Vector2D{} || options_.length == 0) {
        // clear the swapchain
        allocator->getBackend()->log(AQ_LOG_DEBUG, "Swapchain: Clearing");
        buffers.clear();
        options = options_;
        return true;
    }

    const bool SAME_ALLOCATION = (options_.format == options.format || options_.format == DRM_FORMAT_INVALID) && options_.size == options.size &&
        options_.scanout == options.scanout && options_.cursor == options.cursor && options_.multigpu == options.multigpu &&
        options_.scanoutOutput.lock() == options.scanoutOutput.lock();

    if (SAME_ALLOCATION && options_.length == options.length && buffers.size() == options.length)
        return true; // no need to reconfigure

    if (SAME_ALLOCATION) {
        bool ok = resize(options_.length);
        if (!ok)
            return false;

        options.length = options_.length;

        allocator->getBackend()->log(AQ_LOG_DEBUG, std::format("Swapchain: Resized a {} {} swapchain to length {}", options.size, fourccToName(options.format), options.length));
        return true;
    }

    const auto PREVIOUS_OPTIONS = options;
    options                     = options_;
    if (!fullReconfigure(options_)) {
        options = PREVIOUS_OPTIONS;
        return false;
    }

    if (options.format == DRM_FORMAT_INVALID) {
        const auto& buffer = buffers.at(0);
        options.format     = buffer->type() == BUFFER_TYPE_SHM ? buffer->shm().format : buffer->dmabuf().format;
    }

    allocator->getBackend()->log(AQ_LOG_DEBUG,
                                 std::format("Swapchain: Reconfigured a swapchain to {} {} of length {}", options.size, fourccToName(options.format), options.length));
    return true;
}

SP<IBuffer> Aquamarine::CSwapchain::next(int* age) {
    if (!allocator || options.length <= 0)
        return nullptr;

    lastAcquired = (lastAcquired + 1) % options.length;

    if (age)
        *age = options.length; // we always just rotate

    return buffers.at(lastAcquired);
}

bool Aquamarine::CSwapchain::fullReconfigure(const SSwapchainOptions& options_) {
    std::vector<Hyprutils::Memory::CSharedPointer<IBuffer>> bfs;
    bfs.reserve(options_.length);

    for (size_t i = 0; i < options_.length; ++i) {
        auto buf = allocator->acquire(
            SAllocatorBufferParams{.size = options_.size, .format = options_.format, .scanout = options_.scanout, .cursor = options_.cursor, .multigpu = options_.multigpu},
            self.lock());
        if (!buf) {
            allocator->getBackend()->log(AQ_LOG_ERROR, "Swapchain: Failed acquiring a buffer");
            return false;
        }
        if (buf->type() == BUFFER_TYPE_SHM) {
            const auto attrs = buf->shm();
            allocator->getBackend()->log(AQ_LOG_TRACE, std::format("Swapchain: Acquired SHM buffer with format {}, stride {}, size {}", fourccToName(attrs.format), attrs.stride, attrs.size));
        } else {
            const auto attrs = buf->dmabuf();
            allocator->getBackend()->log(AQ_LOG_TRACE,
                                         std::format("Swapchain: Acquired a buffer with format {} and modifier 0x{:x} : {}", fourccToName(attrs.format), attrs.modifier,
                                                     drmModifierToName(attrs.modifier)));
        }
        bfs.emplace_back(buf);
    }

    buffers = std::move(bfs);

    return true;
}

bool Aquamarine::CSwapchain::resize(size_t newSize) {
    if (newSize == buffers.size())
        return true;

    if (newSize < buffers.size()) {
        while (buffers.size() > newSize) {
            buffers.pop_back();
        }
    } else {
        while (buffers.size() < newSize) {
            auto buf = allocator->acquire(
                SAllocatorBufferParams{.size = options.size, .format = options.format, .scanout = options.scanout, .cursor = options.cursor, .multigpu = options.multigpu},
                self.lock());
            if (!buf) {
                allocator->getBackend()->log(AQ_LOG_ERROR, "Swapchain: Failed acquiring a buffer");
                return false;
            }
            buffers.emplace_back(buf);
        }
    }

    return true;
}

bool Aquamarine::CSwapchain::contains(SP<IBuffer> buffer) {
    return std::ranges::find(buffers, buffer) != buffers.end();
}

const SSwapchainOptions& Aquamarine::CSwapchain::currentOptions() {
    return options;
}

void Aquamarine::CSwapchain::rollback() {
    lastAcquired--;
    if (lastAcquired < 0)
        lastAcquired = options.length - 1;
}

SP<IAllocator> Aquamarine::CSwapchain::getAllocator() {
    return allocator;
}
