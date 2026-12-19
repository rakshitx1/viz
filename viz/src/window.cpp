#include "window_impl.hpp"

#if defined(VIZ_PLATFORM_LINUX)
#define GLFW_EXPOSE_NATIVE_X11
#include <GLFW/glfw3native.h>
#include <cerrno>
#include <fcntl.h>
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
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <stdexcept>

namespace viz {

    namespace {

        std::atomic<int> g_window_count{0};

        using GlReadPixelsFn = void (*)(int, int, int, int, unsigned int, unsigned int, void *);
        constexpr unsigned int kGlRgba = 0x1908u;
        constexpr unsigned int kGlUnsignedByte = 0x1401u;

        void diligent_log_callback(Diligent::DEBUG_MESSAGE_SEVERITY severity, const Diligent::Char *message, const Diligent::Char * /*function*/, const Diligent::Char * /*file*/, int /*line*/) {
            if (severity < Diligent::DEBUG_MESSAGE_SEVERITY_WARNING) {
                return;
            }
            if (severity == Diligent::DEBUG_MESSAGE_SEVERITY_WARNING && message) {
                if (std::strstr(message, "SetCurrentThreadName is not implemented") != nullptr || std::strstr(message, "is less than the header version") != nullptr) {
                    return;
                }
            }
            const char *level = (severity == Diligent::DEBUG_MESSAGE_SEVERITY_WARNING) ? "Warning" : "Error";
            std::fprintf(stderr, "Viz [%s]: %s\n", level, message ? message : "");
        }

        void ensure_glfw_init() {
            if (g_window_count.fetch_add(1) == 0) {
#ifdef GLFW_PLATFORM_X11
                glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_X11);
#endif
                if (glfwInit() != GLFW_TRUE) {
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

        std::string lowercase_ext(const std::string &path) {
            const std::size_t dot = path.find_last_of('.');
            if (dot == std::string::npos) {
                return {};
            }
            std::string ext = path.substr(dot);
            for (char &ch : ext) {
                ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            }
            return ext;
        }

        std::string sanitize_stem(const std::string &raw) {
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

        std::string get_executable_stem(const std::string &fallback_title) {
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

        bool file_exists(const std::string &path) {
            struct stat st{};
            return ::stat(path.c_str(), &st) == 0;
        }

        std::string ffmpeg_safe_output_path(const std::string &path) {
            if (!path.empty() && path.front() != '/' && path.find(':') != std::string::npos) {
                return "./" + path;
            }
            return path;
        }

        bool write_all_fd(int fd, const std::uint8_t *data, std::size_t bytes) {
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

        bool spawn_ffmpeg_pipe(const std::vector<std::string> &args, int &out_stdin_fd, pid_t &out_pid) {
            std::signal(SIGPIPE, SIG_IGN);

            int stdin_pipe[2] = {-1, -1};
            int err_pipe[2] = {-1, -1};
            if (::pipe(stdin_pipe) != 0) {
                return false;
            }
            if (::pipe(err_pipe) != 0) {
                ::close(stdin_pipe[0]);
                ::close(stdin_pipe[1]);
                return false;
            }
            ::fcntl(err_pipe[1], F_SETFD, FD_CLOEXEC);

            std::vector<char *> argv;
            argv.reserve(args.size() + 1);
            for (const std::string &s : args) {
                argv.push_back(const_cast<char *>(s.c_str()));
            }
            argv.push_back(nullptr);

            const pid_t pid = ::fork();
            if (pid < 0) {
                ::close(stdin_pipe[0]);
                ::close(stdin_pipe[1]);
                ::close(err_pipe[0]);
                ::close(err_pipe[1]);
                return false;
            }

            if (pid == 0) {
                ::dup2(stdin_pipe[0], STDIN_FILENO);
                ::close(stdin_pipe[0]);
                ::close(stdin_pipe[1]);
                ::close(err_pipe[0]);

                const int devnull = ::open("/dev/null", O_WRONLY);
                if (devnull >= 0) {
                    ::dup2(devnull, STDOUT_FILENO);
                    ::close(devnull);
                }

                ::execvp(argv[0], argv.data());
                const int err = errno;
                (void)::write(err_pipe[1], &err, sizeof(err));
                ::close(err_pipe[1]);
                _exit(127);
            }

            ::close(stdin_pipe[0]);
            ::close(err_pipe[1]);

            int child_errno = 0;
            const ssize_t n = ::read(err_pipe[0], &child_errno, sizeof(child_errno));
            ::close(err_pipe[0]);

            if (n > 0) {
                ::close(stdin_pipe[1]);
                int status = 0;
                ::waitpid(pid, &status, 0);
                std::fprintf(stderr, "Viz [Error]: Failed to launch ffmpeg (%s). Make sure ffmpeg is installed and in PATH.\n", std::strerror(child_errno));
                return false;
            }

            out_stdin_fd = stdin_pipe[1];
            out_pid = pid;
            return true;
        }

        // --- Inbuilt lossless RGB image writers (PNG, BMP, PPM) ---

        void push_be32(std::vector<std::uint8_t> &out, std::uint32_t v) {
            out.push_back(static_cast<std::uint8_t>((v >> 24) & 0xFFu));
            out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFFu));
            out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFFu));
            out.push_back(static_cast<std::uint8_t>(v & 0xFFu));
        }

        std::uint32_t crc32_update(std::uint32_t crc, const std::uint8_t *data, std::size_t len) {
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

        void append_png_chunk(std::vector<std::uint8_t> &out, const char type[4], const std::uint8_t *data, std::size_t len) {
            push_be32(out, static_cast<std::uint32_t>(len));
            out.push_back(static_cast<std::uint8_t>(type[0]));
            out.push_back(static_cast<std::uint8_t>(type[1]));
            out.push_back(static_cast<std::uint8_t>(type[2]));
            out.push_back(static_cast<std::uint8_t>(type[3]));
            if (len > 0) {
                out.insert(out.end(), data, data + len);
            }
            std::uint32_t crc = crc32_update(0u, reinterpret_cast<const std::uint8_t *>(type), 4);
            if (len > 0) {
                crc = crc32_update(crc, data, len);
            }
            push_be32(out, crc);
        }

        bool write_png_rgb(const std::string &path, int w, int h, const std::vector<std::uint8_t> &rgb) {
            const std::size_t row_bytes = static_cast<std::size_t>(w) * 3u;
            const std::size_t raw_len = static_cast<std::size_t>(h) * (1u + row_bytes);

            std::vector<std::uint8_t> scanlines;
            scanlines.reserve(raw_len);
            for (int y = 0; y < h; ++y) {
                scanlines.push_back(0);
                const std::size_t row_off = static_cast<std::size_t>(y) * row_bytes;
                scanlines.insert(scanlines.end(), rgb.begin() + static_cast<std::ptrdiff_t>(row_off), rgb.begin() + static_cast<std::ptrdiff_t>(row_off + row_bytes));
            }

            std::uint32_t s1 = 1u;
            std::uint32_t s2 = 0u;
            for (std::uint8_t b : scanlines) {
                s1 = (s1 + b) % 65521u;
                s2 = (s2 + s1) % 65521u;
            }
            const std::uint32_t adler = (s2 << 16) | s1;

            std::vector<std::uint8_t> zlib;
            const std::size_t max_blk = 65535u;
            const std::size_t num_blks = (raw_len + max_blk - 1u) / max_blk;
            zlib.reserve(2u + raw_len + num_blks * 5u + 4u);
            zlib.push_back(0x78u);
            zlib.push_back(0x01u);

            std::size_t offset = 0;
            while (offset < raw_len) {
                const std::size_t chunk = std::min(max_blk, raw_len - offset);
                const bool is_last = (offset + chunk) >= raw_len;
                const std::uint16_t len16 = static_cast<std::uint16_t>(chunk);
                const std::uint16_t nlen16 = static_cast<std::uint16_t>(~len16);
                zlib.push_back(is_last ? 0x01u : 0x00u);
                zlib.push_back(static_cast<std::uint8_t>(len16 & 0xFFu));
                zlib.push_back(static_cast<std::uint8_t>((len16 >> 8) & 0xFFu));
                zlib.push_back(static_cast<std::uint8_t>(nlen16 & 0xFFu));
                zlib.push_back(static_cast<std::uint8_t>((nlen16 >> 8) & 0xFFu));
                zlib.insert(zlib.end(), scanlines.begin() + static_cast<std::ptrdiff_t>(offset), scanlines.begin() + static_cast<std::ptrdiff_t>(offset + chunk));
                offset += chunk;
            }
            push_be32(zlib, adler);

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
            ofs.write(reinterpret_cast<const char *>(png.data()), static_cast<std::streamsize>(png.size()));
            return static_cast<bool>(ofs);
        }

        bool write_bmp_rgb(const std::string &path, int w, int h, const std::vector<std::uint8_t> &rgb) {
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
            ofs.write(reinterpret_cast<const char *>(hdr), 54);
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
                ofs.write(reinterpret_cast<const char *>(row_buf.data()), static_cast<std::streamsize>(row_buf.size()));
            }
            return static_cast<bool>(ofs);
        }

        bool write_ppm_rgb(const std::string &path, int w, int h, const std::vector<std::uint8_t> &rgb) {
            std::ofstream ofs(path, std::ios::binary);
            if (!ofs) {
                return false;
            }
            ofs << "P6\n" << w << " " << h << "\n255\n";
            ofs.write(reinterpret_cast<const char *>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
            return static_cast<bool>(ofs);
        }

        bool write_image_via_ffmpeg(const std::string &path, int w, int h, const std::vector<std::uint8_t> &rgb) {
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

        Diligent::Uint32 pick_vk_adapter(Diligent::IEngineFactoryVk *factory, GpuPreference pref, int gpu_index) {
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

    void VideoSession::enqueue(std::vector<std::uint8_t> &&buf) {
        std::unique_lock<std::mutex> lock(mutex);
        cv.wait(lock, [&] { return queue.size() < 16 || stop_requested || pipe_failed.load(); });
        if (!stop_requested && !pipe_failed.load()) {
            queue.push_back(std::move(buf));
            cv.notify_one();
        }
    }

    void VideoSession::writer_loop() {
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

    void Window::Impl::on_scroll(GLFWwindow *win, double xoff, double yoff) {
        auto *impl = static_cast<Impl *>(glfwGetWindowUserPointer(win));
        if (impl) {
            impl->scroll_accum += static_cast<float>(yoff);
        }
        if (ImGui::GetCurrentContext()) {
            ImGui::GetIO().AddMouseWheelEvent(static_cast<float>(xoff), static_cast<float>(yoff));
        }
    }

    void Window::Impl::on_mouse_button(GLFWwindow *win, int button, int action, int /*mods*/) {
        (void)win;
        if (ImGui::GetCurrentContext() && button >= 0 && button < 5) {
            ImGui::GetIO().AddMouseButtonEvent(button, action == GLFW_PRESS);
        }
    }

    void Window::Impl::on_cursor_pos(GLFWwindow *win, double x, double y) {
        (void)win;
        if (ImGui::GetCurrentContext()) {
            ImGui::GetIO().AddMousePosEvent(static_cast<float>(x), static_cast<float>(y));
        }
    }

    void Window::Impl::on_key(GLFWwindow *win, int key, int /*scancode*/, int action, int mods) {
        (void)win;
        if (!ImGui::GetCurrentContext() || (action != GLFW_PRESS && action != GLFW_RELEASE)) {
            return;
        }
        ImGuiIO &io = ImGui::GetIO();
        io.AddKeyEvent(ImGuiMod_Ctrl, (mods & GLFW_MOD_CONTROL) != 0);
        io.AddKeyEvent(ImGuiMod_Shift, (mods & GLFW_MOD_SHIFT) != 0);
        io.AddKeyEvent(ImGuiMod_Alt, (mods & GLFW_MOD_ALT) != 0);

        const ImGuiKey ikey = glfw_key_to_imgui(key);
        if (ikey != ImGuiKey_None) {
            io.AddKeyEvent(ikey, action == GLFW_PRESS);
        }
    }

    void Window::Impl::on_char(GLFWwindow *win, unsigned int codepoint) {
        (void)win;
        if (ImGui::GetCurrentContext()) {
            ImGui::GetIO().AddInputCharacter(codepoint);
        }
    }

    Window::Impl::Impl(const WindowDesc &init_desc) : desc(init_desc) {
        std::setvbuf(stdout, nullptr, _IOLBF, BUFSIZ);
#if defined(VIZ_PLATFORM_LINUX)
        if ((desc.gpu == GpuPreference::Auto || desc.gpu == GpuPreference::Discrete) && desc.gpu_index < 0 && ::access("/dev/nvidiactl", F_OK) == 0) {
            ::setenv("__NV_PRIME_RENDER_OFFLOAD", "1", 0);
            ::setenv("__GLX_VENDOR_LIBRARY_NAME", "nvidia", 0);
        }
#endif
        ensure_glfw_init();

        if (desc.backend == Backend::Vulkan) {
            glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
        } else {
            glfwWindowHint(GLFW_CLIENT_API, GLFW_OPENGL_API);
            glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
            glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
            glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        }

        GLFWmonitor *monitor = nullptr;
        int win_w = desc.width;
        int win_h = desc.height;
        if (desc.fullscreen) {
            monitor = glfwGetPrimaryMonitor();
            if (monitor) {
                if (const GLFWvidmode *mode = glfwGetVideoMode(monitor)) {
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

        Diligent::LinuxNativeWindow native_win;
        native_win.WindowId = static_cast<Diligent::Uint32>(glfwGetX11Window(handle));
        native_win.pDisplay = glfwGetX11Display();

        Diligent::SwapChainDesc sc_desc;
        sc_desc.Width = fb_width > 0 ? static_cast<Diligent::Uint32>(fb_width) : 1u;
        sc_desc.Height = fb_height > 0 ? static_cast<Diligent::Uint32>(fb_height) : 1u;
        if (desc.backend == Backend::Vulkan) {
            sc_desc.Usage = Diligent::SWAP_CHAIN_USAGE_RENDER_TARGET | Diligent::SWAP_CHAIN_USAGE_COPY_SOURCE;
        }

        if (desc.backend == Backend::Vulkan) {
            auto *factory_vk = Diligent::GetEngineFactoryVk();
            if (!factory_vk) {
                destroy();
                throw std::runtime_error("Failed to get Diligent Vulkan engine factory");
            }
            factory_vk->SetMessageCallback(&diligent_log_callback);

            Diligent::EngineVkCreateInfo engine_ci;
            engine_ci.EnableValidation = desc.validation;
            engine_ci.AdapterId = pick_vk_adapter(factory_vk, desc.gpu, desc.gpu_index);
            engine_ci.DynamicHeapSize = 64u * 1024u * 1024u; // 64 MB (default is 8 MB)

            factory_vk->CreateDeviceAndContextsVk(engine_ci, &device, &context);
            if (!device || !context) {
                destroy();
                throw std::runtime_error("Failed to create Diligent Vulkan device/context");
            }

            factory_vk->CreateSwapChainVk(device, context, sc_desc, native_win, &swap_chain);
        } else {
            auto *factory_gl = Diligent::GetEngineFactoryOpenGL();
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

        if (!swap_chain) {
            destroy();
            throw std::runtime_error("Failed to create Diligent swap chain");
        }

        const auto &final_sc = swap_chain->GetDesc();
        Diligent::ImGuiDiligentCreateInfo imgui_ci;
        imgui_ci.pDevice = device;
        imgui_ci.BackBufferFmt = final_sc.ColorBufferFormat;
        imgui_ci.DepthBufferFmt = final_sc.DepthBufferFormat;
        imgui = std::make_unique<Diligent::ImGuiImplDiligent>(imgui_ci);

        const float scale = desc.ui_scale > 0.0f ? desc.ui_scale : 1.0f;
        ImGui::StyleColorsDark();
        ImGui::GetStyle().ScaleAllSizes(scale);
        ImGui::GetIO().FontGlobalScale = scale;

        photo_thread = std::thread(&Impl::photo_worker_loop, this);
        last_time = glfwGetTime();
    }

    Window::Impl::~Impl() { destroy(); }

    void Window::Impl::destroy() {
        harvest_screenshot_if_ready(true);
        stop_recording();

        // Tear down GPU & GLFW window first so closing never freezes the UI
        // while background threads finish encoding/writing files.
        screenshot_fence.Release();
        screenshot_staging.Release();

        if (context) {
            context->Flush();
        }
        imgui.reset();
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

        for (auto &task : finalizer_threads) {
            if (task.thread.joinable()) {
                task.thread.join();
            }
        }
        finalizer_threads.clear();
    }

    void Window::Impl::push_status(std::string msg) {
        std::lock_guard<std::mutex> lock(status_mutex);
        status_notice = std::move(msg);
    }

    std::string Window::Impl::make_default_path(const char *ext) const {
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

    void Window::Impl::enqueue_photo_job(PhotoJob &&job) {
        ++active_saves;
        {
            std::lock_guard<std::mutex> lock(photo_mutex);
            photo_queue.push_back(std::move(job));
        }
        photo_cv.notify_one();
    }

    void Window::Impl::photo_worker_loop() {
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
            const auto *src_bytes = static_cast<const std::uint8_t *>(mapped.pData);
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
        if (screenshot_path.empty() || !swap_chain || fb_width <= 0 || fb_height <= 0) {
            return;
        }

        // Harvest any previous in-flight screenshot before reusing screenshot_staging
        harvest_screenshot_if_ready(true);

        const int w = fb_width;
        const int h = fb_height;
        const auto &sc_desc = swap_chain->GetDesc();
        const bool is_bgra_fmt = (sc_desc.ColorBufferFormat == Diligent::TEX_FORMAT_BGRA8_UNORM || sc_desc.ColorBufferFormat == Diligent::TEX_FORMAT_BGRA8_UNORM_SRGB);

        auto *rtv = swap_chain->GetCurrentBackBufferRTV();
        auto *src_tex = rtv ? rtv->GetTexture() : nullptr;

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
                td.Format = sc_desc.ColorBufferFormat;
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

        // OpenGL default framebuffer fallback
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

        auto *rtv = swap_chain->GetCurrentBackBufferRTV();
        auto *src_tex = rtv ? rtv->GetTexture() : nullptr;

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
                    const auto &st_desc = rec_staging[slot]->GetDesc();
                    const int copy_w = std::min(rec_session->w, static_cast<int>(st_desc.Width));
                    const int copy_h = std::min(rec_session->h, static_cast<int>(st_desc.Height));
                    const std::size_t copy_row = static_cast<std::size_t>(copy_w) * 4u;

                    std::vector<std::uint8_t> buf = rec_session->acquire_buffer(dst_total);
                    if (copy_w < rec_session->w || copy_h < rec_session->h) {
                        std::fill(buf.begin(), buf.end(), std::uint8_t{0});
                    }
                    const auto *src_bytes = static_cast<const std::uint8_t *>(mapped.pData);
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
                td.Format = swap_chain->GetDesc().ColorBufferFormat;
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

        // OpenGL fallback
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
                const auto &st_desc = rec_staging[slot]->GetDesc();
                const int copy_w = std::min(rec_session->w, static_cast<int>(st_desc.Width));
                const int copy_h = std::min(rec_session->h, static_cast<int>(st_desc.Height));
                const std::size_t copy_row = static_cast<std::size_t>(copy_w) * 4u;

                std::vector<std::uint8_t> buf = rec_session->acquire_buffer(dst_total);
                if (copy_w < rec_session->w || copy_h < rec_session->h) {
                    std::fill(buf.begin(), buf.end(), std::uint8_t{0});
                }
                const auto *src_bytes = static_cast<const std::uint8_t *>(mapped.pData);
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

        for (auto &tex : rec_staging) {
            tex.Release();
        }
        for (auto &fence : rec_fences) {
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

    Window::Window(const WindowDesc &desc) : m_impl(std::make_unique<Impl>(desc)) {}

    Window::~Window() = default;
    Window::Window(Window &&) noexcept = default;
    Window &Window::operator=(Window &&) noexcept = default;

    bool Window::poll_events() {
        m_impl->prev_keys = m_impl->cur_keys;
        m_impl->prev_mouse = m_impl->cur_mouse;
        m_impl->scroll_accum = 0.0f;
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

        double mx = 0.0;
        double my = 0.0;
        glfwGetCursorPos(m_impl->handle, &mx, &my);
        const Vec2 cur{static_cast<float>(mx), static_cast<float>(my)};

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

    void Window::begin_frame(const Color &clear_color) {
        int cur_w = 0;
        int cur_h = 0;
        glfwGetFramebufferSize(m_impl->handle, &cur_w, &cur_h);

        if (cur_w <= 0 || cur_h <= 0) {
            m_impl->frame_active = false;
            return;
        }

        if (cur_w != m_impl->fb_width || cur_h != m_impl->fb_height) {
            m_impl->fb_width = cur_w;
            m_impl->fb_height = cur_h;
            m_impl->swap_chain->Resize(static_cast<Diligent::Uint32>(cur_w), static_cast<Diligent::Uint32>(cur_h));
        }

        auto *rtv = m_impl->swap_chain->GetCurrentBackBufferRTV();
        auto *dsv = m_impl->swap_chain->GetDepthBufferDSV();

        m_impl->context->SetRenderTargets(1, &rtv, dsv, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

        const float rgba[4] = {clear_color.r, clear_color.g, clear_color.b, clear_color.a};
        m_impl->context->ClearRenderTarget(rtv, rgba, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

        if (dsv) {
            m_impl->context->ClearDepthStencil(dsv, Diligent::CLEAR_DEPTH_FLAG, 1.0f, 0, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        }

        int win_w = 0;
        int win_h = 0;
        glfwGetWindowSize(m_impl->handle, &win_w, &win_h);

        if (ImGui::GetCurrentContext()) {
            ImGuiIO &io = ImGui::GetIO();
            io.DeltaTime = m_impl->dt;
            io.DisplaySize = ImVec2(static_cast<float>(win_w), static_cast<float>(win_h));
            if (win_w > 0 && win_h > 0) {
                io.DisplayFramebufferScale = ImVec2(static_cast<float>(cur_w) / static_cast<float>(win_w), static_cast<float>(cur_h) / static_cast<float>(win_h));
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

        m_impl->swap_chain->Present(m_impl->desc.vsync ? 1u : 0u);
        m_impl->frame_active = false;
    }

    std::string Window::save_screenshot(const std::string &path, bool include_ui) {
        m_impl->screenshot_path = path.empty() ? m_impl->make_default_path(".png") : path;
        m_impl->screenshot_include_ui = include_ui;
        m_impl->pending_screenshot = true;
        return m_impl->screenshot_path;
    }

    bool Window::start_recording(const std::string &path, const VideoDesc &desc) {
        if (m_impl->recording) {
            return true;
        }
        if (m_impl->fb_width <= 0 || m_impl->fb_height <= 0 || !m_impl->swap_chain) {
            return false;
        }

        auto session = std::make_shared<VideoSession>();
        session->desc = desc;
        session->desc.fps = std::max(desc.fps, 1);
        session->path = path.empty() ? m_impl->make_default_path(".mp4") : path;
        session->w = m_impl->fb_width;
        session->h = m_impl->fb_height;

        const auto &sc_desc = m_impl->swap_chain->GetDesc();
        auto *rtv = m_impl->swap_chain->GetCurrentBackBufferRTV();
        const bool has_tex = (rtv && rtv->GetTexture() != nullptr);
        session->is_bgra = has_tex && (sc_desc.ColorBufferFormat == Diligent::TEX_FORMAT_BGRA8_UNORM || sc_desc.ColorBufferFormat == Diligent::TEX_FORMAT_BGRA8_UNORM_SRGB);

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

    void Window::stop_recording() { m_impl->stop_recording(); }

    bool Window::is_recording() const { return m_impl->recording; }

    double Window::recording_elapsed() const {
        if (!m_impl->recording || !m_impl->rec_session) {
            return 0.0;
        }
        if (m_impl->rec_session->desc.fixed_dt && m_impl->rec_session->desc.fps > 0) {
            return static_cast<double>(m_impl->rec_session->frame_count) / static_cast<double>(m_impl->rec_session->desc.fps);
        }
        return glfwGetTime() - m_impl->rec_start_time;
    }

    const std::string &Window::recording_path() const {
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

    int Window::active_saves() const { return m_impl->active_saves.load() + (m_impl->screenshot_gpu_in_flight ? 1 : 0); }

    int Window::width() const { return m_impl->fb_width; }
    int Window::height() const { return m_impl->fb_height; }

    float Window::aspect() const {
        if (m_impl->fb_height <= 0) {
            return 1.0f;
        }
        return static_cast<float>(m_impl->fb_width) / static_cast<float>(m_impl->fb_height);
    }

    float Window::dt() const { return m_impl->dt; }
    bool Window::frame_active() const { return m_impl->frame_active; }

    Vec2 Window::mouse_pos() const { return m_impl->mouse_pos; }
    Vec2 Window::mouse_delta() const { return m_impl->mouse_delta; }
    float Window::scroll_delta() const { return m_impl->scroll_delta; }

    bool Window::mouse_down(MouseButton button) const {
        const auto idx = static_cast<std::size_t>(button);
        if (idx >= m_impl->cur_mouse.size()) {
            return false;
        }
        return m_impl->cur_mouse[idx];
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
