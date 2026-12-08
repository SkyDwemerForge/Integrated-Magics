#pragma once

#include <vector>

namespace IntegratedMagic {

    // An SVG rasterized to RGBA8, row pitch width * 4.
    struct DecodedSvg {
        int width{0};
        int height{0};
        std::vector<unsigned char> rgba;
    };

    // The CPU half of TextureManager::LoadSVG (spec 016, research R3): reads and rasterizes an SVG file. With
    // targetSize > 0 the image is targetSize x targetSize, the SVG scaled to fit and centered; with 0, the SVG's own
    // size. No game or D3D types, so the icon decode worker may call it from its own thread (research R9).
    // Defined in TextureManager.cpp, next to the nanosvg implementation.
    [[nodiscard]] bool DecodeSvgFile(const char* path, int targetSize, DecodedSvg& out);
}
