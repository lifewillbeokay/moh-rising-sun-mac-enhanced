// SPDX-License-Identifier: GPL-3.0-or-later
// Exercise the production kernel on synthetic pixels, without an app or disc.
#import <Metal/Metal.h>
#include "MediaMetal.hpp"
#include <cassert>

using namespace enhanced::presentation;

int main() {
    @autoreleasepool {
        enhanced::Session session;
        enhanced::play::session = &session;
        auto device = MRCTransfer(MTLCreateSystemDefaultDevice());
        if (!device)
            return 77;
        auto desc = MRCTransfer([MTLTextureDescriptor new]);
        desc.Get().textureType = MTLTextureType2DArray;
        desc.Get().pixelFormat = MTLPixelFormatRGBA8Unorm;
        desc.Get().width = desc.Get().height = 2;
        desc.Get().storageMode = MTLStorageModeShared;
        auto source = MRCTransfer([device newTextureWithDescriptor:desc]);
        // Independent red and green ramps and a constant blue channel.
        const uint32_t pixels[] = {0xff400000, 0xff4000ff, 0xff40ff00, 0xff40ffff};
        [source replaceRegion:MTLRegionMake2D(0, 0, 2, 2) mipmapLevel:0 slice:0
                     withBytes:pixels bytesPerRow:8 bytesPerImage:16];
        MediaFilter media;
        assert(!media.prepare(source, 0, 3) && !media.attempted);
        binding = Media::Movie;
        assert(!media.prepare(source, 3, 3));
        assert(!media.prepare(source, 2, 1)); // Not a complete 8x4 tile.
        binding = Media::Loading;
        auto dst = media.prepare(source, 0, 2);
        assert(dst && dst.width == 4 && dst.height == 4);
        assert(media.prepare(source, 0, 2) == dst);
        auto queue = MRCTransfer([device newCommandQueue]);
        auto command = [queue commandBuffer];
        auto compute = [command computeCommandEncoder];
        media.encode(compute, source, dst);
        [compute endEncoding];
        auto buffer = MRCTransfer([device newBufferWithLength:1024 options:MTLResourceStorageModeShared]);
        auto copy = [command blitCommandEncoder];
        [copy copyFromTexture:dst sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                   sourceSize:MTLSizeMake(4, 4, 1) toBuffer:buffer destinationOffset:0
       destinationBytesPerRow:256 destinationBytesPerImage:1024];
        [copy endEncoding];
        [command commit];
        [command waitUntilCompleted];
        assert(command.status == MTLCommandBufferStatusCompleted);
        // Catmull-Rom with clamped borders at -0.25, 0.25, 0.75 and 1.25.
        const int ramp[] = {0, 52, 203, 255};
        for (int y = 0; y < 4; ++y) {
            for (int x = 0; x < 4; ++x) {
                auto *rgba = (uint8_t *)buffer.Get().contents + y * 256 + x * 4;
                assert(std::abs(rgba[0] - ramp[x]) <= 1 && std::abs(rgba[1] - ramp[y]) <= 1);
                assert(rgba[2] == 64 && rgba[3] == 255);
            }
        }
        binding = Media::Loading;
        assert(!media.prepare(source, 0, 1));
        assert(media.prepare(source, 0, 3).width == 6);
        // Compare a linear loading image with the same data uploaded as
        // four 8x4 movie tiles. All pixels must agree across both seams.
        desc.Get().width = 16;
        desc.Get().height = 8;
        std::array<uint32_t, 128> linear{}, tiled{};
        for (unsigned i = 0; i < linear.size(); ++i)
            linear[i] = 0xff000000 | (i * 0x17251u);
        unsigned i = 0;
        for (unsigned y = 0; y < 8; y += 4)
            for (unsigned x = 0; x < 16; x += 8)
                for (unsigned row = y; row < y + 4; ++row)
                    for (unsigned col = x; col < x + 8; ++col)
                        tiled[row * 16 + col] = linear[i++];

        auto pixelsFor = [&](Media pass, const auto &data) {
            binding = pass;
            auto input = MRCTransfer([device newTextureWithDescriptor:desc]);
            [input replaceRegion:MTLRegionMake2D(0, 0, 16, 8) mipmapLevel:0 slice:0
                        withBytes:data.data() bytesPerRow:64 bytesPerImage:512];
            auto output = pass == Media::Movie ? media.prepare(input, 2, 1)
                                                : media.prepare(input, 0, 2);
            assert(output.width == 32 && output.height == 16);
            auto cmd = [queue commandBuffer];
            auto encoder = [cmd computeCommandEncoder];
            media.encode(encoder, input, output);
            [encoder endEncoding];
            auto result = MRCTransfer([device newBufferWithLength:4096
                                                          options:MTLResourceStorageModeShared]);
            auto blit = [cmd blitCommandEncoder];
            [blit copyFromTexture:output sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                       sourceSize:MTLSizeMake(32, 16, 1) toBuffer:result destinationOffset:0
           destinationBytesPerRow:256 destinationBytesPerImage:4096];
            [blit endEncoding];
            [cmd commit];
            [cmd waitUntilCompleted];
            assert(cmd.status == MTLCommandBufferStatusCompleted);
            std::array<uint32_t, 512> rgb;
            for (unsigned y = 0; y < 16; ++y)
                std::memcpy(rgb.data() + 32 * y, (uint8_t *)result.Get().contents + 256 * y, 128);
            return rgb;
        };
        const auto flat = pixelsFor(Media::Loading, linear);
        const auto movie = pixelsFor(Media::Movie, tiled);
        assert(flat == movie);
        binding = Media::None;
        assert(!media.prepare(source, 2, 3));
        enhanced::play::session = nullptr;
    }
}
