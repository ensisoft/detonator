// Copyright (C) 2020-2026 Sami Väisänen
// Copyright (C) 2020-2026 Ensisoft http://www.ensisoft.com
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.

#pragma once

#include "config.h"

#include <cstddef>
#include <string>

#include "device/enum.h"
#include "device/graphics.h"
#include "graphics/uniform.h"

namespace gfx
{
    class DeviceUniformBuffer final : public UniformBuffer
    {
    public:
        DeviceUniformBuffer(dev::GraphicsDevice* device, std::string id) noexcept
          : mDevice(device)
          , mGpuId(std::move(id))
        {}
        ~DeviceUniformBuffer() override;

        // UniformBuffer
        void Upload(const void* data, std::size_t bytes) override;
        std::size_t GetByteSize() const override
        { return mByteSize; }
        std::string GetName() const override
        { return mName; }
        Usage GetUsage() const override
        { return mUsage; }
        std::size_t GetContentHash() const override
        { return mHash; }
        void SetContentHash(std::size_t hash) override
        { mHash = hash; }

        void SetUsage(Usage usage) noexcept
        { mUsage = usage; }
        void SetName(std::string name) noexcept
        { mName = std::move(name); }
        void SetFrameStamp(std::size_t frame_number) const noexcept
        { mFrameNumber = frame_number; }
        std::size_t GetFrameStamp() const noexcept
        { return mFrameNumber; }

        const std::string& GetGpuId() const noexcept
        { return mGpuId; }

        // Get the device buffer object. Not valid until the
        // buffer has been uploaded at least once.
        const dev::GraphicsBuffer& GetBuffer() const noexcept
        { return mBuffer; }
    private:
        dev::GraphicsDevice* mDevice = nullptr;
        dev::GraphicsBuffer mBuffer;
        std::string mGpuId;
        std::string mName;
        Usage mUsage = Usage::Static;
        std::size_t mHash = 0;
        std::size_t mByteSize = 0;
        mutable std::size_t mFrameNumber = 0;
    };
} // namespace
