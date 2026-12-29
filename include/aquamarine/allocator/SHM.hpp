#pragma once

#include "Allocator.hpp"
#include <string>

namespace Aquamarine {
    class CBackend;
    class CSHMAllocator;

    class CSHMBuffer : public IBuffer {
      public:
        ~CSHMBuffer() override;
        eBufferCapability caps() override;
        eBufferType type() override;
        void update(const Hyprutils::Math::CRegion& damage) override;
        bool isSynchronous() override;
        bool good() override;
        SSHMAttrs shm() override;
        std::tuple<uint8_t*, uint32_t, size_t> beginDataPtr(uint32_t flags) override;
        void endDataPtr() override;

      private:
        CSHMBuffer(const SAllocatorBufferParams& params, Hyprutils::Memory::CWeakPointer<CSHMAllocator> allocator);
        Hyprutils::Memory::CWeakPointer<CSHMAllocator> allocator;
        SSHMAttrs attrs{};
        uint8_t* data = nullptr;
        size_t length = 0;
        friend class CSHMAllocator;
    };

    class CSHMAllocator : public IAllocator {
      public:
        static Hyprutils::Memory::CSharedPointer<CSHMAllocator> create(Hyprutils::Memory::CWeakPointer<CBackend> backend);
        Hyprutils::Memory::CSharedPointer<IBuffer> acquire(const SAllocatorBufferParams& params, Hyprutils::Memory::CSharedPointer<CSwapchain> swapchain) override;
        Hyprutils::Memory::CSharedPointer<CBackend> getBackend() override;
        int drmFD() override;
        eAllocatorType type() override;
      private:
        explicit CSHMAllocator(Hyprutils::Memory::CWeakPointer<CBackend> backend);
        Hyprutils::Memory::CWeakPointer<CBackend> backend;
        Hyprutils::Memory::CWeakPointer<CSHMAllocator> self;
        friend class CSHMBuffer;
    };
};
