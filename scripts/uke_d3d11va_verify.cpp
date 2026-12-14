// SPDX-License-Identifier: AGPL-3.0-or-later
// Submit the complete, self-contained 128x128 Iris samples through the WDDM
// video DDI and compare the resulting NV12 textures to software decoding.
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <array>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;
static constexpr UINT width = 128;
static constexpr UINT height = 128;
static constexpr UINT rows = height + height / 2;

#define CHECK(call) do { const HRESULT result = (call); if (FAILED(result)) { \
    std::printf("%s failed 0x%08lx\n", #call, static_cast<unsigned long>(result)); \
    return false; } } while (0)

static bool readFile(const std::string &path, std::vector<BYTE> &bytes) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    const std::streamoff length = stream.tellg();
    if (length <= 0 || length > 1024 * 1024) {
        std::printf("Missing or invalid sample: %s\n", path.c_str());
        return false;
    }
    bytes.resize(static_cast<size_t>(length));
    stream.seekg(0);
    return bool(stream.read(reinterpret_cast<char *>(bytes.data()), length));
}

static bool submit(ID3D11VideoContext *video, ID3D11VideoDecoder *decoder,
                   const std::vector<BYTE> &stream) {
    constexpr auto type = D3D11_VIDEO_DECODER_BUFFER_BITSTREAM;
    void *ptr = nullptr;
    UINT capacity = 0;
    CHECK(video->GetDecoderBuffer(decoder, type, &capacity, &ptr));
    const bool fits = stream.size() <= capacity;
    if (fits) std::memcpy(ptr, stream.data(), stream.size());
    CHECK(video->ReleaseDecoderBuffer(decoder, type));
    if (!fits) {
        std::printf("Bitstream too large for %u byte buffer\n", capacity);
        return false;
    }
    D3D11_VIDEO_DECODER_BUFFER_DESC buffer{};
    buffer.BufferType = type;
    buffer.DataSize = static_cast<UINT>(stream.size());
    CHECK(video->SubmitDecoderBuffers(decoder, 1, &buffer));
    return true;
}

struct Sample {
    std::string name;
    std::vector<BYTE> stream, reference;
};

static bool compare(ID3D11DeviceContext *context, ID3D11Texture2D *output,
                    ID3D11Texture2D *staging, UINT slice, const Sample &sample) {
    context->CopySubresourceRegion(staging, 0, 0, 0, 0, output, slice, nullptr);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    CHECK(context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped));
    unsigned mismatch = 0;
    const auto *pixels = static_cast<const BYTE *>(mapped.pData);
    for (UINT y = 0; y < rows; ++y) {
        for (UINT x = 0; x < width; ++x) {
            if (pixels[y * mapped.RowPitch + x] != sample.reference[y * width + x]) ++mismatch;
        }
    }
    context->Unmap(staging, 0);
    std::printf("slice=%u %s stream=%zu pitch=%u bytes=%zu mismatch=%u\n", slice,
                sample.name.c_str(), sample.stream.size(), mapped.RowPitch, sample.reference.size(), mismatch);
    return mismatch == 0;
}

static bool decode(ID3D11Device *device, ID3D11DeviceContext *context,
                   const GUID &profile, const char *extension, bool pipeline) {
    constexpr UINT depth = 3;
    const UINT count = pipeline ? depth : 1;
    std::array<Sample, depth> samples;
    for (UINT i = 0; i < count; ++i) {
        auto &sample = samples[i];
        sample.name = "frame" + (i ? std::to_string(i) : std::string{}) + "." + extension;
        if (!readFile(sample.name, sample.stream) ||
            !readFile(sample.name + ".nv12", sample.reference) ||
            sample.reference.size() != width * rows) return false;
        for (UINT j = 0; j < i; ++j) {
            if (samples[j].reference == sample.reference) {
                std::printf("Duplicate reference %s\n", sample.name.c_str());
                return false;
            }
        }
    }

    ComPtr<ID3D11VideoDevice> video;
    ComPtr<ID3D11VideoContext> vc;
    CHECK(device->QueryInterface(IID_PPV_ARGS(&video)));
    CHECK(context->QueryInterface(IID_PPV_ARGS(&vc)));
    D3D11_VIDEO_DECODER_DESC desc{profile, width, height, DXGI_FORMAT_NV12};
    D3D11_VIDEO_DECODER_CONFIG config{};
    CHECK(video->GetVideoDecoderConfig(&desc, 0, &config));
    ComPtr<ID3D11VideoDecoder> decoder;
    CHECK(video->CreateVideoDecoder(&desc, &config, &decoder));

    D3D11_TEXTURE2D_DESC tex{};
    tex.Width = width;
    tex.Height = height;
    const UINT viewCount = pipeline ? depth + 1 : 1;
    tex.ArraySize = config.ConfigMinRenderTargetBuffCount;
    if (tex.ArraySize < viewCount) tex.ArraySize = viewCount;
    tex.MipLevels = tex.SampleDesc.Count = 1;
    tex.Format = desc.OutputFormat;
    tex.BindFlags = D3D11_BIND_DECODER;
    ComPtr<ID3D11Texture2D> output, staging;
    CHECK(device->CreateTexture2D(&tex, nullptr, &output));
    D3D11_VIDEO_DECODER_OUTPUT_VIEW_DESC viewDesc{};
    viewDesc.DecodeProfile = profile;
    viewDesc.ViewDimension = D3D11_VDOV_DIMENSION_TEXTURE2D;
    std::array<ComPtr<ID3D11VideoDecoderOutputView>, depth + 1> views;
    for (UINT i = 0; i < viewCount; ++i) {
        viewDesc.Texture2D.ArraySlice = i;
        CHECK(video->CreateVideoDecoderOutputView(output.Get(), &viewDesc, &views[i]));
    }

    tex.ArraySize = 1;
    tex.BindFlags = 0;
    tex.Usage = D3D11_USAGE_STAGING;
    tex.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    CHECK(device->CreateTexture2D(&tex, nullptr, &staging));
    auto send = [&](UINT slice, const Sample &sample) {
        CHECK(vc->DecoderBeginFrame(decoder.Get(), views[slice].Get(), 0, nullptr));
        const bool submitted = submit(vc.Get(), decoder.Get(), sample.stream);
        CHECK(vc->DecoderEndFrame(decoder.Get()));
        return submitted;
    };
    auto read = [&](UINT slice, const Sample &sample) {
        return compare(context, output.Get(), staging.Get(), slice, sample);
    };

    // The first frame sets up the Iris output ring and completes synchronously.
    const UINT initial = pipeline ? depth : 0;
    if (!send(initial, samples[0]) || !read(initial, samples[0])) return false;
    if (!pipeline) return true;

    // Submit all three slices before any read. Rotate the sample-to-slice
    // mapping on every pass so stale or misrouted frames cannot pass.
    for (UINT pass = 0; pass < depth; ++pass) {
        for (UINT slice = 0; slice < depth; ++slice) {
            if (!send(slice, samples[(pass + slice) % depth])) return false;
        }
        for (UINT slice : {2u, 0u, 1u}) {
            if (!read(slice, samples[(pass + slice) % depth])) return false;
        }
    }
    return true;
}

static bool run(bool pipeline) {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    D3D_FEATURE_LEVEL level{};
    CHECK(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_VIDEO_SUPPORT,
                            nullptr, 0, D3D11_SDK_VERSION, &device, &level, &context));
    return level >= D3D_FEATURE_LEVEL_11_0 &&
           decode(device.Get(), context.Get(), D3D11_DECODER_PROFILE_H264_VLD_NOFGT, "h264", pipeline) &&
           decode(device.Get(), context.Get(), D3D11_DECODER_PROFILE_HEVC_VLD_MAIN, "hevc", pipeline) &&
           (pipeline || decode(device.Get(), context.Get(), D3D11_DECODER_PROFILE_VP9_VLD_PROFILE0, "vp9", false));
}

int main(int argc, char **argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const bool pipeline = argc == 2 && std::strcmp(argv[1], "--pipeline") == 0;
    if (argc != 1 && !pipeline) {
        std::fprintf(stderr, "Usage: %s [--pipeline]\n", argv[0]);
        return 2;
    }
    if (!run(pipeline)) return 1;
    std::puts("D3D11VA_READBACK=PASS");
    return 0;
}
