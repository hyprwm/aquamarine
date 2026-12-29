#include <aquamarine/allocator/Swapchain.hpp>
#include <aquamarine/backend/Backend.hpp>
#include <aquamarine/output/Output.hpp>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#include <cstring>
#include "shared.hpp"

using namespace Aquamarine;
using namespace Hyprutils::Memory;
using namespace Hyprutils::Math;

static size_t openFDCount() {
    size_t count = 0;
    DIR* dir = opendir("/proc/self/fd");
    if (!dir)
        return 0;
    while (readdir(dir))
        ++count;
    closedir(dir);
    return count >= 2 ? count - 2 : count;
}

int main() {
    int ret = 0;
    const auto baselineFDs = openFDCount();

    {
        SBackendImplementationOptions headless;
        headless.backendType = AQ_BACKEND_HEADLESS;
        headless.backendRequestMode = AQ_BACKEND_REQUEST_MANDATORY;

        SBackendOptions options;
        options.logFunction = [](eBackendLogLevel, std::string) {};

        auto backend = CBackend::create({headless}, options);
        EXPECT(!!backend, true);
        if (!backend)
            return 1;

        EXPECT(backend->start(), true);
        EXPECT(backend->drmFD(), -1);
        EXPECT(backend->hasSession(), false);
        EXPECT(!!backend->primaryAllocator, true);
        EXPECT(backend->primaryAllocator->type(), AQ_ALLOCATOR_TYPE_SHM);

        CSharedPointer<IOutput> output;
        auto outputListener = backend->events.newOutput.listen([&](CSharedPointer<IOutput> created) { output = std::move(created); });
        EXPECT(backend->getImplementations().at(0)->createOutput("SHM-PROOF"), true);
        EXPECT(!!output, true);

        if (output && output->swapchain) {
            for (size_t cycle = 0; cycle < 128; ++cycle) {
                const auto width = static_cast<double>(64 + (cycle % 4) * 16);
                const auto height = static_cast<double>(48 + (cycle % 3) * 16);
                SSwapchainOptions swapOptions{
                    .length = 3,
                    .size = Vector2D{width, height},
                    .format = DRM_FORMAT_XRGB8888,
                };
                EXPECT(output->swapchain->reconfigure(swapOptions), true);

                auto buffer = output->swapchain->next(nullptr);
                EXPECT(!!buffer, true);
                if (!buffer)
                    continue;

                EXPECT(buffer->type(), BUFFER_TYPE_SHM);
                const auto attrs = buffer->shm();
                EXPECT(attrs.success, true);
                EXPECT(attrs.format, DRM_FORMAT_XRGB8888);
                EXPECT(attrs.stride, static_cast<int>(width * 4));

                auto data = buffer->beginDataPtr(0);
                auto* pixels = std::get<0>(data);
                const auto length = std::get<2>(data);
                EXPECT(pixels != nullptr, true);
                EXPECT(length, static_cast<size_t>(attrs.stride) * static_cast<size_t>(height));
                if (pixels && length >= 4) {
                    pixels[0] = static_cast<uint8_t>(cycle);
                    pixels[1] = 0x5A;
                    pixels[2] = 0xA5;
                    pixels[3] = 0xFF;
                }
                buffer->endDataPtr();
                EXPECT(fcntl(attrs.fd, F_GETFD) >= 0, true);
            }
        }

        output.reset();
        backend.reset();
    }

    EXPECT(openFDCount(), baselineFDs);
    return ret;
}
