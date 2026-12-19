#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "UI/SvgDecode.h"

// Background SVG decoding for the Wheeler icons (spec 016, research R3, R9), and file reads for the atlas DDS files
// (spec 022).
// One detached thread reads and rasterizes files; the main thread submits requests and takes the results, then
// creates the textures itself. The worker touches no game, D3D or ImGui state.
namespace IntegratedMagic::IconDecodeWorker {

    // Svg: rasterize a Wheeler SVG (spec 016). RawFile: read a file's bytes only, for an atlas DDS (spec 022); the
    // main thread parses and uploads them. FontFile: read a language font's bytes (spec 023), handed to FontLoader.
    enum class RequestKind : std::uint8_t { Svg, RawFile, FontFile };

    struct Request {
        std::uint32_t formID{0};
        std::string path;
        int targetPx{0};
        RequestKind kind{RequestKind::Svg};
        std::string groupStem;  // RawFile: the atlas group the bytes belong to
    };

    struct Result {
        std::uint32_t formID{0};
        std::string path;
        bool ok{false};
        DecodedSvg image;
        float ms{0.f};
        RequestKind kind{RequestKind::Svg};
        std::string groupStem;
        std::vector<std::uint8_t> bytes;  // RawFile, FontFile: the file's content
    };

    // Queues a decode. Starts the worker thread on the first call.
    void Submit(Request request);

    // Moves out at most `max` finished results, oldest first. Main thread.
    [[nodiscard]] std::vector<Result> Take(std::size_t max);
}
