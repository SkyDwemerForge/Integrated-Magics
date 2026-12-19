#include "UI/TextureManager.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <charconv>
#include <cstring>
#include <format>
#include <fstream>
#include <set>
#include <system_error>
#include <unordered_map>
#include <utility>

#include "PCH.h"
#include "Persistence/SpellSettingsDB.h"
#include "UI/IconDecodeWorker.h"
#include "UI/LanguageFont.h"
#include "UI/WheelerIconName.h"

#define NANOSVG_IMPLEMENTATION
#define NANOSVG_ALL_COLOR_KEYWORDS
#include "nanosvg.h"
#define NANOSVGRAST_IMPLEMENTATION
#include "nanosvgrast.h"
namespace IntegratedMagic {
    namespace {
        struct IconColorGrade {
            std::uint32_t tintColor;
            std::uint8_t saturation;
            std::uint8_t brightness;
            float tintStrength;

            bool operator==(const IconColorGrade&) const = default;
        };

        bool g_iconColorGradeApplied = false;
        IconColorGrade g_iconColorGrade{};

        IconColorGrade WantedColorGrade() {
            const auto& st = StyleConfig::Get();
            return {st.iconTintColor, st.iconSaturation, st.iconBrightness, std::clamp(st.iconTintStrength, 0.f, 1.f)};
        }

        std::string ToLowerAscii(std::string_view s) {
            std::string out{s};
            for (auto& c : out) c = static_cast<char>(::tolower(static_cast<unsigned char>(c)));
            return out;
        }

        bool HasSvgExtension(const std::filesystem::path& path) {
            return ToLowerAscii(path.extension().string()) == ".svg";
        }

        // Wheeler's last-resort icon, used when spell_default.svg is missing too (spec 021, data-model section 2).
        constexpr std::string_view kFallbackIconFile = "icon_default.svg";

        bool IsRegularFile(const std::string& path) {
            std::error_code ec;
            return std::filesystem::is_regular_file(path, ec);
        }

#ifdef MAGIC_DEBUG_LOGGING
        std::string JoinNames(std::span<const std::string_view> names) {
            std::string out;
            for (const auto name : names) {
                if (!out.empty()) out += ',';
                out += name;
            }
            return out;
        }
#endif

#ifdef MAGIC_DEBUG_LOGGING
        // Logs a form's icon source when it changes (spec 016, contract section 4): once per form, and again when a
        // form moves from built-in to wheeler after its upload. Never per frame.
        void LogIconSource(RE::FormID id, const char* source) {
            static std::unordered_map<RE::FormID, const char*> lastLogged;
            auto [it, inserted] = lastLogged.try_emplace(id, source);
            if (!inserted) {
                if (std::string_view{it->second} == source) return;
                it->second = source;
            }
            MAGIC_DEBUG_LOG("[TextureManager] icon source: form={:#010x} -> {}", id, source);
        }
#endif

        // ---- Atlas DDS (spec 022, ported from the fork's LoadDDS): DXT1-5, BC4/5 (ATI1/ATI2 FourCC), any DXGI
        // format the DX10 header names among BC1-BC7, and 32-bit uncompressed. The texture stays compressed. ----
#pragma pack(push, 1)
        struct DdsPixelFormat {
            std::uint32_t size;
            std::uint32_t flags;
            std::uint32_t fourCC;
            std::uint32_t rgbBitCount;
            std::uint32_t rMask;
            std::uint32_t gMask;
            std::uint32_t bMask;
            std::uint32_t aMask;
        };
        struct DdsHeader {
            std::uint32_t size;
            std::uint32_t flags;
            std::uint32_t height;
            std::uint32_t width;
            std::uint32_t pitchOrLinearSize;
            std::uint32_t depth;
            std::uint32_t mipMapCount;
            std::uint32_t reserved1[11];
            DdsPixelFormat pf;
            std::uint32_t caps;
            std::uint32_t caps2;
            std::uint32_t caps3;
            std::uint32_t caps4;
            std::uint32_t reserved2;
        };
        struct DdsHeaderDx10 {
            std::uint32_t dxgiFormat;
            std::uint32_t resourceDimension;
            std::uint32_t miscFlag;
            std::uint32_t arraySize;
            std::uint32_t miscFlags2;
        };
#pragma pack(pop)

        constexpr std::uint32_t kDdsMagic = 0x20534444;  // "DDS "
        constexpr std::uint32_t FourCC(const char (&s)[5]) {
            return static_cast<std::uint32_t>(s[0]) | (static_cast<std::uint32_t>(s[1]) << 8) |
                   (static_cast<std::uint32_t>(s[2]) << 16) | (static_cast<std::uint32_t>(s[3]) << 24);
        }

        // Bytes per 4x4 block of a block-compressed format; 0 for an uncompressed or unsupported one.
        std::size_t BlockBytes(DXGI_FORMAT fmt) {
            switch (fmt) {
                case DXGI_FORMAT_BC1_UNORM:
                case DXGI_FORMAT_BC1_UNORM_SRGB:
                case DXGI_FORMAT_BC4_UNORM:
                case DXGI_FORMAT_BC4_SNORM:
                    return 8;
                case DXGI_FORMAT_BC2_UNORM:
                case DXGI_FORMAT_BC2_UNORM_SRGB:
                case DXGI_FORMAT_BC3_UNORM:
                case DXGI_FORMAT_BC3_UNORM_SRGB:
                case DXGI_FORMAT_BC5_UNORM:
                case DXGI_FORMAT_BC5_SNORM:
                case DXGI_FORMAT_BC6H_UF16:
                case DXGI_FORMAT_BC6H_SF16:
                case DXGI_FORMAT_BC7_UNORM:
                case DXGI_FORMAT_BC7_UNORM_SRGB:
                    return 16;
                default:
                    return 0;
            }
        }

        bool IsUncompressed32(DXGI_FORMAT fmt) {
            return fmt == DXGI_FORMAT_R8G8B8A8_UNORM || fmt == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB ||
                   fmt == DXGI_FORMAT_B8G8R8A8_UNORM || fmt == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
        }

        // Creates the texture of a DDS file's bytes. Main thread. `error` names the reason of a failure.
        bool CreateTextureFromDds(const std::vector<std::uint8_t>& bytes, ID3D11ShaderResourceView*& srv,
                                  std::int32_t& width, std::int32_t& height, std::string& error) {
            auto* device = reinterpret_cast<ID3D11Device*>(RE::BSGraphics::Renderer::GetDevice());
            if (!device) {
                error = "renderer not available";
                return false;
            }
            std::size_t offset = 0;
            const auto read = [&](void* dst, std::size_t n) {
                if (offset + n > bytes.size()) return false;
                std::memcpy(dst, bytes.data() + offset, n);
                offset += n;
                return true;
            };

            std::uint32_t magic = 0;
            DdsHeader hdr{};
            if (!read(&magic, 4) || magic != kDdsMagic || !read(&hdr, sizeof(hdr)) || hdr.size != sizeof(DdsHeader) ||
                hdr.pf.size != sizeof(DdsPixelFormat)) {
                error = "not a DDS file";
                return false;
            }

            DXGI_FORMAT fmt = DXGI_FORMAT_UNKNOWN;
            if (hdr.pf.fourCC == FourCC("DX10")) {
                DdsHeaderDx10 dx10{};
                if (!read(&dx10, sizeof(dx10))) {
                    error = "truncated DX10 header";
                    return false;
                }
                fmt = static_cast<DXGI_FORMAT>(dx10.dxgiFormat);
            } else if (hdr.pf.flags & 0x4) {  // DDPF_FOURCC
                const std::uint32_t cc = hdr.pf.fourCC;
                if (cc == FourCC("DXT1"))
                    fmt = DXGI_FORMAT_BC1_UNORM;
                else if (cc == FourCC("DXT2") || cc == FourCC("DXT3"))
                    fmt = DXGI_FORMAT_BC2_UNORM;
                else if (cc == FourCC("DXT4") || cc == FourCC("DXT5"))
                    fmt = DXGI_FORMAT_BC3_UNORM;
                else if (cc == FourCC("ATI1") || cc == FourCC("BC4U"))
                    fmt = DXGI_FORMAT_BC4_UNORM;
                else if (cc == FourCC("ATI2") || cc == FourCC("BC5U"))
                    fmt = DXGI_FORMAT_BC5_UNORM;
            } else if (hdr.pf.rgbBitCount == 32) {
                fmt = (hdr.pf.rMask == 0x00FF0000u) ? DXGI_FORMAT_B8G8R8A8_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM;
            }

            const std::size_t block = BlockBytes(fmt);
            if (block == 0 && !IsUncompressed32(fmt)) {
                error = std::format("unsupported pixel format (fourCC={:#x}, dxgi={})", hdr.pf.fourCC,
                                    static_cast<int>(fmt));
                return false;
            }

            const std::uint32_t w = hdr.width;
            const std::uint32_t h = hdr.height;
            const std::uint32_t mips = hdr.mipMapCount > 0 ? hdr.mipMapCount : 1;
            if (w == 0 || h == 0 || w > 16384 || h > 16384 || mips > 16) {
                error = std::format("bad size {}x{} mips={}", w, h, mips);
                return false;
            }

            std::vector<D3D11_SUBRESOURCE_DATA> subs(mips);
            std::uint32_t mw = w;
            std::uint32_t mh = h;
            for (std::uint32_t m = 0; m < mips; ++m) {
                const std::size_t rowPitch = block ? static_cast<std::size_t>(std::max(1u, (mw + 3) / 4)) * block
                                                   : static_cast<std::size_t>(mw) * 4;
                const std::size_t rows = block ? std::max(1u, (mh + 3) / 4) : mh;
                const std::size_t slice = rowPitch * rows;
                if (offset + slice > bytes.size()) {
                    error = "truncated data";
                    return false;
                }
                subs[m].pSysMem = bytes.data() + offset;
                subs[m].SysMemPitch = static_cast<UINT>(rowPitch);
                subs[m].SysMemSlicePitch = static_cast<UINT>(slice);
                offset += slice;
                mw = std::max(1u, mw / 2);
                mh = std::max(1u, mh / 2);
            }

            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = w;
            desc.Height = h;
            desc.MipLevels = mips;
            desc.ArraySize = 1;
            desc.Format = fmt;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_IMMUTABLE;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

            ID3D11Texture2D* tex = nullptr;
            HRESULT hr = device->CreateTexture2D(&desc, subs.data(), &tex);
            if (FAILED(hr) || !tex) {
                error = std::format("CreateTexture2D failed ({:#x})", static_cast<std::uint32_t>(hr));
                return false;
            }
            hr = device->CreateShaderResourceView(tex, nullptr, &srv);
            tex->Release();
            if (FAILED(hr) || !srv) {
                error = std::format("CreateShaderResourceView failed ({:#x})", static_cast<std::uint32_t>(hr));
                srv = nullptr;
                return false;
            }
            width = static_cast<std::int32_t>(w);
            height = static_cast<std::int32_t>(h);
            return true;
        }

        // Fields of a CSV line: tab, comma or semicolon separated (both layouts in the wild use either).
        std::vector<std::string> SplitCsvFields(const std::string& line) {
            std::vector<std::string> fields;
            std::string cur;
            for (const char c : line) {
                if (c == '\t' || c == ',' || c == ';') {
                    if (!cur.empty()) fields.push_back(std::move(cur));
                    cur.clear();
                } else if (c != '\r' && c != '\n') {
                    cur.push_back(c);
                }
            }
            if (!cur.empty()) fields.push_back(std::move(cur));
            return fields;
        }

        bool ParseFloat(const std::string& s, float& out) {
            const auto r = std::from_chars(s.data(), s.data() + s.size(), out);
            return r.ec == std::errc{};
        }

        // UI overlay atlases (cooldown ring, spell proc effects) are not spell icons (fork, research R8).
        bool IsSkippedAtlas(std::string_view stem) {
            return stem == "icons_cooldown" || stem == "icons_spellproc_overlay";
        }

        std::size_t g_atlasQueued = 0;  // groups whose DDS read is pending
    }

    std::string TextureManager::NormalizePluginName(std::string s) {
        for (auto& c : s) {
            if (c == '/') {
                c = '\\';
            }

            c = static_cast<char>(::tolower(static_cast<unsigned char>(c)));
        }

        return s;
    }

    std::string TextureManager::GetPluginName(const RE::TESForm* form) {
        if (!form) {
            return {};
        }

        const auto* file = form->GetFile(0);
        if (!file) {
            return {};
        }

        return file->fileName;
    }

    std::uint32_t TextureManager::GetLocalFormID(const RE::TESForm* form) {
        if (!form) {
            return 0u;
        }

        const auto runtimeID = form->GetFormID();
        const auto* file = form->GetFile(0);

        if (!file) {
            return runtimeID;
        }

        if (file->IsLight()) {
            return runtimeID & 0x00000FFFu;
        }

        return runtimeID & 0x00FFFFFFu;
    }

    std::string TextureManager::MakeStableFormKey(std::string_view pluginName, std::uint32_t localFormID) {
        if (pluginName.empty() || localFormID == 0u) {
            return {};
        }

        std::string plugin{pluginName};
        plugin = NormalizePluginName(std::move(plugin));

        return std::format("{}|{:08X}", plugin, localFormID);
    }

    std::string TextureManager::MakeStableFormKey(const RE::TESForm* form) {
        if (!form) {
            return {};
        }

        const auto plugin = GetPluginName(form);
        const auto localID = GetLocalFormID(form);

        return MakeStableFormKey(plugin, localID);
    }

    void TextureManager::Init() {
        // Type icons from Wheeler's icons/ (spec 021). Names match in any case; every file is rasterized at
        // kTypeIconPx, whatever its canvas, so third-party packs (WIO) look the same size.
        for (auto& [_, img] : icons_) {
            if (img.texture) img.texture->Release();
        }
        icons_.clear();
        if (fallback_icon_.texture) fallback_icon_.texture->Release();
        fallback_icon_ = {};

        std::error_code ec;
        if (!std::filesystem::is_directory(icon_dir_, ec)) {
            spdlog::warn(
                "[TextureManager] Wheeler icons folder not found: {} (slots without a unique or custom icon show no "
                "icon; install Wheeler)",
                icon_dir_);
        } else {
            for (std::filesystem::directory_iterator it(icon_dir_, ec), end; !ec && it != end; it.increment(ec)) {
                std::error_code fileEc;
                if (!it->is_regular_file(fileEc)) continue;
                const auto& path = it->path();
                if (!HasSvgExtension(path)) continue;

                const std::string lowerName = ToLowerAscii(path.filename().string());
                Image* target = nullptr;
                if (const auto m = filename_map_.find(lowerName); m != filename_map_.end()) {
                    target = &icons_[std::to_underlying(m->second)];
                } else if (lowerName == kFallbackIconFile) {
                    target = &fallback_icon_;
                } else {
                    continue;
                }
                if (target->valid()) continue;

                Image img;
                if (LoadSVG(path.string().c_str(), img, kTypeIconPx)) {
                    *target = std::move(img);
                } else {
                    spdlog::error("[TextureManager] Failed to load: {}", path.string());
                }
            }

#ifdef MAGIC_DEBUG_LOGGING
            std::vector<std::string_view> missing;
            for (const auto& [name, type] : filename_map_) {
                const auto found = icons_.find(std::to_underlying(type));
                if (found == icons_.end() || !found->second.valid()) missing.push_back(name);
            }
            if (!fallback_icon_.valid()) missing.push_back(kFallbackIconFile);
            MAGIC_DEBUG_LOG("[TextureManager] type icons: {}/{} loaded from {}",
                            filename_map_.size() + 1 - missing.size(), filename_map_.size() + 1, icon_dir_);
            for (const auto name : missing) MAGIC_DEBUG_LOG("[TextureManager] type icon missing: {}", name);
#endif
        }

        if (!std::filesystem::is_directory(key_icon_dir_, ec)) {
            spdlog::warn("[TextureManager] Wheeler key icons folder not found: {} (hotkey hints are not drawn; install "
                         "Wheeler)",
                         key_icon_dir_);
        }

        LoadUniqueSpellIcons();
        ui_icons_.clear();
        if (std::filesystem::exists(ui_icon_dir_)) {
            for (const auto& entry : std::filesystem::directory_iterator(ui_icon_dir_)) {
                const auto& path = entry.path();
                if (path.extension() != ".svg") continue;

                const std::string filename = path.filename().string();
                auto it = ui_filename_map_.find(filename);
                if (it == ui_filename_map_.end()) continue;

                Image img;
                if (LoadSVG(path.string().c_str(), img, 256)) {
                    const auto idx = std::to_underlying(it->second);
                    ui_icons_[idx] = img;

                    MAGIC_DEBUG_LOG("[TextureManager] Loaded UI texture: {}", filename);
                } else {
                    spdlog::error("[TextureManager] Failed to load UI texture: {}", filename);
                }
            }
        }

        xbox_icons_.clear();
        ps_icons_.clear();
        keyboard_icons_.clear();
        g_iconColorGradeApplied = false;
    }

    void TextureManager::UpdateIconColorGrading() {
        const IconColorGrade wanted = WantedColorGrade();
        if (g_iconColorGradeApplied && wanted == g_iconColorGrade) return;

        const auto update = [&](auto& images) {
            for (auto& [_, image] : images) {
                UpdateImageColorGrading(image, wanted.tintColor, wanted.saturation, wanted.brightness,
                                        wanted.tintStrength);
            }
        };
        update(icons_);
        UpdateImageColorGrading(fallback_icon_, wanted.tintColor, wanted.saturation, wanted.brightness,
                                wanted.tintStrength);
        update(stable_form_icons_);
        update(legacy_formid_icons_);
        for (auto& [_, entry] : wheeler_icons_) {
            if (entry.state != WheelerIconState::Ready) continue;
            UpdateImageColorGrading(entry.image, wanted.tintColor, wanted.saturation, wanted.brightness,
                                    wanted.tintStrength);
        }

        g_iconColorGrade = wanted;
        g_iconColorGradeApplied = true;
    }

    void TextureManager::UpdateImageColorGrading(Image& image, std::uint32_t tintColor, std::uint8_t saturation,
                                                 std::uint8_t brightness, float tintStrength) {
        if (!image.valid() || image.sourcePixels.empty()) return;

        const float tintAlpha = ((tintColor >> 24) & 0xFF) / 255.f;
        const float tintMix = tintAlpha * std::clamp(tintStrength, 0.f, 1.f);
        const float tintR = (tintColor & 0xFF) / 255.f;
        const float tintG = ((tintColor >> 8) & 0xFF) / 255.f;
        const float tintB = ((tintColor >> 16) & 0xFF) / 255.f;
        const float saturationScale = saturation / 255.f;
        const float brightnessScale = brightness / 128.f;

        std::vector<unsigned char> pixels = image.sourcePixels;
        for (std::size_t i = 0; i < pixels.size(); i += 4) {
            float r = pixels[i] / 255.f;
            float g = pixels[i + 1] / 255.f;
            float b = pixels[i + 2] / 255.f;
            const float gray = r * 0.299f + g * 0.587f + b * 0.114f;
            r = std::lerp(gray, r, saturationScale);
            g = std::lerp(gray, g, saturationScale);
            b = std::lerp(gray, b, saturationScale);
            r = std::clamp(std::lerp(r, tintR, tintMix) * brightnessScale, 0.f, 1.f);
            g = std::clamp(std::lerp(g, tintG, tintMix) * brightnessScale, 0.f, 1.f);
            b = std::clamp(std::lerp(b, tintB, tintMix) * brightnessScale, 0.f, 1.f);
            pixels[i] = static_cast<unsigned char>(r * 255.f + .5f);
            pixels[i + 1] = static_cast<unsigned char>(g * 255.f + .5f);
            pixels[i + 2] = static_cast<unsigned char>(b * 255.f + .5f);
        }

        ID3D11Resource* resource = nullptr;
        image.texture->GetResource(&resource);
        ID3D11Texture2D* texture = nullptr;
        const HRESULT queryResult = resource ? resource->QueryInterface(IID_PPV_ARGS(&texture)) : E_FAIL;
        if (resource) resource->Release();
        if (FAILED(queryResult) || !texture) return;

        auto* rendererDevice = RE::BSGraphics::Renderer::GetDevice();
        auto* device = reinterpret_cast<ID3D11Device*>(rendererDevice);
        ID3D11DeviceContext* context = nullptr;
        if (device) device->GetImmediateContext(&context);
        if (context) {
            context->UpdateSubresource(texture, 0, nullptr, pixels.data(), static_cast<UINT>(image.width * 4), 0);
            context->Release();
        }
        texture->Release();
    }

    void TextureManager::LoadUniqueSpellIcons() {
        stable_form_icons_.clear();
        legacy_formid_icons_.clear();

        if (!std::filesystem::exists(spell_icon_dir_)) {
            return;
        }

        auto isHex8 = [](std::string_view s) {
            if (s.size() != 8) {
                return false;
            }

            for (const auto c : s) {
                if (!std::isxdigit(static_cast<unsigned char>(c))) {
                    return false;
                }
            }

            return true;
        };

        for (const auto& entry : std::filesystem::recursive_directory_iterator(spell_icon_dir_)) {
            if (!entry.is_regular_file()) {
                continue;
            }

            const auto& path = entry.path();

            if (path.extension() != ".svg") {
                continue;
            }

            const std::string stem = path.stem().string();

            if (isHex8(stem)) {
                const auto parent = path.parent_path();

                if (parent != std::filesystem::path(spell_icon_dir_)) {
                    const std::string pluginName = parent.filename().string();
                    const auto localID = static_cast<std::uint32_t>(std::stoul(stem, nullptr, 16));
                    const auto key = MakeStableFormKey(pluginName, localID);

                    if (!key.empty()) {
                        Image img;

                        if (LoadSVG(path.string().c_str(), img)) {
                            stable_form_icons_[key] = img;

                            MAGIC_DEBUG_LOG("[TextureManager] Loaded stable spell icon: {} -> {}", path.string(), key);
                        } else {
                            spdlog::error("[TextureManager] Failed to load stable spell icon: {}", path.string());
                        }

                        continue;
                    }
                }

                try {
                    const auto formID = static_cast<RE::FormID>(std::stoul(stem, nullptr, 16));

                    Image img;

                    if (LoadSVG(path.string().c_str(), img)) {
                        legacy_formid_icons_[formID] = img;

                        MAGIC_DEBUG_LOG("[TextureManager] Loaded legacy runtime spell icon: {} -> FormID {:#010x}",
                                        path.string(), formID);
                    } else {
                        spdlog::error("[TextureManager] Failed to load legacy spell icon: {}", path.string());
                    }
                } catch (...) {
                    spdlog::warn("[TextureManager] Invalid legacy spell icon filename: {}", path.string());
                }

                continue;
            }

            const auto sep = stem.rfind("__");
            if (sep != std::string::npos) {
                const auto plugin = stem.substr(0, sep);
                const auto localHex = stem.substr(sep + 2);

                if (isHex8(localHex)) {
                    const auto localID = static_cast<std::uint32_t>(std::stoul(localHex, nullptr, 16));
                    const auto key = MakeStableFormKey(plugin, localID);

                    if (!key.empty()) {
                        Image img;

                        if (LoadSVG(path.string().c_str(), img)) {
                            stable_form_icons_[key] = img;

                            MAGIC_DEBUG_LOG("[TextureManager] Loaded flat stable spell icon: {} -> {}", path.string(),
                                            key);
                        } else {
                            spdlog::error("[TextureManager] Failed to load flat stable spell icon: {}", path.string());
                        }
                    }
                }

                continue;
            }

            MAGIC_DEBUG_LOG("[TextureManager] Ignored unique spell icon with unsupported name: {}", path.string());
        }

        MAGIC_DEBUG_LOG("[TextureManager] Loaded {} stable per-spell icon(s), {} legacy per-spell icon(s).",
                        stable_form_icons_.size(), legacy_formid_icons_.size());
    }

    void TextureManager::ApplyCurrentColorGrading(Image& image) {
        const IconColorGrade wanted = WantedColorGrade();
        UpdateImageColorGrading(image, wanted.tintColor, wanted.saturation, wanted.brightness, wanted.tintStrength);
    }

    void TextureManager::IndexWheelerIcons() {
        wheeler_index_.clear();

#ifdef MAGIC_DEBUG_LOGGING
        const auto t0 = std::chrono::steady_clock::now();
#endif
        std::error_code ec;
        if (!std::filesystem::is_directory(wheeler_icon_dir_, ec)) {
            MAGIC_DEBUG_LOG("[TextureManager] Wheeler icons: folder not found ({})", wheeler_icon_dir_);
            return;
        }

        // Sorted by lower-cased file name, so the same file wins a duplicate at every start (research R7).
        std::vector<std::pair<std::string, std::filesystem::path>> files;
        for (std::filesystem::directory_iterator it(wheeler_icon_dir_, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code fileEc;
            if (!it->is_regular_file(fileEc)) continue;
            files.emplace_back(ToLowerAscii(it->path().filename().string()), it->path());
        }
        std::ranges::sort(files, {}, &std::pair<std::string, std::filesystem::path>::first);

        auto* dataHandler = RE::TESDataHandler::GetSingleton();
        if (!dataHandler) {
            spdlog::error("[TextureManager] Wheeler icons: TESDataHandler not available");
            return;
        }

        // Loaded plugins by lower-cased name, so a file may write the plugin name in any case.
        std::unordered_map<std::string, const RE::TESFile*> loaded;
        const auto addFiles = [&loaded](const RE::TESFile* const* list, std::size_t count) {
            if (!list) return;
            for (std::size_t i = 0; i < count; ++i) {
                if (const auto* file = list[i]) loaded.try_emplace(ToLowerAscii(file->GetFilename()), file);
            }
        };
        const auto& dh = *dataHandler;
        addFiles(dh.GetLoadedMods(), dh.GetLoadedModCount());
        addFiles(dh.GetLoadedLightMods(), dh.GetLoadedLightModCount());

        std::unordered_map<RE::FormID, std::string> keptName;
        [[maybe_unused]] std::size_t ignored = 0;
        for (const auto& [lowerName, path] : files) {
            const std::string fileName = path.filename().string();
            const auto skip = [&]([[maybe_unused]] std::string_view reason) {
                ++ignored;
                MAGIC_DEBUG_LOG("[TextureManager] Wheeler icon ignored: {} ({})", fileName, reason);
            };

            if (!HasSvgExtension(path)) {
                skip("not svg");
                continue;
            }
            const auto name = ParseWheelerIconName(fileName);
            if (!name) {
                skip("bad name");
                continue;
            }
            const auto pluginIt = loaded.find(ToLowerAscii(name->plugin));
            if (pluginIt == loaded.end()) {
                skip(std::format("plugin not loaded: {}", name->plugin));
                continue;
            }
            auto* form = dataHandler->LookupForm(name->localID, pluginIt->second->GetFilename());
            if (!form) {
                skip("form not found");
                continue;
            }
            if (!form->As<RE::SpellItem>() && !form->As<RE::TESShout>()) {
                skip("not a spell, shout or power");
                continue;
            }
            const RE::FormID id = form->GetFormID();
            if (const auto kept = keptName.find(id); kept != keptName.end()) {
                skip(std::format("duplicate of {}", kept->second));
                continue;
            }
            keptName.emplace(id, fileName);
            wheeler_index_.emplace(id, path.string());
        }

#ifdef MAGIC_DEBUG_LOGGING
        const auto ms = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t0).count();
        MAGIC_DEBUG_LOG("[TextureManager] Wheeler icons: {} indexed, {} ignored in {:.1f} ms ({})",
                        wheeler_index_.size(), ignored, ms, wheeler_icon_dir_);
#endif
    }

    void TextureManager::QueueWheelerIcon(RE::FormID id) {
        if (wheeler_icons_.contains(id)) return;
        const auto indexed = wheeler_index_.find(id);
        if (indexed == wheeler_index_.end()) return;

        wheeler_icons_.try_emplace(id);
        IconDecodeWorker::Submit({id, indexed->second, kWheelerIconPx});
        MAGIC_DEBUG_LOG("[TextureManager] Wheeler icon queued: form={:#010x} ({})", id,
                        std::filesystem::path(indexed->second).filename().string());
    }

    const TextureManager::Image* TextureManager::FindFormIcon(const RE::TESForm* form, const char** source) {
        if (!form) return nullptr;

        // Step 0 (spec 022): the icon the player chose. A choice that does not resolve (yet) falls through and is kept.
        RefreshIconChoices();
        if (!icon_choices_.empty()) {
            if (const auto it = icon_choices_.find(form->GetFormID()); it != icon_choices_.end()) {
                if (const Image* img = GetChosenIcon(it->second)) {
                    if (source) *source = "choice";
                    return img;
                }
            }
        }

        if (const auto stableKey = MakeStableFormKey(form); !stableKey.empty()) {
            if (auto it = stable_form_icons_.find(stableKey); it != stable_form_icons_.end()) {
                if (source) *source = "unique";
                return &it->second;
            }
        }

        const RE::FormID id = form->GetFormID();
        if (auto it = legacy_formid_icons_.find(id); it != legacy_formid_icons_.end()) {
            if (source) *source = "unique (legacy)";
            return &it->second;
        }

        if (wheeler_index_.contains(id)) {
            QueueWheelerIcon(id);
            if (auto it = wheeler_icons_.find(id);
                it != wheeler_icons_.end() && it->second.state == WheelerIconState::Ready) {
                if (source) *source = "wheeler";
                return &it->second.image;
            }
        }

        if (source) *source = "built-in";
        return nullptr;
    }

    void TextureManager::RequestFormIcons(std::span<const RE::FormID> formIDs) {
        if (wheeler_index_.empty() && atlas_groups_.empty()) return;
        for (const RE::FormID id : formIDs) {
            if (!id) continue;
            // FindFormIcon queues the Wheeler icon only when the form has no unique/ icon, and only once; a chosen
            // atlas icon queues its group (spec 022).
            if (const auto* form = RE::TESForm::LookupByID(id)) (void)FindFormIcon(form);
        }
    }

    void TextureManager::PumpIconUploads() {
        if (wheeler_icons_.empty() && g_atlasQueued == 0 && !FontLoader::FontReadPending()) return;

#ifdef MAGIC_DEBUG_LOGGING
        static std::uint64_t frame = 0;
        ++frame;
#endif
        for (auto& r : IconDecodeWorker::Take(kMaxIconUploadsPerFrame)) {
            // A language font's bytes (spec 023): FontLoader swaps the font in before the next NewFrame.
            if (r.kind == IconDecodeWorker::RequestKind::FontFile) {
                FontLoader::OnFontBytes(r.path, std::move(r.bytes), r.ok);
                continue;
            }
            if (r.kind == IconDecodeWorker::RequestKind::RawFile) {
                auto git = atlas_groups_.find(r.groupStem);
                if (git == atlas_groups_.end()) continue;
                auto& group = git->second;
                if (g_atlasQueued > 0) --g_atlasQueued;
                std::string error = "cannot read the file";
                if (r.ok && CreateTextureFromDds(r.bytes, group.atlas.texture, group.atlas.width, group.atlas.height,
                                                 error)) {
                    group.icons.clear();
                    group.icons.reserve(group.infos.size());
                    for (const auto& info : group.infos) {
                        AtlasIcon icon{info, {}};
                        icon.image.texture = group.atlas.texture;
                        icon.image.width = group.atlas.width;
                        icon.image.height = group.atlas.height;
                        icon.image.u0 = info.u0;
                        icon.image.v0 = info.v0;
                        icon.image.u1 = info.u1;
                        icon.image.v1 = info.v1;
                        group.icons.push_back(std::move(icon));
                    }
                    group.state = AtlasState::Ready;
                    MAGIC_DEBUG_LOG("[Icons] atlas group ready: {} {}x{} ({} icons, read in {:.1f} ms)", r.groupStem,
                                    group.atlas.width, group.atlas.height, group.icons.size(), r.ms);
                } else {
                    group.state = AtlasState::Failed;
                    spdlog::warn("[Icons] atlas group failed: {} ({}); its icons stay automatic this session", r.path,
                                 error);
                }
                continue;
            }

            auto it = wheeler_icons_.find(r.formID);
            if (it == wheeler_icons_.end()) continue;
            auto& entry = it->second;

            if (r.ok && CreateTextureFromPixels(r.image, entry.image)) {
                ApplyCurrentColorGrading(entry.image);
                entry.state = WheelerIconState::Ready;
                MAGIC_DEBUG_LOG(
                    "[TextureManager] Wheeler icon ready: frame={} form={:#010x} {} {}x{}, decoded in {:.1f} ms", frame,
                    r.formID, std::filesystem::path(r.path).filename().string(), entry.image.width, entry.image.height,
                    r.ms);
            } else {
                if (entry.image.texture) {
                    entry.image.texture->Release();
                    entry.image.texture = nullptr;
                }
                entry.state = WheelerIconState::Failed;
                spdlog::error("[TextureManager] Wheeler icon failed to load: {}", r.path);
            }
        }
    }

    const TextureManager::Image& TextureManager::GetSpellIcon(const RE::SpellItem* spell) {
        const char* source = "built-in";
        const Image* img = FindFormIcon(spell, &source);
#ifdef MAGIC_DEBUG_LOGGING
        if (spell) LogIconSource(spell->GetFormID(), source);
#endif
        if (img) return *img;

        return GetIcon(ClassifySpell(spell));
    }

    void TextureManager::IndexAtlases() {
        atlas_groups_.clear();
        std::error_code ec;
        if (!std::filesystem::is_directory(atlas_dir_, ec)) {
            MAGIC_DEBUG_LOG("[Icons] atlas folder not found: {}", atlas_dir_);
            return;
        }
#ifdef MAGIC_DEBUG_LOGGING
        const auto t0 = std::chrono::steady_clock::now();
#endif
        std::vector<std::filesystem::path> files;
        for (std::filesystem::directory_iterator it(atlas_dir_, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code fileEc;
            if (it->is_regular_file(fileEc)) files.push_back(it->path());
        }
        std::ranges::sort(files);

        std::size_t iconCount = 0;
        for (const auto& path : files) {
            if (ToLowerAscii(path.extension().string()) != ".dds") continue;
            const std::string stem = path.stem().string();
            if (IsSkippedAtlas(stem)) continue;

            auto csvPath = path;
            csvPath.replace_extension(".csv");
            std::ifstream in(csvPath);
            if (!in.is_open()) {
                spdlog::warn("[Icons] atlas DDS without CSV, skipped: {}", path.string());
                continue;
            }

            // Two CSV layouts (fork, research R8): "IconName u0 v0 u1 v1" and "FormID Plugin u0 v0 u1 v1 Name".
            std::size_t nameCol = 0, u0Col = 1, v0Col = 2, u1Col = 3, v1Col = 4;
            if (std::string header; std::getline(in, header)) {
                if (const auto hdr = SplitCsvFields(header); hdr.size() >= 7 && hdr[0] == "FormID") {
                    nameCol = 6;
                    u0Col = 2;
                    v0Col = 3;
                    u1Col = 4;
                    v1Col = 5;
                }
            }
            const std::size_t need = std::max(nameCol, v1Col) + 1;

            AtlasGroup group;
            group.ddsPath = path.string();
            std::set<std::string> seenUv;  // a spell and its "Scroll" twin often share a rectangle: keep the first
            std::string line;
            while (std::getline(in, line)) {
                const auto fields = SplitCsvFields(line);
                if (fields.size() < need) continue;
                const std::string& name = fields[nameCol];
                if (name.empty() || name == "IconName" || group.byName.contains(name)) continue;
                AtlasIconInfo info{name};
                if (!ParseFloat(fields[u0Col], info.u0) || !ParseFloat(fields[v0Col], info.v0) ||
                    !ParseFloat(fields[u1Col], info.u1) || !ParseFloat(fields[v1Col], info.v1))
                    continue;
                info.u0 = std::clamp(info.u0, 0.f, 1.f);
                info.v0 = std::clamp(info.v0, 0.f, 1.f);
                info.u1 = std::clamp(info.u1, 0.f, 1.f);
                info.v1 = std::clamp(info.v1, 0.f, 1.f);
                if (!seenUv.insert(fields[u0Col] + '|' + fields[v0Col] + '|' + fields[u1Col] + '|' + fields[v1Col])
                         .second)
                    continue;
                group.byName.emplace(name, group.infos.size());
                group.infos.push_back(std::move(info));
            }
            if (group.infos.empty()) continue;
            iconCount += group.infos.size();
            atlas_groups_.insert_or_assign(stem, std::move(group));
        }

#ifdef MAGIC_DEBUG_LOGGING
        const auto ms = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t0).count();
        MAGIC_DEBUG_LOG("[Icons] atlases indexed: {} group(s), {} icon(s) in {:.1f} ms ({})", atlas_groups_.size(),
                        iconCount, ms, atlas_dir_);
#else
        (void)iconCount;
#endif
    }

    std::vector<std::string> TextureManager::AtlasGroupStems() {
        std::vector<std::string> out;
        out.reserve(atlas_groups_.size());
        for (const auto& [stem, _] : atlas_groups_) out.push_back(stem);
        return out;
    }

    const std::vector<TextureManager::AtlasIconInfo>& TextureManager::AtlasGroupIcons(std::string_view stem) {
        static const std::vector<AtlasIconInfo> kNone;
        const auto it = atlas_groups_.find(stem);
        return it != atlas_groups_.end() ? it->second.infos : kNone;
    }

    TextureManager::AtlasState TextureManager::AtlasGroupState(std::string_view stem) {
        const auto it = atlas_groups_.find(stem);
        return it != atlas_groups_.end() ? it->second.state : AtlasState::Failed;
    }

    void TextureManager::RequestAtlasGroup(std::string_view stem) {
        const auto it = atlas_groups_.find(stem);
        if (it == atlas_groups_.end() || it->second.state != AtlasState::Indexed) return;
        it->second.state = AtlasState::Queued;
        ++g_atlasQueued;
        IconDecodeWorker::Request request;
        request.path = it->second.ddsPath;
        request.kind = IconDecodeWorker::RequestKind::RawFile;
        request.groupStem = it->first;
        IconDecodeWorker::Submit(std::move(request));
        MAGIC_DEBUG_LOG("[Icons] atlas group queued: {}", it->first);
    }

    const TextureManager::Image* TextureManager::AtlasGroupTexture(std::string_view stem) {
        const auto it = atlas_groups_.find(stem);
        if (it == atlas_groups_.end() || it->second.state != AtlasState::Ready) return nullptr;
        return &it->second.atlas;
    }

    const TextureManager::Image* TextureManager::GetChosenIcon(std::string_view key) {
        constexpr std::string_view kType = "type:";
        constexpr std::string_view kAtlas = "atlas:";
        if (key.starts_with(kType)) {
            const auto it = filename_map_.find(ToLowerAscii(key.substr(kType.size())) + ".svg");
            if (it == filename_map_.end()) return nullptr;
            const Image& img = GetIcon(it->second);
            return img.valid() ? &img : nullptr;
        }
        if (key.starts_with(kAtlas)) {
            const auto rest = key.substr(kAtlas.size());
            const auto slash = rest.find('/');
            if (slash == std::string_view::npos) return nullptr;
            const auto git = atlas_groups_.find(rest.substr(0, slash));
            if (git == atlas_groups_.end()) return nullptr;
            auto& group = git->second;
            const auto nit = group.byName.find(std::string{rest.substr(slash + 1)});
            if (nit == group.byName.end()) return nullptr;
            if (group.state == AtlasState::Indexed) RequestAtlasGroup(git->first);
            if (group.state != AtlasState::Ready || nit->second >= group.icons.size()) return nullptr;
            return &group.icons[nit->second].image;
        }
        return nullptr;
    }

    std::vector<std::string> TextureManager::TypeIconStems() {
        std::vector<std::string> out;
        for (const auto& [file, _] : filename_map_) out.push_back(file.substr(0, file.size() - 4));  // drop ".svg"
        return out;
    }

    const TextureManager::Image& TextureManager::GetFormIcon(const RE::TESForm* form) {
        if (!form) return GetIcon(SpellIconType::spell_default);
        if (const Image* img = FindFormIcon(form)) return *img;
        if (form->As<RE::TESShout>()) return GetIcon(SpellIconType::shout);
        if (const auto* spell = form->As<RE::SpellItem>()) return GetIcon(ClassifySpell(spell));
        return GetIcon(SpellIconType::spell_default);
    }

    void TextureManager::InvalidateIconChoices() { icon_choices_valid_ = false; }

    void TextureManager::RefreshIconChoices() {
        const auto version = SpellSettingsDB::Get().IconVersion();
        if (icon_choices_valid_ && version == icon_choices_version_) return;
        icon_choices_.clear();
        for (auto& [id, key] : SpellSettingsDB::Get().CollectIconChoices()) icon_choices_.insert_or_assign(id, key);
        icon_choices_version_ = version;
        icon_choices_valid_ = true;
        MAGIC_DEBUG_LOG("[Icons] icon choices rebuilt: {} form(s) (version {})", icon_choices_.size(), version);
    }

    const TextureManager::Image& TextureManager::GetTypeIcon(const RE::SpellItem* spell) {
        return GetIcon(ClassifySpell(spell));
    }

    const TextureManager::Image& TextureManager::GetIconForForm(RE::FormID formID) {
        if (!formID) {
            return GetIcon(SpellIconType::spell_default);
        }

        auto* form = RE::TESForm::LookupByID(formID);
        if (!form) {
            return GetIcon(SpellIconType::spell_default);
        }

        const char* source = "built-in";
        const Image* img = FindFormIcon(form, &source);
#ifdef MAGIC_DEBUG_LOGGING
        LogIconSource(formID, source);
#endif
        if (img) return *img;

        if (form->As<RE::TESShout>()) {
            return GetIcon(SpellIconType::shout);
        }

        if (auto const* spell = form->As<RE::SpellItem>()) {
            return GetIcon(ClassifySpell(spell));
        }

        return GetIcon(SpellIconType::spell_default);
    }

    const TextureManager::Image& TextureManager::GetIcon(SpellIconType type) {
        const auto idx = std::to_underlying(type);
        if (auto it = icons_.find(idx); it != icons_.end() && it->second.valid()) return it->second;
        const auto defIdx = std::to_underlying(SpellIconType::spell_default);
        if (auto defIt = icons_.find(defIdx); defIt != icons_.end() && defIt->second.valid()) return defIt->second;
        if (fallback_icon_.valid()) return fallback_icon_;
        static const Image kEmpty{};
        return kEmpty;
    }

    const TextureManager::Image& TextureManager::GetUiTexture(UiTextureType type) {
        const auto idx = std::to_underlying(type);
        if (auto it = ui_icons_.find(idx); it != ui_icons_.end() && it->second.valid()) return it->second;
        static const Image kEmpty{};
        return kEmpty;
    }

    const TextureManager::Image& TextureManager::GetGamepadButtonIcon(int buttonIndex, ButtonIconType type) {
        static const Image kEmpty{};
        if (buttonIndex < 0 || buttonIndex >= kGamepadButtonCount) return kEmpty;
        return LoadGamepadIconOnDemand(buttonIndex, type);
    }

    const TextureManager::Image& TextureManager::GetKeyboardIcon(int scancode) {
        return LoadKeyboardIconOnDemand(scancode);
    }

    const TextureManager::Image& TextureManager::LoadGamepadIconOnDemand(int buttonIndex, ButtonIconType type) {
        static const Image kEmpty{};
        const bool ps = (type == ButtonIconType::PlayStation);
        auto& iconMap = ps ? ps_icons_ : xbox_icons_;
        const auto& candidates = (ps ? ps_filename_map_ : xbox_filename_map_)[static_cast<std::size_t>(buttonIndex)];

        const int targetSize = std::clamp(static_cast<int>(StyleConfig::Get().modifierWidgetRadius * 4.f), 16, 1024);

        if (auto it = iconMap.find(buttonIndex); it != iconMap.end()) {
            if (it->second.loadedSize == targetSize) return it->second.valid() ? it->second : kEmpty;
        }

        // Wheeler's key/ folder is flat: Xbox and PlayStation hints sit side by side (spec 021, R3).
        for (const auto filename : candidates) {
            const std::string fullPath = key_icon_dir_ + "\\" + std::string{filename};
            Image img;
            if (LoadSVG(fullPath.c_str(), img, targetSize)) {
                img.loadedSize = targetSize;

                if (auto it = iconMap.find(buttonIndex); it != iconMap.end())
                    if (it->second.texture) it->second.texture->Release();

                MAGIC_DEBUG_LOG("[TextureManager] Lazy loaded button icon: {} ({}px)", filename, targetSize);

                iconMap[buttonIndex] = img;
                return iconMap[buttonIndex];
            }
            if (IsRegularFile(fullPath)) spdlog::error("[TextureManager] Failed to load: {}", fullPath);
        }

        // No candidate loaded: keep a texture of an earlier size if there is one, else cache the empty sentinel. Either
        // way it is marked with this size, so the files are not read again until the size changes.
        if (auto it = iconMap.find(buttonIndex); it != iconMap.end() && it->second.valid()) {
            it->second.loadedSize = targetSize;
            return it->second;
        }
        MAGIC_DEBUG_LOG("[TextureManager] hint icon missing: {} index={} tried={}", ps ? "ps" : "xbox", buttonIndex,
                        JoinNames(candidates));
        Image sentinel{};
        sentinel.loadedSize = targetSize;
        iconMap[buttonIndex] = sentinel;
        return kEmpty;
    }

    const TextureManager::Image& TextureManager::LoadKeyboardIconOnDemand(int scancode) {
        static const Image kEmpty{};

        const int targetSize = std::clamp(static_cast<int>(StyleConfig::Get().modifierWidgetRadius * 4.f), 16, 1024);

        if (auto it = keyboard_icons_.find(scancode); it != keyboard_icons_.end()) {
            if (it->second.loadedSize == targetSize) return it->second.valid() ? it->second : kEmpty;
        }

        auto tryLoad = [&](const std::string& filename) -> bool {
            const std::string fullPath = key_icon_dir_ + "\\" + filename;
            Image img;
            if (LoadSVG(fullPath.c_str(), img, targetSize)) {
                img.loadedSize = targetSize;

                if (auto it = keyboard_icons_.find(scancode); it != keyboard_icons_.end())
                    if (it->second.texture) it->second.texture->Release();

                MAGIC_DEBUG_LOG("[TextureManager] Lazy loaded keyboard icon: {} ({}px)", filename, targetSize);

                keyboard_icons_[scancode] = img;
                return true;
            }
            if (IsRegularFile(fullPath)) spdlog::error("[TextureManager] Failed to load: {}", fullPath);
            return false;
        };

        for (auto const& [filename, idx] : kb_named_map_) {
            if (idx != scancode) continue;
            if (tryLoad(filename)) return keyboard_icons_[scancode];

            if (auto it = keyboard_icons_.find(scancode); it != keyboard_icons_.end() && it->second.valid()) {
                it->second.loadedSize = targetSize;
                return it->second;
            }
            MAGIC_DEBUG_LOG("[TextureManager] hint icon missing: kb index={} tried={}", scancode, filename);
            Image sentinel{};
            sentinel.loadedSize = targetSize;
            keyboard_icons_[scancode] = sentinel;
            return kEmpty;
        }

        const std::string hexName = std::format("{:02x}.svg", static_cast<unsigned>(scancode));
        if (tryLoad(hexName)) return keyboard_icons_[scancode];

        if (auto it = keyboard_icons_.find(scancode); it != keyboard_icons_.end() && it->second.valid()) {
            it->second.loadedSize = targetSize;
            return it->second;
        }
        MAGIC_DEBUG_LOG("[TextureManager] hint icon missing: kb index={} tried={}", scancode, hexName);
        Image sentinel{};
        sentinel.loadedSize = targetSize;
        keyboard_icons_[scancode] = sentinel;
        return kEmpty;
    }

    SpellIconType TextureManager::ClassifySpell(const RE::SpellItem* spell) {
        using enum IntegratedMagic::SpellIconType;
        if (!spell) return spell_default;

        using SpellType = RE::MagicSystem::SpellType;
        if (spell->GetSpellType() == SpellType::kLesserPower || spell->GetSpellType() == SpellType::kPower)
            return power;
        if (spell->GetSpellType() == SpellType::kVoicePower) return shout;

        const auto* fx = spell->GetCostliestEffectItem();
        if (!fx || !fx->baseEffect) return spell_default;

        auto school = fx->baseEffect->GetMagickSkill();
        if (school == RE::ActorValue::kNone) school = fx->baseEffect->data.primaryAV;

        switch (school) {
            using enum RE::ActorValue;

            case kAlteration:
                return alteration;
            case kConjuration:
                return conjuration;
            case kIllusion:
                return illusion;
            case kRestoration:
                return restoration;

            case kDestruction: {
                const auto resist = fx->baseEffect->data.resistVariable;
                if (resist == RE::ActorValue::kResistFire) return destruction_fire;
                if (resist == RE::ActorValue::kResistShock) return destruction_shock;
                if (resist == RE::ActorValue::kResistFrost) return destruction_frost;
                return destruction;
            }

            default:
                return spell_default;
        }
    }

    bool DecodeSvgFile(const char* path, int targetSize, DecodedSvg& out) {
        auto* svg = nsvgParseFromFile(path, "px", 96.0f);
        if (!svg) return false;

        const float svgW = svg->width;
        const float svgH = svg->height;

        if (svgW <= 0.f || svgH <= 0.f) {
            nsvgDelete(svg);
            return false;
        }

        float scale = 1.f;
        int w, h;
        if (targetSize > 0) {
            scale = static_cast<float>(targetSize) / std::max(svgW, svgH);
            w = targetSize;
            h = targetSize;
        } else {
            w = static_cast<int>(svgW);
            h = static_cast<int>(svgH);
        }
        if (w <= 0 || h <= 0) {
            nsvgDelete(svg);
            return false;
        }

        auto* rast = nsvgCreateRasterizer();
        if (!rast) {
            nsvgDelete(svg);
            return false;
        }

        out.rgba.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u, 0);

        const float tx = (w - svgW * scale) * 0.5f;
        const float ty = (h - svgH * scale) * 0.5f;
        nsvgRasterize(rast, svg, tx, ty, scale, out.rgba.data(), w, h, w * 4);
        nsvgDelete(svg);
        nsvgDeleteRasterizer(rast);

        out.width = w;
        out.height = h;
        return true;
    }

    bool TextureManager::CreateTextureFromPixels(const DecodedSvg& px, Image& out) {
        auto* device = RE::BSGraphics::Renderer::GetDevice();
        if (!device) {
            spdlog::error("[TextureManager] BSGraphics::Renderer::GetDevice() retornou null.");
            return false;
        }
        if (px.width <= 0 || px.height <= 0 || px.rgba.empty()) return false;

        auto* d3dDevice = reinterpret_cast<ID3D11Device*>(device);

        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = static_cast<UINT>(px.width);
        desc.Height = static_cast<UINT>(px.height);
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        D3D11_SUBRESOURCE_DATA sub{};
        sub.pSysMem = px.rgba.data();
        sub.SysMemPitch = static_cast<UINT>(px.width * 4);

        ID3D11Texture2D* tex{nullptr};
        HRESULT hr = d3dDevice->CreateTexture2D(&desc, &sub, &tex);
        out.sourcePixels = px.rgba;
        if (FAILED(hr) || !tex) return false;

        D3D11_SHADER_RESOURCE_VIEW_DESC srv_desc{};
        srv_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        srv_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srv_desc.Texture2D.MipLevels = 1;
        srv_desc.Texture2D.MostDetailedMip = 0;

        hr = d3dDevice->CreateShaderResourceView(tex, &srv_desc, &out.texture);
        tex->Release();
        if (FAILED(hr)) return false;

        out.width = px.width;
        out.height = px.height;
        return true;
    }

    bool TextureManager::LoadSVG(const char* path, Image& out, int targetSize) {
        if (!RE::BSGraphics::Renderer::GetDevice()) {
            spdlog::error("[TextureManager] BSGraphics::Renderer::GetDevice() retornou null.");
            return false;
        }
        DecodedSvg px;
        return DecodeSvgFile(path, targetSize, px) && CreateTextureFromPixels(px, out);
    }
}
