#include "window_impl.hpp"

#if defined(VIZ_PLATFORM_LINUX)
#define GLFW_EXPOSE_NATIVE_X11
#ifdef GLFW_PLATFORM_WAYLAND
#define GLFW_EXPOSE_NATIVE_WAYLAND
#endif
#include <GLFW/glfw3native.h>
#include <cerrno>
#include <fcntl.h>
#include <pthread.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "EngineFactoryOpenGL.h"
#include "EngineFactoryVk.h"
#include "NativeWindow.h"
#include "imgui.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <stdexcept>
#include <string>

namespace viz {

namespace {

std::atomic<int> g_window_count{0};

using GlReadPixelsFn = void (*)(int, int, int, int, unsigned int, unsigned int, void*);
constexpr unsigned int kGlRgba = 0x1908u;
constexpr unsigned int kGlUnsignedByte = 0x1401u;

void diligent_log_callback(Diligent::DEBUG_MESSAGE_SEVERITY severity, const Diligent::Char* message, const Diligent::Char* /*function*/, const Diligent::Char* /*file*/, int /*line*/) {
    if (severity < Diligent::DEBUG_MESSAGE_SEVERITY_WARNING) {
        return;
    }
    if (severity == Diligent::DEBUG_MESSAGE_SEVERITY_WARNING && message) {
        if (std::strstr(message, "SetCurrentThreadName is not implemented") != nullptr || std::strstr(message, "is less than the header version") != nullptr) {
            return;
        }
    }
    const char* level = (severity == Diligent::DEBUG_MESSAGE_SEVERITY_WARNING) ? "Warning" : "Error";
    std::fprintf(stderr, "Viz [%s]: %s\n", level, message ? message : "");
}

static void on_glfw_error(int code, const char* desc) {
    std::fprintf(stderr, "Viz [GLFW %d]: %s\n", code, desc ? desc : "");
}

void ensure_glfw_init(Backend backend, WindowPlatform platform) {
    if (g_window_count.fetch_add(1) == 0) {
        glfwSetErrorCallback(&on_glfw_error);
#ifdef GLFW_ANY_PLATFORM
        if (platform == WindowPlatform::X11 || (backend == Backend::OpenGL && platform == WindowPlatform::Auto)) {
            if (glfwPlatformSupported(GLFW_PLATFORM_X11)) {
                glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_X11);
            }
        } else if (platform == WindowPlatform::Wayland) {
            if (backend == Backend::OpenGL) {
                g_window_count.fetch_sub(1);
                throw std::runtime_error("Diligent OpenGL backend requires X11; cannot force Wayland");
            }
            if (glfwPlatformSupported(GLFW_PLATFORM_WAYLAND)) {
                glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_WAYLAND);
            }
        } else {
            glfwInitHint(GLFW_PLATFORM, GLFW_ANY_PLATFORM);
        }
#else
        (void)backend;
        (void)platform;
#endif
        if (glfwInit() != GLFW_TRUE) {
#ifdef GLFW_ANY_PLATFORM
            if (platform == WindowPlatform::Auto && glfwPlatformSupported(GLFW_PLATFORM_X11)) {
                glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_X11);
                if (glfwInit() == GLFW_TRUE) {
                    return;
                }
            }
#endif
            g_window_count.fetch_sub(1);
            throw std::runtime_error("Failed to initialize GLFW");
        }
    }
}

void release_glfw() {
    if (g_window_count.fetch_sub(1) == 1) {
        glfwTerminate();
    }
}

std::string lowercase_ext(const std::string& path) {
    const std::size_t dot = path.find_last_of('.');
    if (dot == std::string::npos) {
        return {};
    }
    std::string ext = path.substr(dot);
    for (char& ch : ext) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return ext;
}

std::string sanitize_stem(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (char ch : raw) {
        const unsigned char uch = static_cast<unsigned char>(ch);
        if (std::isalnum(uch) || ch == '-' || ch == '_') {
            out.push_back(ch);
        } else if (ch == ' ') {
            out.push_back('_');
        }
    }
    return out.empty() ? std::string("viz") : out;
}

std::string get_executable_stem(const std::string& fallback_title) {
#if defined(VIZ_PLATFORM_LINUX)
    char buf[4096];
    const ssize_t len = ::readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (len > 0) {
        buf[len] = '\0';
        std::string full(buf);
        const std::size_t slash = full.find_last_of('/');
        const std::string base = (slash == std::string::npos) ? full : full.substr(slash + 1);
        if (!base.empty()) {
            return sanitize_stem(base);
        }
    }
#endif
    return sanitize_stem(fallback_title);
}

bool file_exists(const std::string& path) {
    struct stat st{};
    return ::stat(path.c_str(), &st) == 0;
}

const char* find_system_ttf() {
    static constexpr const char* kCandidates[] = {
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/truetype/ubuntu/Ubuntu-R.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
    };
    for (const char* path : kCandidates) {
        if (file_exists(path)) {
            return path;
        }
    }
    return nullptr;
}

std::string ffmpeg_safe_output_path(const std::string& path) {
    if (!path.empty() && path.front() != '/' && path.find(':') != std::string::npos) {
        return "./" + path;
    }
    return path;
}

bool write_all_fd(int fd, const std::uint8_t* data, std::size_t bytes) {
    std::size_t written = 0;
    while (written < bytes) {
        const ssize_t n = ::write(fd, data + written, bytes - written);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        written += static_cast<std::size_t>(n);
    }
    return true;
}

bool spawn_ffmpeg_pipe(const std::vector<std::string>& args, int& out_stdin_fd, pid_t& out_pid) {
    int stdin_pipe[2] = {-1, -1};
    if (::pipe2(stdin_pipe, O_CLOEXEC) != 0) {
        return false;
    }

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, stdin_pipe[0], STDIN_FILENO);
    if (stdin_pipe[0] != STDIN_FILENO) {
        posix_spawn_file_actions_addclose(&actions, stdin_pipe[0]);
    }
    posix_spawn_file_actions_addclose(&actions, stdin_pipe[1]);
    posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);

    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (const std::string& s : args) {
        argv.push_back(const_cast<char*>(s.c_str()));
    }
    argv.push_back(nullptr);

    pid_t pid = -1;
    const int rc = ::posix_spawnp(&pid, argv[0], &actions, nullptr, argv.data(), ::environ);
    posix_spawn_file_actions_destroy(&actions);
    ::close(stdin_pipe[0]);

    if (rc != 0) {
        ::close(stdin_pipe[1]);
        std::fprintf(stderr, "Viz [Error]: Failed to launch ffmpeg (%s). Make sure ffmpeg is installed and in PATH.\n", std::strerror(rc));
        return false;
    }

    out_stdin_fd = stdin_pipe[1];
    out_pid = pid;
    return true;
}

// --- Inbuilt lossless RGB image writers (PNG, BMP, PPM) ---

void push_be32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    out.push_back(static_cast<std::uint8_t>((v >> 24) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>(v & 0xFFu));
}

std::uint32_t crc32_update(std::uint32_t crc, const std::uint8_t* data, std::size_t len) {
    crc = ~crc;
    for (std::size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            const std::uint32_t mask = (crc & 1u) ? 0xEDB88320u : 0u;
            crc = (crc >> 1) ^ mask;
        }
    }
    return ~crc;
}

void append_png_chunk(std::vector<std::uint8_t>& out, const char type[4], const std::uint8_t* data, std::size_t len) {
    push_be32(out, static_cast<std::uint32_t>(len));
    out.push_back(static_cast<std::uint8_t>(type[0]));
    out.push_back(static_cast<std::uint8_t>(type[1]));
    out.push_back(static_cast<std::uint8_t>(type[2]));
    out.push_back(static_cast<std::uint8_t>(type[3]));
    if (len > 0) {
        out.insert(out.end(), data, data + len);
    }
    std::uint32_t crc = crc32_update(0u, reinterpret_cast<const std::uint8_t*>(type), 4);
    if (len > 0) {
        crc = crc32_update(crc, data, len);
    }
    push_be32(out, crc);
}

struct BitWriter {
    std::vector<std::uint8_t> bytes;
    std::uint32_t acc = 0;
    int bit_count = 0;

    void write_bits(std::uint32_t val, int n) {
        for (int i = 0; i < n; ++i) {
            acc |= ((val >> static_cast<unsigned>(i)) & 1u) << static_cast<unsigned>(bit_count);
            if (++bit_count == 8) {
                bytes.push_back(static_cast<std::uint8_t>(acc));
                acc = 0;
                bit_count = 0;
            }
        }
    }

    void write_huff(std::uint32_t code, int n) {
        for (int i = n - 1; i >= 0; --i) {
            acc |= ((code >> static_cast<unsigned>(i)) & 1u) << static_cast<unsigned>(bit_count);
            if (++bit_count == 8) {
                bytes.push_back(static_cast<std::uint8_t>(acc));
                acc = 0;
                bit_count = 0;
            }
        }
    }

    void flush() {
        if (bit_count > 0) {
            bytes.push_back(static_cast<std::uint8_t>(acc));
            acc = 0;
            bit_count = 0;
        }
    }
};

void emit_fixed_lit(BitWriter& bw, std::uint32_t sym) {
    if (sym <= 143u) {
        bw.write_huff(0x30u + sym, 8);
    } else if (sym <= 255u) {
        bw.write_huff(0x190u + (sym - 144u), 9);
    } else if (sym <= 279u) {
        bw.write_huff(sym - 256u, 7);
    } else {
        bw.write_huff(0xC0u + (sym - 280u), 8);
    }
}

std::vector<std::uint8_t> deflate_zlib_fixed(const std::vector<std::uint8_t>& src) {
    static constexpr std::uint16_t kLenBase[29] = {
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258,
    };
    static constexpr std::uint8_t kLenExtra[29] = {
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0,
    };
    static constexpr std::uint16_t kDistBase[30] = {
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577,
    };
    static constexpr std::uint8_t kDistExtra[30] = {
        0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13,
    };

    constexpr std::size_t kHashBits = 15;
    constexpr std::size_t kHashSize = 1u << kHashBits;
    constexpr std::size_t kWindow = 32768u;
    constexpr std::size_t kMaxChain = 16u;

    std::vector<std::int32_t> head(kHashSize, -1);
    std::vector<std::int32_t> prev(kWindow, -1);

    auto hash3 = [&](std::size_t pos) -> std::size_t {
        const std::uint32_t v = (static_cast<std::uint32_t>(src[pos]) << 10) ^ (static_cast<std::uint32_t>(src[pos + 1]) << 5) ^ static_cast<std::uint32_t>(src[pos + 2]);
        return (v * 2654435761u) >> (32u - kHashBits);
    };

    BitWriter bw;
    bw.bytes.reserve(src.size() / 4 + 64);
    bw.bytes.push_back(0x78u);
    bw.bytes.push_back(0x9Cu);
    bw.write_bits(1u, 1); // BFINAL = 1
    bw.write_bits(1u, 2); // BTYPE = 01 (Fixed Huffman)

    const std::size_t n = src.size();
    std::size_t pos = 0;

    while (pos < n) {
        std::size_t best_len = 0;
        std::size_t best_dist = 0;

        if (pos + 2 < n) {
            const std::size_t h = hash3(pos);
            std::int32_t cur = head[h];
            prev[pos & (kWindow - 1u)] = cur;
            head[h] = static_cast<std::int32_t>(pos);

            const std::size_t max_len = std::min<std::size_t>(258u, n - pos);
            for (std::size_t chain = 0; chain < kMaxChain && cur >= 0; ++chain) {
                const std::size_t cpos = static_cast<std::size_t>(cur);
                const std::size_t dist = pos - cpos;
                if (dist == 0 || dist > kWindow) {
                    break;
                }
                if (src[cpos + best_len] == src[pos + best_len]) {
                    std::size_t mlen = 0;
                    while (mlen < max_len && src[cpos + mlen] == src[pos + mlen]) {
                        ++mlen;
                    }
                    if (mlen >= 3 && mlen > best_len) {
                        best_len = mlen;
                        best_dist = dist;
                        if (best_len == max_len) {
                            break;
                        }
                    }
                }
                cur = prev[cpos & (kWindow - 1u)];
            }
        }

        if (best_len >= 3) {
            int lidx = 0;
            while (lidx + 1 < 29 && kLenBase[lidx + 1] <= best_len) {
                ++lidx;
            }
            emit_fixed_lit(bw, static_cast<std::uint32_t>(257 + lidx));
            if (kLenExtra[lidx] > 0) {
                bw.write_bits(static_cast<std::uint32_t>(best_len - kLenBase[lidx]), kLenExtra[lidx]);
            }

            int didx = 0;
            while (didx + 1 < 30 && kDistBase[didx + 1] <= best_dist) {
                ++didx;
            }
            bw.write_huff(static_cast<std::uint32_t>(didx), 5);
            if (kDistExtra[didx] > 0) {
                bw.write_bits(static_cast<std::uint32_t>(best_dist - kDistBase[didx]), kDistExtra[didx]);
            }

            const std::size_t end_match = std::min(pos + best_len, n > 2 ? n - 2 : std::size_t{0});
            for (std::size_t k = pos + 1; k < end_match; ++k) {
                const std::size_t hk = hash3(k);
                prev[k & (kWindow - 1u)] = head[hk];
                head[hk] = static_cast<std::int32_t>(k);
            }
            pos += best_len;
        } else {
            emit_fixed_lit(bw, src[pos]);
            ++pos;
        }
    }

    emit_fixed_lit(bw, 256u); // End of block
    bw.flush();

    std::uint32_t s1 = 1u;
    std::uint32_t s2 = 0u;
    for (std::uint8_t b : src) {
        s1 = (s1 + b) % 65521u;
        s2 = (s2 + s1) % 65521u;
    }
    push_be32(bw.bytes, (s2 << 16) | s1);
    return bw.bytes;
}

bool write_png_rgb(const std::string& path, int w, int h, const std::vector<std::uint8_t>& rgb) {
    const std::size_t row_bytes = static_cast<std::size_t>(w) * 3u;
    std::vector<std::uint8_t> scanlines;
    scanlines.reserve(static_cast<std::size_t>(h) * (1u + row_bytes));

    for (int y = 0; y < h; ++y) {
        scanlines.push_back(1u); // PNG Sub filter
        const std::size_t row_off = static_cast<std::size_t>(y) * row_bytes;
        for (std::size_t i = 0; i < row_bytes; ++i) {
            const std::uint8_t cur = rgb[row_off + i];
            const std::uint8_t left = (i >= 3u) ? rgb[row_off + i - 3u] : 0u;
            scanlines.push_back(static_cast<std::uint8_t>(cur - left));
        }
    }

    const std::vector<std::uint8_t> zlib = deflate_zlib_fixed(scanlines);
    std::vector<std::uint8_t> png = {0x89u, 'P', 'N', 'G', 0x0Du, 0x0Au, 0x1Au, 0x0Au};

    std::vector<std::uint8_t> ihdr;
    push_be32(ihdr, static_cast<std::uint32_t>(w));
    push_be32(ihdr, static_cast<std::uint32_t>(h));
    ihdr.push_back(8u);
    ihdr.push_back(2u);
    ihdr.push_back(0u);
    ihdr.push_back(0u);
    ihdr.push_back(0u);
    append_png_chunk(png, "IHDR", ihdr.data(), ihdr.size());
    append_png_chunk(png, "IDAT", zlib.data(), zlib.size());
    append_png_chunk(png, "IEND", nullptr, 0);

    std::ofstream ofs(path, std::ios::binary);
    if (!ofs) {
        return false;
    }
    ofs.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    return static_cast<bool>(ofs);
}

bool write_bmp_rgb(const std::string& path, int w, int h, const std::vector<std::uint8_t>& rgb) {
    const int row_bytes = w * 3;
    const int pad = (4 - (row_bytes % 4)) % 4;
    const std::uint32_t img_size = static_cast<std::uint32_t>((row_bytes + pad) * h);
    const std::uint32_t file_size = 54u + img_size;

    std::uint8_t hdr[54] = {};
    hdr[0] = 'B';
    hdr[1] = 'M';
    hdr[2] = static_cast<std::uint8_t>(file_size & 0xFFu);
    hdr[3] = static_cast<std::uint8_t>((file_size >> 8) & 0xFFu);
    hdr[4] = static_cast<std::uint8_t>((file_size >> 16) & 0xFFu);
    hdr[5] = static_cast<std::uint8_t>((file_size >> 24) & 0xFFu);
    hdr[10] = 54u;
    hdr[14] = 40u;
    hdr[18] = static_cast<std::uint8_t>(w & 0xFF);
    hdr[19] = static_cast<std::uint8_t>((w >> 8) & 0xFF);
    hdr[20] = static_cast<std::uint8_t>((w >> 16) & 0xFF);
    hdr[21] = static_cast<std::uint8_t>((w >> 24) & 0xFF);
    hdr[22] = static_cast<std::uint8_t>(h & 0xFF);
    hdr[23] = static_cast<std::uint8_t>((h >> 8) & 0xFF);
    hdr[24] = static_cast<std::uint8_t>((h >> 16) & 0xFF);
    hdr[25] = static_cast<std::uint8_t>((h >> 24) & 0xFF);
    hdr[26] = 1u;
    hdr[28] = 24u;

    std::ofstream ofs(path, std::ios::binary);
    if (!ofs) {
        return false;
    }
    ofs.write(reinterpret_cast<const char*>(hdr), 54);
    std::vector<std::uint8_t> row_buf(static_cast<std::size_t>(row_bytes + pad), 0u);
    for (int y = h - 1; y >= 0; --y) {
        const std::size_t src_off = static_cast<std::size_t>(y) * static_cast<std::size_t>(row_bytes);
        for (int x = 0; x < w; ++x) {
            const std::size_t si = src_off + static_cast<std::size_t>(x) * 3u;
            const std::size_t di = static_cast<std::size_t>(x) * 3u;
            row_buf[di + 0] = rgb[si + 2];
            row_buf[di + 1] = rgb[si + 1];
            row_buf[di + 2] = rgb[si + 0];
        }
        ofs.write(reinterpret_cast<const char*>(row_buf.data()), static_cast<std::streamsize>(row_buf.size()));
    }
    return static_cast<bool>(ofs);
}

bool write_ppm_rgb(const std::string& path, int w, int h, const std::vector<std::uint8_t>& rgb) {
    std::ofstream ofs(path, std::ios::binary);
    if (!ofs) {
        return false;
    }
    ofs << "P6\n" << w << " " << h << "\n255\n";
    ofs.write(reinterpret_cast<const char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
    return static_cast<bool>(ofs);
}

Diligent::Uint32 pick_vk_adapter(Diligent::IEngineFactoryVk* factory, GpuPreference pref, int gpu_index) {
    Diligent::Uint32 num_adapters = 0;
    factory->EnumerateAdapters(Diligent::Version{}, num_adapters, nullptr);
    if (num_adapters == 0) {
        return Diligent::DEFAULT_ADAPTER_ID;
    }

    std::vector<Diligent::GraphicsAdapterInfo> adapters(num_adapters);
    factory->EnumerateAdapters(Diligent::Version{}, num_adapters, adapters.data());

    if (gpu_index >= 0 && static_cast<Diligent::Uint32>(gpu_index) < num_adapters) {
        const auto idx = static_cast<Diligent::Uint32>(gpu_index);
        std::fprintf(stdout, "Viz: Using Vulkan adapter [%u]: %s\n", idx, adapters[idx].Description);
        return idx;
    }

    auto score = [pref](Diligent::ADAPTER_TYPE type) -> int {
        switch (pref) {
        case GpuPreference::Integrated:
            switch (type) {
            case Diligent::ADAPTER_TYPE_INTEGRATED:
                return 3;
            case Diligent::ADAPTER_TYPE_DISCRETE:
                return 2;
            case Diligent::ADAPTER_TYPE_UNKNOWN:
                return 1;
            case Diligent::ADAPTER_TYPE_SOFTWARE:
            default:
                return 0;
            }
        case GpuPreference::Software:
            switch (type) {
            case Diligent::ADAPTER_TYPE_SOFTWARE:
                return 3;
            case Diligent::ADAPTER_TYPE_INTEGRATED:
                return 2;
            case Diligent::ADAPTER_TYPE_DISCRETE:
                return 1;
            case Diligent::ADAPTER_TYPE_UNKNOWN:
            default:
                return 0;
            }
        case GpuPreference::Auto:
        case GpuPreference::Discrete:
        default:
            switch (type) {
            case Diligent::ADAPTER_TYPE_DISCRETE:
                return 3;
            case Diligent::ADAPTER_TYPE_INTEGRATED:
                return 2;
            case Diligent::ADAPTER_TYPE_UNKNOWN:
                return 1;
            case Diligent::ADAPTER_TYPE_SOFTWARE:
            default:
                return 0;
            }
        }
    };

    Diligent::Uint32 best = 0;
    int best_score = -1;
    for (Diligent::Uint32 i = 0; i < num_adapters; ++i) {
        const int s = score(adapters[i].Type);
        if (s > best_score) {
            best_score = s;
            best = i;
        }
    }

    std::fprintf(stdout, "Viz: Using Vulkan adapter [%u]: %s\n", best, adapters[best].Description);
    return best;
}

Diligent::Uint32 pick_msaa_samples(Diligent::IRenderDevice* dev, Diligent::TEXTURE_FORMAT color_fmt, Diligent::TEXTURE_FORMAT depth_fmt, int requested) {
    if (!dev || requested <= 1) {
        return 1u;
    }
    const auto c_mask = static_cast<Diligent::Uint32>(dev->GetTextureFormatInfoExt(color_fmt).SampleCounts);
    const auto d_mask = static_cast<Diligent::Uint32>(dev->GetTextureFormatInfoExt(depth_fmt).SampleCounts);
    const Diligent::Uint32 both = c_mask & d_mask;
    for (Diligent::Uint32 s : {8u, 4u, 2u}) {
        if (s <= static_cast<Diligent::Uint32>(requested) && (both & s) != 0u) {
            return s;
        }
    }
    return 1u;
}

void block_sigpipe_on_thread() {
#if defined(VIZ_PLATFORM_LINUX)
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGPIPE);
    ::pthread_sigmask(SIG_BLOCK, &set, nullptr);
#endif
}

std::string normalize_screenshot_path(const std::string& path) {
    const std::string ext = lowercase_ext(path);
    if (ext == ".png" || ext == ".bmp" || ext == ".ppm" || ext == ".jpg" || ext == ".jpeg" || ext == ".webp") {
        return path;
    }
    if (!ext.empty()) {
        std::fprintf(stderr, "Viz [Warning]: Unsupported screenshot extension '%s'; appending '.png'.\n", ext.c_str());
    }
    return path + ".png";
}

bool write_image_via_ffmpeg(const std::string& path, int w, int h, const std::vector<std::uint8_t>& rgb) {
    const std::vector<std::string> args = {
        "ffmpeg",
        "-y",
        "-hide_banner",
        "-loglevel",
        "error",
        "-f",
        "rawvideo",
        "-pix_fmt",
        "rgb24",
        "-s",
        std::to_string(w) + "x" + std::to_string(h),
        "-i",
        "-",
        "-frames:v",
        "1",
        ffmpeg_safe_output_path(path),
    };
    int fd = -1;
    pid_t pid = -1;
    if (!spawn_ffmpeg_pipe(args, fd, pid)) {
        return false;
    }
    const bool ok = write_all_fd(fd, rgb.data(), rgb.size());
    ::close(fd);
    int status = 0;
    ::waitpid(pid, &status, 0);
    return ok && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

int to_glfw_key(Key key) {
    switch (key) {
    case Key::A:
        return GLFW_KEY_A;
    case Key::B:
        return GLFW_KEY_B;
    case Key::C:
        return GLFW_KEY_C;
    case Key::D:
        return GLFW_KEY_D;
    case Key::E:
        return GLFW_KEY_E;
    case Key::F:
        return GLFW_KEY_F;
    case Key::G:
        return GLFW_KEY_G;
    case Key::H:
        return GLFW_KEY_H;
    case Key::I:
        return GLFW_KEY_I;
    case Key::J:
        return GLFW_KEY_J;
    case Key::K:
        return GLFW_KEY_K;
    case Key::L:
        return GLFW_KEY_L;
    case Key::M:
        return GLFW_KEY_M;
    case Key::N:
        return GLFW_KEY_N;
    case Key::O:
        return GLFW_KEY_O;
    case Key::P:
        return GLFW_KEY_P;
    case Key::Q:
        return GLFW_KEY_Q;
    case Key::R:
        return GLFW_KEY_R;
    case Key::S:
        return GLFW_KEY_S;
    case Key::T:
        return GLFW_KEY_T;
    case Key::U:
        return GLFW_KEY_U;
    case Key::V:
        return GLFW_KEY_V;
    case Key::W:
        return GLFW_KEY_W;
    case Key::X:
        return GLFW_KEY_X;
    case Key::Y:
        return GLFW_KEY_Y;
    case Key::Z:
        return GLFW_KEY_Z;
    case Key::Num0:
        return GLFW_KEY_0;
    case Key::Num1:
        return GLFW_KEY_1;
    case Key::Num2:
        return GLFW_KEY_2;
    case Key::Num3:
        return GLFW_KEY_3;
    case Key::Num4:
        return GLFW_KEY_4;
    case Key::Num5:
        return GLFW_KEY_5;
    case Key::Num6:
        return GLFW_KEY_6;
    case Key::Num7:
        return GLFW_KEY_7;
    case Key::Num8:
        return GLFW_KEY_8;
    case Key::Num9:
        return GLFW_KEY_9;
    case Key::Space:
        return GLFW_KEY_SPACE;
    case Key::Enter:
        return GLFW_KEY_ENTER;
    case Key::Escape:
        return GLFW_KEY_ESCAPE;
    case Key::Tab:
        return GLFW_KEY_TAB;
    case Key::Backspace:
        return GLFW_KEY_BACKSPACE;
    case Key::Delete:
        return GLFW_KEY_DELETE;
    case Key::Left:
        return GLFW_KEY_LEFT;
    case Key::Right:
        return GLFW_KEY_RIGHT;
    case Key::Up:
        return GLFW_KEY_UP;
    case Key::Down:
        return GLFW_KEY_DOWN;
    case Key::LeftShift:
        return GLFW_KEY_LEFT_SHIFT;
    case Key::RightShift:
        return GLFW_KEY_RIGHT_SHIFT;
    case Key::LeftControl:
        return GLFW_KEY_LEFT_CONTROL;
    case Key::RightControl:
        return GLFW_KEY_RIGHT_CONTROL;
    case Key::LeftAlt:
        return GLFW_KEY_LEFT_ALT;
    case Key::RightAlt:
        return GLFW_KEY_RIGHT_ALT;
    case Key::F1:
        return GLFW_KEY_F1;
    case Key::F2:
        return GLFW_KEY_F2;
    case Key::F3:
        return GLFW_KEY_F3;
    case Key::F4:
        return GLFW_KEY_F4;
    case Key::F5:
        return GLFW_KEY_F5;
    case Key::F6:
        return GLFW_KEY_F6;
    case Key::F7:
        return GLFW_KEY_F7;
    case Key::F8:
        return GLFW_KEY_F8;
    case Key::F9:
        return GLFW_KEY_F9;
    case Key::F10:
        return GLFW_KEY_F10;
    case Key::F11:
        return GLFW_KEY_F11;
    case Key::F12:
        return GLFW_KEY_F12;
    case Key::Count:
    default:
        return GLFW_KEY_UNKNOWN;
    }
}

ImGuiKey glfw_key_to_imgui(int key) {
    switch (key) {
    case GLFW_KEY_TAB:
        return ImGuiKey_Tab;
    case GLFW_KEY_LEFT:
        return ImGuiKey_LeftArrow;
    case GLFW_KEY_RIGHT:
        return ImGuiKey_RightArrow;
    case GLFW_KEY_UP:
        return ImGuiKey_UpArrow;
    case GLFW_KEY_DOWN:
        return ImGuiKey_DownArrow;
    case GLFW_KEY_PAGE_UP:
        return ImGuiKey_PageUp;
    case GLFW_KEY_PAGE_DOWN:
        return ImGuiKey_PageDown;
    case GLFW_KEY_HOME:
        return ImGuiKey_Home;
    case GLFW_KEY_END:
        return ImGuiKey_End;
    case GLFW_KEY_INSERT:
        return ImGuiKey_Insert;
    case GLFW_KEY_DELETE:
        return ImGuiKey_Delete;
    case GLFW_KEY_BACKSPACE:
        return ImGuiKey_Backspace;
    case GLFW_KEY_SPACE:
        return ImGuiKey_Space;
    case GLFW_KEY_ENTER:
        return ImGuiKey_Enter;
    case GLFW_KEY_ESCAPE:
        return ImGuiKey_Escape;
    case GLFW_KEY_LEFT_CONTROL:
        return ImGuiKey_LeftCtrl;
    case GLFW_KEY_RIGHT_CONTROL:
        return ImGuiKey_RightCtrl;
    case GLFW_KEY_LEFT_SHIFT:
        return ImGuiKey_LeftShift;
    case GLFW_KEY_RIGHT_SHIFT:
        return ImGuiKey_RightShift;
    case GLFW_KEY_LEFT_ALT:
        return ImGuiKey_LeftAlt;
    case GLFW_KEY_RIGHT_ALT:
        return ImGuiKey_RightAlt;
    case GLFW_KEY_0:
        return ImGuiKey_0;
    case GLFW_KEY_1:
        return ImGuiKey_1;
    case GLFW_KEY_2:
        return ImGuiKey_2;
    case GLFW_KEY_3:
        return ImGuiKey_3;
    case GLFW_KEY_4:
        return ImGuiKey_4;
    case GLFW_KEY_5:
        return ImGuiKey_5;
    case GLFW_KEY_6:
        return ImGuiKey_6;
    case GLFW_KEY_7:
        return ImGuiKey_7;
    case GLFW_KEY_8:
        return ImGuiKey_8;
    case GLFW_KEY_9:
        return ImGuiKey_9;
    case GLFW_KEY_A:
        return ImGuiKey_A;
    case GLFW_KEY_C:
        return ImGuiKey_C;
    case GLFW_KEY_V:
        return ImGuiKey_V;
    case GLFW_KEY_X:
        return ImGuiKey_X;
    case GLFW_KEY_Y:
        return ImGuiKey_Y;
    case GLFW_KEY_Z:
        return ImGuiKey_Z;
    default:
        return ImGuiKey_None;
    }
}

} // namespace

std::vector<std::uint8_t> VideoSession::acquire_buffer(std::size_t bytes) {
    std::lock_guard<std::mutex> lock(mutex);
    while (!free_buffers.empty()) {
        std::vector<std::uint8_t> buf = std::move(free_buffers.front());
        free_buffers.pop_front();
        if (buf.size() == bytes) {
            return buf;
        }
    }
    return std::vector<std::uint8_t>(bytes, std::uint8_t{0});
}

void VideoSession::enqueue(std::vector<std::uint8_t>&& buf) {
    std::unique_lock<std::mutex> lock(mutex);
    cv.wait(lock, [&] { return queue.size() < 16 || stop_requested || pipe_failed.load(); });
    if (!stop_requested && !pipe_failed.load()) {
        queue.push_back(std::move(buf));
        cv.notify_one();
    }
}

void VideoSession::writer_loop() {
    block_sigpipe_on_thread();
    for (;;) {
        std::vector<std::uint8_t> frame;
        {
            std::unique_lock<std::mutex> lock(mutex);
            cv.wait(lock, [&] { return !queue.empty() || stop_requested; });
            if (queue.empty()) {
                if (stop_requested) {
                    break;
                }
                continue;
            }
            frame = std::move(queue.front());
            queue.pop_front();
            cv.notify_all();
        }

        if (ffmpeg_stdin_fd >= 0 && !pipe_failed.load()) {
            if (!write_all_fd(ffmpeg_stdin_fd, frame.data(), frame.size())) {
                pipe_failed.store(true);
                cv.notify_all();
            }
        }

        {
            std::lock_guard<std::mutex> lock(mutex);
            if (!stop_requested && free_buffers.size() < 20) {
                free_buffers.push_back(std::move(frame));
            }
        }
    }
}

void Window::Impl::on_scroll(GLFWwindow* win, double xoff, double yoff) {
    auto* impl = static_cast<Impl*>(glfwGetWindowUserPointer(win));
    if (impl) {
        impl->scroll_accum += static_cast<float>(yoff);
    }
    if (ImGui::GetCurrentContext()) {
        ImGui::GetIO().AddMouseWheelEvent(static_cast<float>(xoff), static_cast<float>(yoff));
    }
}

void Window::Impl::on_mouse_button(GLFWwindow* win, int button, int action, int /*mods*/) {
    (void)win;
    if (ImGui::GetCurrentContext() && button >= 0 && button < 5) {
        ImGui::GetIO().AddMouseButtonEvent(button, action == GLFW_PRESS);
    }
}

void Window::Impl::on_cursor_pos(GLFWwindow* win, double x, double y) {
    (void)win;
    if (ImGui::GetCurrentContext()) {
        ImGui::GetIO().AddMousePosEvent(static_cast<float>(x), static_cast<float>(y));
    }
}

void Window::Impl::on_key(GLFWwindow* win, int key, int /*scancode*/, int action, int mods) {
    (void)win;
    if (!ImGui::GetCurrentContext() || (action != GLFW_PRESS && action != GLFW_RELEASE)) {
        return;
    }
    ImGuiIO& io = ImGui::GetIO();
    io.AddKeyEvent(ImGuiMod_Ctrl, (mods & GLFW_MOD_CONTROL) != 0);
    io.AddKeyEvent(ImGuiMod_Shift, (mods & GLFW_MOD_SHIFT) != 0);
    io.AddKeyEvent(ImGuiMod_Alt, (mods & GLFW_MOD_ALT) != 0);

    const ImGuiKey ikey = glfw_key_to_imgui(key);
    if (ikey != ImGuiKey_None) {
        io.AddKeyEvent(ikey, action == GLFW_PRESS);
    }
}

void Window::Impl::on_char(GLFWwindow* win, unsigned int codepoint) {
    (void)win;
    if (ImGui::GetCurrentContext()) {
        ImGui::GetIO().AddInputCharacter(codepoint);
    }
}

void Window::Impl::release_msaa_targets() {
    msaa_rtv = nullptr;
    msaa_dsv = nullptr;
    msaa_color.Release();
    msaa_depth.Release();
}

void Window::Impl::create_msaa_targets() {
    release_msaa_targets();
    sample_count = pick_msaa_samples(device, color_format(), depth_format(), desc.msaa_samples);
    if (sample_count <= 1u || fb_width <= 0 || fb_height <= 0) {
        sample_count = 1u;
        return;
    }

    Diligent::TextureDesc cd;
    cd.Name = "Viz MSAA Color";
    cd.Type = Diligent::RESOURCE_DIM_TEX_2D;
    cd.Width = static_cast<Diligent::Uint32>(fb_width);
    cd.Height = static_cast<Diligent::Uint32>(fb_height);
    cd.MipLevels = 1;
    cd.SampleCount = sample_count;
    cd.Format = color_format();
    cd.BindFlags = Diligent::BIND_RENDER_TARGET;
    device->CreateTexture(cd, nullptr, &msaa_color);

    Diligent::TextureDesc dd;
    dd.Name = "Viz MSAA Depth";
    dd.Type = Diligent::RESOURCE_DIM_TEX_2D;
    dd.Width = static_cast<Diligent::Uint32>(fb_width);
    dd.Height = static_cast<Diligent::Uint32>(fb_height);
    dd.MipLevels = 1;
    dd.SampleCount = sample_count;
    dd.Format = depth_format();
    dd.BindFlags = Diligent::BIND_DEPTH_STENCIL;
    device->CreateTexture(dd, nullptr, &msaa_depth);

    if (!msaa_color || !msaa_depth) {
        release_msaa_targets();
        sample_count = 1u;
        return;
    }

    msaa_rtv = msaa_color->GetDefaultView(Diligent::TEXTURE_VIEW_RENDER_TARGET);
    msaa_dsv = msaa_depth->GetDefaultView(Diligent::TEXTURE_VIEW_DEPTH_STENCIL);
}

Window::Impl::Impl(const WindowDesc& init_desc) : desc(init_desc) {
    std::setvbuf(stdout, nullptr, _IOLBF, BUFSIZ);
#if defined(VIZ_PLATFORM_LINUX)
    if (desc.gpu == GpuPreference::Discrete && desc.gpu_index < 0 && ::access("/dev/nvidiactl", F_OK) == 0) {
        ::setenv("__NV_PRIME_RENDER_OFFLOAD", "1", 0);
        ::setenv("__GLX_VENDOR_LIBRARY_NAME", "nvidia", 0);
    }
#endif
    const bool headless_vk = desc.headless && desc.backend == Backend::Vulkan;
    if (!headless_vk) {
        ensure_glfw_init(desc.backend, desc.window_platform);

        if (desc.backend == Backend::Vulkan) {
            glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
        } else {
            glfwWindowHint(GLFW_CLIENT_API, GLFW_OPENGL_API);
            glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
            glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
            glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        }
        if (desc.headless) {
            glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        }

        GLFWmonitor* monitor = nullptr;
        int win_w = desc.width;
        int win_h = desc.height;
        if (desc.fullscreen && !desc.headless) {
            monitor = glfwGetPrimaryMonitor();
            if (monitor) {
                if (const GLFWvidmode* mode = glfwGetVideoMode(monitor)) {
                    win_w = mode->width;
                    win_h = mode->height;
                }
            }
        }

        handle = glfwCreateWindow(win_w, win_h, desc.title.c_str(), monitor, nullptr);
        if (!handle) {
            release_glfw();
            throw std::runtime_error("Failed to create GLFW window");
        }

        glfwSetWindowUserPointer(handle, this);
        glfwSetScrollCallback(handle, &Impl::on_scroll);
        glfwSetMouseButtonCallback(handle, &Impl::on_mouse_button);
        glfwSetCursorPosCallback(handle, &Impl::on_cursor_pos);
        glfwSetKeyCallback(handle, &Impl::on_key);
        glfwSetCharCallback(handle, &Impl::on_char);

        if (desc.backend == Backend::OpenGL) {
            glfwMakeContextCurrent(handle);
        }

        glfwGetFramebufferSize(handle, &fb_width, &fb_height);
    } else {
        fb_width = desc.width > 0 ? desc.width : 1;
        fb_height = desc.height > 0 ? desc.height : 1;
    }

    Diligent::LinuxNativeWindow native_win;
    if (handle) {
#ifdef GLFW_PLATFORM_WAYLAND
        if (glfwGetPlatform() == GLFW_PLATFORM_WAYLAND) {
            if (desc.backend == Backend::OpenGL) {
                destroy();
                throw std::runtime_error("Diligent OpenGL backend requires X11/XWayland; use Backend::Vulkan on Wayland");
            }
            native_win.pDisplay = glfwGetWaylandDisplay();
            native_win.pWaylandSurface = glfwGetWaylandWindow(handle);
            std::fprintf(stdout, "Viz: Window platform: Wayland\n");
        } else
#endif
        {
            native_win.WindowId = static_cast<Diligent::Uint32>(glfwGetX11Window(handle));
            native_win.pDisplay = glfwGetX11Display();
            std::fprintf(stdout, "Viz: Window platform: X11\n");
        }
    }

    Diligent::SwapChainDesc sc_desc;
    sc_desc.Width = fb_width > 0 ? static_cast<Diligent::Uint32>(fb_width) : 1u;
    sc_desc.Height = fb_height > 0 ? static_cast<Diligent::Uint32>(fb_height) : 1u;
    if (desc.backend == Backend::Vulkan) {
        sc_desc.Usage = Diligent::SWAP_CHAIN_USAGE_RENDER_TARGET | Diligent::SWAP_CHAIN_USAGE_COPY_SOURCE;
    }

    if (desc.backend == Backend::Vulkan) {
        auto* factory_vk = Diligent::GetEngineFactoryVk();
        if (!factory_vk) {
            destroy();
            throw std::runtime_error("Failed to get Diligent Vulkan engine factory");
        }
        factory_vk->SetMessageCallback(&diligent_log_callback);

        Diligent::EngineVkCreateInfo engine_ci;
        engine_ci.EnableValidation = desc.validation;
        engine_ci.AdapterId = pick_vk_adapter(factory_vk, desc.gpu, desc.gpu_index);
        engine_ci.DynamicHeapSize = 64u * 1024u * 1024u;

        factory_vk->CreateDeviceAndContextsVk(engine_ci, &device, &context);
        if (!device || !context) {
            destroy();
            throw std::runtime_error("Failed to create Diligent Vulkan device/context");
        }

        if (headless_vk) {
            Diligent::TextureDesc color_desc;
            color_desc.Name = "Viz Headless Color";
            color_desc.Type = Diligent::RESOURCE_DIM_TEX_2D;
            color_desc.Width = static_cast<Diligent::Uint32>(fb_width);
            color_desc.Height = static_cast<Diligent::Uint32>(fb_height);
            color_desc.Format = Diligent::TEX_FORMAT_RGBA8_UNORM_SRGB;
            color_desc.BindFlags = Diligent::BIND_RENDER_TARGET | Diligent::BIND_SHADER_RESOURCE;
            device->CreateTexture(color_desc, nullptr, &offscreen_color);

            Diligent::TextureDesc depth_desc;
            depth_desc.Name = "Viz Headless Depth";
            depth_desc.Type = Diligent::RESOURCE_DIM_TEX_2D;
            depth_desc.Width = static_cast<Diligent::Uint32>(fb_width);
            depth_desc.Height = static_cast<Diligent::Uint32>(fb_height);
            depth_desc.Format = Diligent::TEX_FORMAT_D32_FLOAT;
            depth_desc.BindFlags = Diligent::BIND_DEPTH_STENCIL;
            device->CreateTexture(depth_desc, nullptr, &offscreen_depth);

            if (!offscreen_color || !offscreen_depth) {
                destroy();
                throw std::runtime_error("Failed to create Diligent headless render targets");
            }
            offscreen_rtv = offscreen_color->GetDefaultView(Diligent::TEXTURE_VIEW_RENDER_TARGET);
            offscreen_dsv = offscreen_depth->GetDefaultView(Diligent::TEXTURE_VIEW_DEPTH_STENCIL);
            Diligent::FenceDesc hfd;
            hfd.Name = "Viz Headless Fence";
            device->CreateFence(hfd, &headless_fence);
        } else {
            factory_vk->CreateSwapChainVk(device, context, sc_desc, native_win, &swap_chain);
        }
    } else {
        auto* factory_gl = Diligent::GetEngineFactoryOpenGL();
        if (!factory_gl) {
            destroy();
            throw std::runtime_error("Failed to get Diligent OpenGL engine factory");
        }
        factory_gl->SetMessageCallback(&diligent_log_callback);

        Diligent::EngineGLCreateInfo engine_ci;
        engine_ci.Window = native_win;
        engine_ci.Features.SeparablePrograms = Diligent::DEVICE_FEATURE_STATE_OPTIONAL;

        factory_gl->CreateDeviceAndSwapChainGL(engine_ci, &device, &context, sc_desc, &swap_chain);
    }

    if (!swap_chain && !offscreen_rtv) {
        destroy();
        throw std::runtime_error("Failed to create Diligent swap chain");
    }

    create_msaa_targets();

    Diligent::ImGuiDiligentCreateInfo imgui_ci;
    imgui_ci.pDevice = device;
    imgui_ci.BackBufferFmt = color_format();
    imgui_ci.DepthBufferFmt = Diligent::TEX_FORMAT_UNKNOWN;
    imgui = std::make_unique<Diligent::ImGuiImplDiligent>(imgui_ci);

    ImGui::StyleColorsDark();
    base_imgui_style = ImGui::GetStyle();
    int init_win_w = fb_width;
    int init_win_h = fb_height;
    if (handle) {
        glfwGetWindowSize(handle, &init_win_w, &init_win_h);
    }
    const float init_fb_scale = (init_win_w > 0 && fb_width > 0) ? (static_cast<float>(fb_width) / static_cast<float>(init_win_w)) : 1.0f;
    apply_ui_scale(compute_ui_scale(init_win_w, init_win_h, fb_width, fb_height), init_fb_scale);

    photo_thread = std::thread(&Impl::photo_worker_loop, this);
    last_time = handle ? glfwGetTime() : 0.0;
}

Window::Impl::~Impl() {
    destroy();
}

void Window::Impl::destroy() {
    harvest_screenshot_if_ready(true);
    stop_recording();

    screenshot_fence.Release();
    headless_fence.Release();
    screenshot_staging.Release();

    if (context) {
        context->Flush();
    }
    imgui.reset();
    release_msaa_targets();
    offscreen_rtv = nullptr;
    offscreen_dsv = nullptr;
    offscreen_color.Release();
    offscreen_depth.Release();
    swap_chain.Release();
    context.Release();
    device.Release();

    if (handle) {
        glfwDestroyWindow(handle);
        handle = nullptr;
        release_glfw();
    }

    const int remaining = active_saves.load();
    if (remaining > 0) {
        std::fprintf(stdout, "Viz: Finishing %d background save(s) before exit...\n", remaining);
        std::fflush(stdout);
    }

    {
        std::lock_guard<std::mutex> lock(photo_mutex);
        photo_stop = true;
    }
    photo_cv.notify_all();
    if (photo_thread.joinable()) {
        photo_thread.join();
    }

    for (auto& task : finalizer_threads) {
        if (task.thread.joinable()) {
            task.thread.join();
        }
    }
    finalizer_threads.clear();
}

float Window::Impl::compute_ui_scale(int win_w, int win_h, int cur_fb_w, int cur_fb_h) const {
    if (desc.ui_scale > 0.0f) {
        return desc.ui_scale;
    }
    float os_scale = 1.0f;
    if (handle) {
        float sx = 1.0f;
        float sy = 1.0f;
        glfwGetWindowContentScale(handle, &sx, &sy);
        const float s = std::max(sx, sy);
        if (s > 0.0f) {
            os_scale = s;
        }
    }
    const float fb_scale = (win_w > 0 && cur_fb_w > 0) ? (static_cast<float>(cur_fb_w) / static_cast<float>(win_w)) : 1.0f;
    const float effective_os = (fb_scale > 0.0f) ? (os_scale / fb_scale) : os_scale;
    const float ref_h = (win_h > 0) ? static_cast<float>(win_h) : static_cast<float>(cur_fb_h);
    const float res_scale = (ref_h > 720.0f) ? (1.0f + (ref_h / 720.0f - 1.0f) * 0.45f) : 1.0f;
    return std::clamp(std::max(effective_os, res_scale), 1.0f, 2.0f);
}

void Window::Impl::apply_ui_scale(float scale, float fb_scale) {
    if (!ImGui::GetCurrentContext()) {
        return;
    }
    const float clamped = scale > 0.0f ? scale : 1.0f;
    const float safe_fb = fb_scale > 0.0f ? fb_scale : 1.0f;

    ImGui::GetStyle() = base_imgui_style;
    ImGui::GetStyle().ScaleAllSizes(clamped);

    ImGuiIO& io = ImGui::GetIO();
    const float raster_px = std::clamp(std::round(14.5f * clamped * safe_fb), 12.0f, 64.0f);

    if (imgui) {
        imgui->InvalidateDeviceObjects();
    }

    io.Fonts->Clear();
    ImFontConfig cfg;
    cfg.OversampleH = 2;
    cfg.OversampleV = 2;
    cfg.PixelSnapH = true;

    ImFont* font = nullptr;
    if (const char* ttf = find_system_ttf()) {
        font = io.Fonts->AddFontFromFileTTF(ttf, raster_px, &cfg);
    }
    if (!font) {
        cfg.SizePixels = std::clamp(std::round(13.0f * clamped * safe_fb), 13.0f, 52.0f);
        io.Fonts->AddFontDefault(&cfg);
    }
    io.Fonts->Build();
    io.FontGlobalScale = 1.0f / safe_fb;

    if (imgui) {
        imgui->CreateDeviceObjects();
    }

    applied_ui_scale = clamped;
    applied_fb_scale = safe_fb;
}

void Window::Impl::push_status(std::string msg) {
    std::lock_guard<std::mutex> lock(status_mutex);
    status_notice = std::move(msg);
}

std::string Window::Impl::make_default_path(const char* ext) const {
    const std::string stem = get_executable_stem(desc.title);
    const std::time_t now = std::time(nullptr);
    std::tm tm_now{};
    localtime_r(&now, &tm_now);

    char ts[32];
    std::strftime(ts, sizeof(ts), "%Y-%m-%d_%H-%M-%S", &tm_now);

    std::string candidate = stem + "_" + ts + ext;
    int counter = 1;
    while (file_exists(candidate)) {
        candidate = stem + "_" + ts + "_" + std::to_string(counter++) + ext;
    }
    return candidate;
}

void Window::Impl::enqueue_photo_job(PhotoJob&& job) {
    ++active_saves;
    {
        std::lock_guard<std::mutex> lock(photo_mutex);
        photo_queue.push_back(std::move(job));
    }
    photo_cv.notify_one();
}

void Window::Impl::photo_worker_loop() {
    block_sigpipe_on_thread();
    for (;;) {
        PhotoJob job;
        {
            std::unique_lock<std::mutex> lock(photo_mutex);
            photo_cv.wait(lock, [&] { return !photo_queue.empty() || photo_stop; });
            if (photo_queue.empty()) {
                if (photo_stop) {
                    break;
                }
                continue;
            }
            job = std::move(photo_queue.front());
            photo_queue.pop_front();
        }

        const std::size_t count = static_cast<std::size_t>(job.w) * static_cast<std::size_t>(job.h);
        std::vector<std::uint8_t> rgb(count * 3u);
        for (std::size_t i = 0; i < count; ++i) {
            const std::size_t s = i * 4u;
            const std::size_t d = i * 3u;
            if (job.is_bgra) {
                rgb[d + 0] = job.raw[s + 2];
                rgb[d + 1] = job.raw[s + 1];
                rgb[d + 2] = job.raw[s + 0];
            } else {
                rgb[d + 0] = job.raw[s + 0];
                rgb[d + 1] = job.raw[s + 1];
                rgb[d + 2] = job.raw[s + 2];
            }
        }

        const std::string ext = lowercase_ext(job.path);
        bool ok = false;
        if (ext == ".bmp") {
            ok = write_bmp_rgb(job.path, job.w, job.h, rgb);
        } else if (ext == ".ppm") {
            ok = write_ppm_rgb(job.path, job.w, job.h, rgb);
        } else if (ext == ".jpg" || ext == ".jpeg" || ext == ".webp") {
            ok = write_image_via_ffmpeg(job.path, job.w, job.h, rgb);
        } else {
            ok = write_png_rgb(job.path, job.w, job.h, rgb);
        }

        if (ok) {
            std::fprintf(stdout, "Viz: Saved screenshot -> %s (%dx%d)\n", job.path.c_str(), job.w, job.h);
            push_status("Saved " + job.path);
        } else {
            std::fprintf(stderr, "Viz [Error]: Failed to save screenshot -> %s\n", job.path.c_str());
            push_status("Failed " + job.path);
        }
        --active_saves;
    }
}

void Window::Impl::harvest_screenshot_if_ready(bool wait) {
    if (!screenshot_gpu_in_flight || !screenshot_staging || !context) {
        return;
    }
    if (screenshot_fence && screenshot_fence_val > 0) {
        if (wait) {
            screenshot_fence->Wait(screenshot_fence_val);
        } else if (screenshot_fence->GetCompletedValue() < screenshot_fence_val) {
            return;
        }
    }

    Diligent::MappedTextureSubresource mapped;
    context->MapTextureSubresource(screenshot_staging, 0, 0, Diligent::MAP_READ, Diligent::MAP_FLAG_DO_NOT_WAIT, nullptr, mapped);
    if (mapped.pData) {
        const std::size_t row_bytes = static_cast<std::size_t>(screenshot_w) * 4u;
        std::vector<std::uint8_t> raw(row_bytes * static_cast<std::size_t>(screenshot_h));
        const auto* src_bytes = static_cast<const std::uint8_t*>(mapped.pData);
        for (int y = 0; y < screenshot_h; ++y) {
            std::memcpy(raw.data() + static_cast<std::size_t>(y) * row_bytes, src_bytes + static_cast<std::size_t>(y) * static_cast<std::size_t>(mapped.Stride), row_bytes);
        }
        context->UnmapTextureSubresource(screenshot_staging, 0, 0);

        enqueue_photo_job({screenshot_inflight_path, screenshot_w, screenshot_h, screenshot_is_bgra, std::move(raw)});
    } else {
        context->UnmapTextureSubresource(screenshot_staging, 0, 0);
        std::fprintf(stderr, "Viz [Error]: Failed to map staging texture for screenshot.\n");
    }
    screenshot_gpu_in_flight = false;
}

void Window::Impl::dispatch_screenshot() {
    pending_screenshot = false;
    if (screenshot_path.empty() || !has_render_target() || fb_width <= 0 || fb_height <= 0) {
        return;
    }

    harvest_screenshot_if_ready(true);

    const int w = fb_width;
    const int h = fb_height;
    const auto fmt = color_format();
    const bool is_bgra_fmt = (fmt == Diligent::TEX_FORMAT_BGRA8_UNORM || fmt == Diligent::TEX_FORMAT_BGRA8_UNORM_SRGB);

    auto* rtv = resolved_rtv();
    auto* src_tex = rtv ? rtv->GetTexture() : nullptr;

    if (src_tex) {
        if (!screenshot_staging || static_cast<int>(screenshot_staging->GetDesc().Width) != w || static_cast<int>(screenshot_staging->GetDesc().Height) != h) {
            screenshot_staging.Release();
            Diligent::TextureDesc td;
            td.Name = "Viz Screenshot Staging";
            td.Type = Diligent::RESOURCE_DIM_TEX_2D;
            td.Width = static_cast<Diligent::Uint32>(w);
            td.Height = static_cast<Diligent::Uint32>(h);
            td.MipLevels = 1;
            td.ArraySize = 1;
            td.Format = fmt;
            td.Usage = Diligent::USAGE_STAGING;
            td.CPUAccessFlags = Diligent::CPU_ACCESS_READ;
            device->CreateTexture(td, nullptr, &screenshot_staging);
        }
        if (!screenshot_fence) {
            Diligent::FenceDesc fd;
            fd.Name = "Viz Screenshot Fence";
            device->CreateFence(fd, &screenshot_fence);
        }
        if (!screenshot_staging || !screenshot_fence) {
            std::fprintf(stderr, "Viz [Error]: Failed to create screenshot staging resources.\n");
            return;
        }

        Diligent::CopyTextureAttribs ca;
        ca.pSrcTexture = src_tex;
        ca.pDstTexture = screenshot_staging;
        ca.SrcTextureTransitionMode = Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
        ca.DstTextureTransitionMode = Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
        context->CopyTexture(ca);

        ++screenshot_fence_val;
        context->EnqueueSignal(screenshot_fence, screenshot_fence_val);
        screenshot_w = w;
        screenshot_h = h;
        screenshot_is_bgra = is_bgra_fmt;
        screenshot_inflight_path = screenshot_path;
        screenshot_gpu_in_flight = true;
        return;
    }

    auto read_pixels = reinterpret_cast<GlReadPixelsFn>(glfwGetProcAddress("glReadPixels"));
    if (!read_pixels) {
        std::fprintf(stderr, "Viz [Error]: Failed to capture OpenGL framebuffer.\n");
        return;
    }
    context->Flush();

    const std::size_t row_bytes = static_cast<std::size_t>(w) * 4u;
    std::vector<std::uint8_t> bottom_up(row_bytes * static_cast<std::size_t>(h));
    read_pixels(0, 0, w, h, kGlRgba, kGlUnsignedByte, bottom_up.data());

    std::vector<std::uint8_t> raw(bottom_up.size());
    for (int y = 0; y < h; ++y) {
        std::memcpy(raw.data() + static_cast<std::size_t>(y) * row_bytes, bottom_up.data() + static_cast<std::size_t>(h - 1 - y) * row_bytes, row_bytes);
    }
    enqueue_photo_job({screenshot_path, w, h, false, std::move(raw)});
}

void Window::Impl::submit_video_frame() {
    if (!recording || !rec_session) {
        return;
    }
    if (rec_session->pipe_failed.load()) {
        stop_recording();
        return;
    }

    auto* rtv = resolved_rtv();
    auto* src_tex = rtv ? rtv->GetTexture() : nullptr;

    const std::size_t dst_row_bytes = static_cast<std::size_t>(rec_session->w) * 4u;
    const std::size_t dst_total = dst_row_bytes * static_cast<std::size_t>(rec_session->h);

    if (src_tex) {
        const std::size_t slot = static_cast<std::size_t>(rec_session->frame_count % kStagingRing);

        if (rec_slot_in_flight[slot] && rec_staging[slot]) {
            if (rec_fences[slot] && rec_slot_fence_val[slot] > 0) {
                rec_fences[slot]->Wait(rec_slot_fence_val[slot]);
            }
            Diligent::MappedTextureSubresource mapped;
            context->MapTextureSubresource(rec_staging[slot], 0, 0, Diligent::MAP_READ, Diligent::MAP_FLAG_DO_NOT_WAIT, nullptr, mapped);
            if (mapped.pData) {
                const auto& st_desc = rec_staging[slot]->GetDesc();
                const int copy_w = std::min(rec_session->w, static_cast<int>(st_desc.Width));
                const int copy_h = std::min(rec_session->h, static_cast<int>(st_desc.Height));
                const std::size_t copy_row = static_cast<std::size_t>(copy_w) * 4u;

                std::vector<std::uint8_t> buf = rec_session->acquire_buffer(dst_total);
                if (copy_w < rec_session->w || copy_h < rec_session->h) {
                    std::fill(buf.begin(), buf.end(), std::uint8_t{0});
                }
                const auto* src_bytes = static_cast<const std::uint8_t*>(mapped.pData);
                for (int y = 0; y < copy_h; ++y) {
                    std::memcpy(buf.data() + static_cast<std::size_t>(y) * dst_row_bytes, src_bytes + static_cast<std::size_t>(y) * static_cast<std::size_t>(mapped.Stride), copy_row);
                }
                rec_session->enqueue(std::move(buf));
            }
            context->UnmapTextureSubresource(rec_staging[slot], 0, 0);
            rec_slot_in_flight[slot] = false;
        }

        if (!rec_staging[slot] || static_cast<int>(rec_staging[slot]->GetDesc().Width) != fb_width || static_cast<int>(rec_staging[slot]->GetDesc().Height) != fb_height) {
            rec_staging[slot].Release();
            Diligent::TextureDesc td;
            td.Name = "Viz Video Staging";
            td.Type = Diligent::RESOURCE_DIM_TEX_2D;
            td.Width = static_cast<Diligent::Uint32>(fb_width);
            td.Height = static_cast<Diligent::Uint32>(fb_height);
            td.MipLevels = 1;
            td.ArraySize = 1;
            td.Format = color_format();
            td.Usage = Diligent::USAGE_STAGING;
            td.CPUAccessFlags = Diligent::CPU_ACCESS_READ;
            device->CreateTexture(td, nullptr, &rec_staging[slot]);
        }

        if (rec_staging[slot]) {
            if (!rec_fences[slot]) {
                Diligent::FenceDesc fd;
                fd.Name = "Viz Video Fence";
                device->CreateFence(fd, &rec_fences[slot]);
            }

            Diligent::CopyTextureAttribs ca;
            ca.pSrcTexture = src_tex;
            ca.pDstTexture = rec_staging[slot];
            ca.SrcTextureTransitionMode = Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
            ca.DstTextureTransitionMode = Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
            context->CopyTexture(ca);

            if (rec_fences[slot]) {
                const std::uint64_t fence_val = ++rec_fence_counter;
                context->EnqueueSignal(rec_fences[slot], fence_val);
                rec_slot_fence_val[slot] = fence_val;
            }
            rec_slot_in_flight[slot] = true;
        }
        ++rec_session->frame_count;
        return;
    }

    auto read_pixels = reinterpret_cast<GlReadPixelsFn>(glfwGetProcAddress("glReadPixels"));
    if (!read_pixels) {
        return;
    }
    context->Flush();

    const std::size_t src_row_bytes = static_cast<std::size_t>(fb_width) * 4u;
    std::vector<std::uint8_t> bottom_up(src_row_bytes * static_cast<std::size_t>(fb_height));
    read_pixels(0, 0, fb_width, fb_height, kGlRgba, kGlUnsignedByte, bottom_up.data());

    const int copy_w = std::min(rec_session->w, fb_width);
    const int copy_h = std::min(rec_session->h, fb_height);
    const std::size_t copy_row = static_cast<std::size_t>(copy_w) * 4u;

    std::vector<std::uint8_t> buf = rec_session->acquire_buffer(dst_total);
    if (copy_w < rec_session->w || copy_h < rec_session->h) {
        std::fill(buf.begin(), buf.end(), std::uint8_t{0});
    }
    for (int y = 0; y < copy_h; ++y) {
        std::memcpy(buf.data() + static_cast<std::size_t>(y) * dst_row_bytes, bottom_up.data() + static_cast<std::size_t>(fb_height - 1 - y) * src_row_bytes, copy_row);
    }
    rec_session->enqueue(std::move(buf));
    ++rec_session->frame_count;
}

void Window::Impl::drain_video_ring() {
    if (!context || !rec_session) {
        return;
    }
    const std::size_t dst_row_bytes = static_cast<std::size_t>(rec_session->w) * 4u;
    const std::size_t dst_total = dst_row_bytes * static_cast<std::size_t>(rec_session->h);

    for (std::size_t offset = 0; offset < kStagingRing; ++offset) {
        const std::size_t slot = static_cast<std::size_t>((rec_session->frame_count + offset) % kStagingRing);
        if (!rec_slot_in_flight[slot] || !rec_staging[slot]) {
            continue;
        }
        if (rec_fences[slot] && rec_slot_fence_val[slot] > 0) {
            rec_fences[slot]->Wait(rec_slot_fence_val[slot]);
        }
        Diligent::MappedTextureSubresource mapped;
        context->MapTextureSubresource(rec_staging[slot], 0, 0, Diligent::MAP_READ, Diligent::MAP_FLAG_DO_NOT_WAIT, nullptr, mapped);
        if (mapped.pData && !rec_session->pipe_failed.load()) {
            const auto& st_desc = rec_staging[slot]->GetDesc();
            const int copy_w = std::min(rec_session->w, static_cast<int>(st_desc.Width));
            const int copy_h = std::min(rec_session->h, static_cast<int>(st_desc.Height));
            const std::size_t copy_row = static_cast<std::size_t>(copy_w) * 4u;

            std::vector<std::uint8_t> buf = rec_session->acquire_buffer(dst_total);
            if (copy_w < rec_session->w || copy_h < rec_session->h) {
                std::fill(buf.begin(), buf.end(), std::uint8_t{0});
            }
            const auto* src_bytes = static_cast<const std::uint8_t*>(mapped.pData);
            for (int y = 0; y < copy_h; ++y) {
                std::memcpy(buf.data() + static_cast<std::size_t>(y) * dst_row_bytes, src_bytes + static_cast<std::size_t>(y) * static_cast<std::size_t>(mapped.Stride), copy_row);
            }
            rec_session->enqueue(std::move(buf));
        }
        context->UnmapTextureSubresource(rec_staging[slot], 0, 0);
        rec_slot_in_flight[slot] = false;
    }
}

void Window::Impl::prune_finished_finalizers() {
    for (auto it = finalizer_threads.begin(); it != finalizer_threads.end();) {
        if (it->done->load()) {
            if (it->thread.joinable()) {
                it->thread.join();
            }
            it = finalizer_threads.erase(it);
        } else {
            ++it;
        }
    }
}

void Window::Impl::stop_recording() {
    if (!recording || !rec_session) {
        return;
    }
    recording = false;
    drain_video_ring();

    for (auto& tex : rec_staging) {
        tex.Release();
    }
    for (auto& fence : rec_fences) {
        fence.Release();
    }
    rec_slot_fence_val.fill(0);
    rec_fence_counter = 0;
    rec_slot_in_flight.fill(false);

    std::shared_ptr<VideoSession> session = std::move(rec_session);
    prune_finished_finalizers();

    auto done_flag = std::make_shared<std::atomic<bool>>(false);
    ++active_saves;
    std::thread fin([this, session = std::move(session), done_flag]() mutable {
        {
            std::lock_guard<std::mutex> lock(session->mutex);
            session->stop_requested = true;
        }
        session->cv.notify_all();

        if (session->writer_thread.joinable()) {
            session->writer_thread.join();
        }
        if (session->ffmpeg_stdin_fd >= 0) {
            ::close(session->ffmpeg_stdin_fd);
            session->ffmpeg_stdin_fd = -1;
        }
        if (session->ffmpeg_pid > 0) {
            int status = 0;
            ::waitpid(session->ffmpeg_pid, &status, 0);
            session->ffmpeg_pid = -1;
        }

        if (session->pipe_failed.load()) {
            std::fprintf(stderr, "Viz [Error]: Video recording failed while piping to ffmpeg (%s)\n", session->path.c_str());
            push_status("Failed " + session->path);
        } else {
            std::fprintf(stdout, "Viz: Saved video -> %s (%llu frames)\n", session->path.c_str(), static_cast<unsigned long long>(session->frame_count));
            push_status("Saved " + session->path);
        }
        --active_saves;
        done_flag->store(true);
    });

    finalizer_threads.push_back({std::move(fin), std::move(done_flag)});
}

Window::Window(const WindowDesc& desc) : m_impl(std::make_unique<Impl>(desc)) {}

Window::~Window() = default;
Window::Window(Window&&) noexcept = default;
Window& Window::operator=(Window&&) noexcept = default;

int Window::width() const {
    return m_impl->fb_width;
}

int Window::height() const {
    return m_impl->fb_height;
}

float Window::aspect() const {
    return m_impl->fb_height > 0 ? static_cast<float>(m_impl->fb_width) / static_cast<float>(m_impl->fb_height) : 1.0f;
}

float Window::dt() const {
    return m_impl->dt;
}

bool Window::frame_active() const {
    return m_impl->frame_active;
}

Vec2 Window::mouse_pos() const {
    return m_impl->mouse_pos;
}

Vec2 Window::mouse_delta() const {
    return m_impl->mouse_delta;
}

float Window::scroll_delta() const {
    return m_impl->scroll_delta;
}

bool Window::mouse_down(MouseButton button) const {
    const auto idx = static_cast<std::size_t>(button);
    return idx < m_impl->cur_mouse.size() ? m_impl->cur_mouse[idx] : false;
}

int Window::active_saves() const {
    return m_impl->active_saves.load();
}

bool Window::poll_events() {
    m_impl->prune_finished_finalizers();
    m_impl->prev_keys = m_impl->cur_keys;
    m_impl->prev_mouse = m_impl->cur_mouse;
    m_impl->scroll_accum = 0.0f;

    if (!m_impl->handle) {
        m_impl->scroll_delta = 0.0f;
        m_impl->mouse_delta = {0.0f, 0.0f};
        if (m_impl->recording && m_impl->rec_session && m_impl->rec_session->desc.fixed_dt && m_impl->rec_session->desc.fps > 0) {
            m_impl->dt = 1.0f / static_cast<float>(m_impl->rec_session->desc.fps);
        } else {
            m_impl->dt = 1.0f / 60.0f;
        }
        return true;
    }

    glfwPollEvents();
    m_impl->scroll_delta = m_impl->scroll_accum;

    for (std::size_t i = 0; i < m_impl->cur_mouse.size(); ++i) {
        m_impl->cur_mouse[i] = (glfwGetMouseButton(m_impl->handle, static_cast<int>(i)) == GLFW_PRESS);
    }

    for (std::size_t i = 0; i < static_cast<std::size_t>(Key::Count); ++i) {
        const int gk = to_glfw_key(static_cast<Key>(i));
        m_impl->cur_keys[i] = (gk != GLFW_KEY_UNKNOWN) && (glfwGetKey(m_impl->handle, gk) == GLFW_PRESS);
    }

    const double now = glfwGetTime();
    const float raw_dt = static_cast<float>(now - m_impl->last_time);
    m_impl->last_time = now;

    if (m_impl->recording && m_impl->rec_session && m_impl->rec_session->desc.fixed_dt && m_impl->rec_session->desc.fps > 0) {
        m_impl->dt = 1.0f / static_cast<float>(m_impl->rec_session->desc.fps);
    } else {
        m_impl->dt = (raw_dt > 0.0f && raw_dt < 0.25f) ? raw_dt : (1.0f / 60.0f);
    }

    int cur_fb_w = m_impl->fb_width;
    int cur_fb_h = m_impl->fb_height;
    int win_w = cur_fb_w;
    int win_h = cur_fb_h;
    glfwGetFramebufferSize(m_impl->handle, &cur_fb_w, &cur_fb_h);
    glfwGetWindowSize(m_impl->handle, &win_w, &win_h);
    const float fb_sx = (win_w > 0 && cur_fb_w > 0) ? (static_cast<float>(cur_fb_w) / static_cast<float>(win_w)) : 1.0f;
    const float fb_sy = (win_h > 0 && cur_fb_h > 0) ? (static_cast<float>(cur_fb_h) / static_cast<float>(win_h)) : 1.0f;

    double mx = 0.0;
    double my = 0.0;
    glfwGetCursorPos(m_impl->handle, &mx, &my);
    const Vec2 cur{static_cast<float>(mx) * fb_sx, static_cast<float>(my) * fb_sy};

    if (m_impl->first_mouse) {
        m_impl->mouse_delta = {0.0f, 0.0f};
        m_impl->first_mouse = false;
    } else {
        m_impl->mouse_delta = {cur.x - m_impl->mouse_pos.x, cur.y - m_impl->mouse_pos.y};
    }
    m_impl->mouse_pos = cur;

    const bool saving_now = (m_impl->active_saves.load() > 0) || m_impl->screenshot_gpu_in_flight;
    if (saving_now != m_impl->title_showing_saving) {
        m_impl->title_showing_saving = saving_now;
        if (saving_now) {
            glfwSetWindowTitle(m_impl->handle, (m_impl->desc.title + " [Saving...]").c_str());
        } else {
            glfwSetWindowTitle(m_impl->handle, m_impl->desc.title.c_str());
        }
    }

    return glfwWindowShouldClose(m_impl->handle) == 0;
}

void Window::begin_frame(const Color& clear_color) {
    int cur_w = m_impl->fb_width;
    int cur_h = m_impl->fb_height;
    int win_w = m_impl->fb_width;
    int win_h = m_impl->fb_height;
    if (m_impl->handle) {
        glfwGetFramebufferSize(m_impl->handle, &cur_w, &cur_h);
        glfwGetWindowSize(m_impl->handle, &win_w, &win_h);
    }

    if (cur_w <= 0 || cur_h <= 0) {
        m_impl->frame_active = false;
        return;
    }

    if (cur_w != m_impl->fb_width || cur_h != m_impl->fb_height) {
        m_impl->fb_width = cur_w;
        m_impl->fb_height = cur_h;
        if (m_impl->swap_chain) {
            m_impl->swap_chain->Resize(static_cast<Diligent::Uint32>(cur_w), static_cast<Diligent::Uint32>(cur_h));
        }
        m_impl->create_msaa_targets();
    }

    auto* rtv = m_impl->current_rtv();
    auto* dsv = m_impl->current_dsv();

    m_impl->context->SetRenderTargets(1, &rtv, dsv, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

    const float rgba[4] = {clear_color.r, clear_color.g, clear_color.b, clear_color.a};
    m_impl->context->ClearRenderTarget(rtv, rgba, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

    if (dsv) {
        m_impl->context->ClearDepthStencil(dsv, Diligent::CLEAR_DEPTH_FLAG, 1.0f, 0, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    }

    if (ImGui::GetCurrentContext()) {
        const float desired_scale = m_impl->compute_ui_scale(win_w, win_h, cur_w, cur_h);
        const float cur_fb_scale = (win_w > 0 && cur_w > 0) ? (static_cast<float>(cur_w) / static_cast<float>(win_w)) : 1.0f;
        if (std::abs(desired_scale - m_impl->applied_ui_scale) > 0.01f || std::abs(cur_fb_scale - m_impl->applied_fb_scale) > 0.01f) {
            m_impl->apply_ui_scale(desired_scale, cur_fb_scale);
        }
        ImGuiIO& io = ImGui::GetIO();
        io.DeltaTime = m_impl->dt;
        io.DisplaySize = ImVec2(static_cast<float>(win_w), static_cast<float>(win_h));
        if (win_w > 0 && win_h > 0) {
            io.DisplayFramebufferScale = ImVec2(cur_fb_scale, static_cast<float>(cur_h) / static_cast<float>(win_h));
        }
    }

    m_impl->imgui->NewFrame(static_cast<Diligent::Uint32>(cur_w), static_cast<Diligent::Uint32>(cur_h), Diligent::SURFACE_TRANSFORM_IDENTITY);

    m_impl->frame_active = true;
}

void Window::end_frame() {
    if (!m_impl->frame_active) {
        return;
    }

    m_impl->harvest_screenshot_if_ready(false);

    auto* resolved_rtv = m_impl->resolved_rtv();
    if (m_impl->msaa_color && resolved_rtv && resolved_rtv->GetTexture()) {
        Diligent::ResolveTextureSubresourceAttribs ra;
        ra.SrcTextureTransitionMode = Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
        ra.DstTextureTransitionMode = Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
        m_impl->context->ResolveTextureSubresource(m_impl->msaa_color, resolved_rtv->GetTexture(), ra);
    }

    if (resolved_rtv) {
        m_impl->context->SetRenderTargets(1, &resolved_rtv, nullptr, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    }

    const bool ss_before_ui = m_impl->pending_screenshot && !m_impl->screenshot_include_ui;
    const bool vid_before_ui = m_impl->recording && m_impl->rec_session && !m_impl->rec_session->desc.include_ui;

    if (ss_before_ui) {
        m_impl->dispatch_screenshot();
    }
    if (vid_before_ui) {
        m_impl->submit_video_frame();
    }

    m_impl->imgui->Render(m_impl->context);

    if (m_impl->pending_screenshot && m_impl->screenshot_include_ui) {
        m_impl->dispatch_screenshot();
    }
    if (m_impl->recording && m_impl->rec_session && m_impl->rec_session->desc.include_ui) {
        m_impl->submit_video_frame();
    }

    if (m_impl->swap_chain) {
        m_impl->swap_chain->Present(m_impl->desc.vsync ? 1u : 0u);
    } else {
        m_impl->context->Flush();
        m_impl->context->FinishFrame();
        if (m_impl->headless_fence) {
            const std::uint64_t sig = m_impl->frame_index + 1u;
            m_impl->context->EnqueueSignal(m_impl->headless_fence, sig);
            if (sig > 2u) {
                m_impl->headless_fence->Wait(sig - 2u);
            }
        }
    }
    ++m_impl->frame_index;
    m_impl->frame_active = false;
}

std::string Window::save_screenshot(const std::string& path, bool include_ui) {
    m_impl->screenshot_path = path.empty() ? m_impl->make_default_path(".png") : normalize_screenshot_path(path);
    m_impl->screenshot_include_ui = include_ui;
    m_impl->pending_screenshot = true;
    return m_impl->screenshot_path;
}

bool Window::start_recording(const std::string& path, const VideoDesc& desc) {
    if (m_impl->recording) {
        return true;
    }
    if (m_impl->fb_width <= 0 || m_impl->fb_height <= 0 || !m_impl->has_render_target()) {
        return false;
    }

    auto session = std::make_shared<VideoSession>();
    session->desc = desc;
    session->desc.fps = std::max(desc.fps, 1);
    session->path = path.empty() ? m_impl->make_default_path(".mp4") : path;
    session->w = m_impl->fb_width;
    session->h = m_impl->fb_height;

    auto* rtv = m_impl->resolved_rtv();
    const auto color_fmt = m_impl->color_format();
    const bool has_tex = (rtv && rtv->GetTexture() != nullptr);
    session->is_bgra = has_tex && (color_fmt == Diligent::TEX_FORMAT_BGRA8_UNORM || color_fmt == Diligent::TEX_FORMAT_BGRA8_UNORM_SRGB);

    std::vector<std::string> args = {
        "ffmpeg",
        "-y",
        "-hide_banner",
        "-loglevel",
        "error",
        "-f",
        "rawvideo",
        "-pix_fmt",
        session->is_bgra ? "bgra" : "rgba",
        "-s",
        std::to_string(session->w) + "x" + std::to_string(session->h),
        "-r",
        std::to_string(session->desc.fps),
        "-i",
        "-",
    };

    const std::string ext = lowercase_ext(session->path);
    if (ext == ".gif") {
        args.insert(args.end(), {"-vf", "split[s0][s1];[s0]palettegen[p];[s1][p]paletteuse"});
    } else if (ext == ".webm") {
        args.insert(args.end(), {
                                    "-vf",
                                    "pad=ceil(iw/2)*2:ceil(ih/2)*2",
                                    "-c:v",
                                    "libvpx-vp9",
                                    "-pix_fmt",
                                    "yuv420p",
                                    "-crf",
                                    std::to_string(std::clamp(session->desc.crf, 0, 63)),
                                    "-b:v",
                                    "0",
                                });
    } else {
        args.insert(args.end(), {
                                    "-vf",
                                    "pad=ceil(iw/2)*2:ceil(ih/2)*2",
                                    "-c:v",
                                    "libx264",
                                    "-pix_fmt",
                                    "yuv420p",
                                    "-crf",
                                    std::to_string(std::clamp(session->desc.crf, 0, 51)),
                                    "-preset",
                                    "veryfast",
                                });
    }
    args.push_back(ffmpeg_safe_output_path(session->path));

    int fd = -1;
    pid_t pid = -1;
    if (!spawn_ffmpeg_pipe(args, fd, pid)) {
        return false;
    }

    session->ffmpeg_stdin_fd = fd;
    session->ffmpeg_pid = pid;
    session->writer_thread = std::thread(&VideoSession::writer_loop, session.get());

    m_impl->rec_session = std::move(session);
    m_impl->rec_start_time = glfwGetTime();
    m_impl->rec_slot_fence_val.fill(0);
    m_impl->rec_fence_counter = 0;
    m_impl->rec_slot_in_flight.fill(false);
    m_impl->recording = true;

    std::fprintf(stdout, "Viz: Recording started -> %s (%dx%d @ %d fps)\n", m_impl->rec_session->path.c_str(), m_impl->rec_session->w, m_impl->rec_session->h, m_impl->rec_session->desc.fps);
    return true;
}

void Window::stop_recording() {
    m_impl->stop_recording();
}

bool Window::is_recording() const {
    return m_impl->recording;
}

double Window::recording_elapsed() const {
    if (!m_impl->recording || !m_impl->rec_session) {
        return 0.0;
    }
    if (m_impl->rec_session->desc.fixed_dt && m_impl->rec_session->desc.fps > 0) {
        return static_cast<double>(m_impl->rec_session->frame_count) / static_cast<double>(m_impl->rec_session->desc.fps);
    }
    return glfwGetTime() - m_impl->rec_start_time;
}

const std::string& Window::recording_path() const {
    static const std::string kEmpty;
    return m_impl->rec_session ? m_impl->rec_session->path : kEmpty;
}

std::string Window::poll_capture_status() {
    std::string out;
    std::lock_guard<std::mutex> lock(m_impl->status_mutex);
    out = std::move(m_impl->status_notice);
    m_impl->status_notice.clear();
    return out;
}

std::vector<std::uint8_t> Window::readback_framebuffer() {
    Impl& I = *m_impl;

    const int w = I.fb_width;
    const int h = I.fb_height;
    if (w <= 0 || h <= 0 || !I.has_render_target() || !I.context || !I.device) {
        return {};
    }

    Diligent::ITexture* src_tex = nullptr;
    if (I.offscreen_color) {
        src_tex = I.offscreen_color.RawPtr();
    } else if (I.swap_chain) {
        auto* back_rtv = I.swap_chain->GetCurrentBackBufferRTV();
        if (back_rtv) {
            src_tex = back_rtv->GetTexture();
        }
    }
    if (!src_tex) {
        return {};
    }

    const auto src_desc = src_tex->GetDesc();
    const auto fmt = src_desc.Format;

    Diligent::TextureDesc stage_desc;
    stage_desc.Name = "VizReadbackStaging";
    stage_desc.Type = Diligent::RESOURCE_DIM_TEX_2D;
    stage_desc.Width = src_desc.Width;
    stage_desc.Height = src_desc.Height;
    stage_desc.MipLevels = 1;
    stage_desc.Format = fmt;
    stage_desc.Usage = Diligent::USAGE_STAGING;
    stage_desc.CPUAccessFlags = Diligent::CPU_ACCESS_READ;
    stage_desc.BindFlags = Diligent::BIND_NONE;

    Diligent::RefCntAutoPtr<Diligent::ITexture> staging;
    I.device->CreateTexture(stage_desc, nullptr, &staging);
    if (!staging) {
        return {};
    }

    Diligent::CopyTextureAttribs copy;
    copy.pSrcTexture = src_tex;
    copy.pDstTexture = staging.RawPtr();
    I.context->CopyTexture(copy);

    I.context->WaitForIdle();

    Diligent::MappedTextureSubresource mapped;
    I.context->MapTextureSubresource(staging.RawPtr(), 0, 0, Diligent::MAP_READ, Diligent::MAP_FLAG_DO_NOT_WAIT, nullptr, mapped);
    if (!mapped.pData) {
        return {};
    }

    const std::size_t pixel_bytes = 4;
    const std::size_t row_pitch = mapped.Stride > 0 ? static_cast<std::size_t>(mapped.Stride) : static_cast<std::size_t>(w) * pixel_bytes;

    const bool src_is_bgra = fmt == Diligent::TEX_FORMAT_BGRA8_UNORM || fmt == Diligent::TEX_FORMAT_BGRA8_UNORM_SRGB || fmt == Diligent::TEX_FORMAT_BGRA8_TYPELESS;

    std::vector<std::uint8_t> out(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * pixel_bytes);
    const auto* src = static_cast<const std::uint8_t*>(mapped.pData);

    for (int y = 0; y < h; ++y) {
        const std::uint8_t* row = src + static_cast<std::size_t>(y) * row_pitch;
        std::uint8_t* dst = out.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(w) * pixel_bytes;
        if (src_is_bgra) {
            for (int x = 0; x < w; ++x) {
                dst[x * 4 + 0] = row[x * 4 + 2];
                dst[x * 4 + 1] = row[x * 4 + 1];
                dst[x * 4 + 2] = row[x * 4 + 0];
                dst[x * 4 + 3] = row[x * 4 + 3];
            }
        } else {
            std::memcpy(dst, row, static_cast<std::size_t>(w) * pixel_bytes);
        }
    }

    I.context->UnmapTextureSubresource(staging.RawPtr(), 0, 0);
    return out;
}

bool Window::mouse_pressed(MouseButton button) const {
    const auto idx = static_cast<std::size_t>(button);
    if (idx >= m_impl->cur_mouse.size()) {
        return false;
    }
    return m_impl->cur_mouse[idx] && !m_impl->prev_mouse[idx];
}

bool Window::key_down(Key key) const {
    const auto idx = static_cast<std::size_t>(key);
    if (idx >= static_cast<std::size_t>(Key::Count)) {
        return false;
    }
    return m_impl->cur_keys[idx];
}

bool Window::key_pressed(Key key) const {
    const auto idx = static_cast<std::size_t>(key);
    if (idx >= static_cast<std::size_t>(Key::Count)) {
        return false;
    }
    return m_impl->cur_keys[idx] && !m_impl->prev_keys[idx];
}

} // namespace viz
