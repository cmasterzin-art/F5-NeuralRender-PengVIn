// SPDX-License-Identifier: GPL-3.0-only
#include "pch.h"
#include <Config.h>
#include <Logger.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <dlfcn.h>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#include "f5_amd.h"
#include "f5_seam.h"
#include "f5_model.h"
#include "model/nvk_model.hpp"
#include <Util.h>

namespace
{
// PengVIn's dlssnr::Controls and dlssnr::Motion
struct Controls { uint32_t style; float intensity, tone, structure, skin, history; bool mask, skinLinked, seedFixed, preHistory, grade, gradeFast, historyF16; };
struct Motion { VkImage image; VkFormat format; uint32_t width, height; float scale[2]; };
static_assert(sizeof(Controls) == 32 && sizeof(Motion) == 32);
using Lock = void* (*) (const void*); using Unlock = void (*)(void*);
struct Api
{
    void* (*create)(VkInstance, VkPhysicalDevice, VkDevice, VkQueue, uint32_t, const void*, Lock, Unlock, const char*, uint32_t, uint32_t, VkFormat, int, int, char*, size_t) = nullptr;
    int (*record)(void*, VkCommandBuffer, VkImage, VkFormat, uint32_t, uint32_t, bool, const Controls*, const Motion*, char*, size_t) = nullptr;
    void (*destroy)(void*) = nullptr;
};
struct Host { F5AmdHost at {}; std::string library, root; } g_host; // the strings outlive the host's
std::atomic<bool> g_on, g_bare; Api g_api; std::string g_broken; std::mutex g_say, g_making; std::string g_status; std::atomic<unsigned> g_newest; // g_making: one network is built at a time
void Say(std::string s) { std::lock_guard l(g_say); g_status = std::move(s); }
bool Open()
{
    if (g_api.create) return true;
    if (!g_broken.empty()) return false;
    void* so = dlopen(g_host.library.c_str(), RTLD_NOW | RTLD_LOCAL); // kept for the process's life
    if (!so) { const char* e = dlerror(); g_broken = e ? e : "it could not be loaded"; }
    else
    {
        Api a; a.create = (decltype(a.create)) dlsym(so, "pengvin_dlssnr_create_v2"); a.record = (decltype(a.record)) dlsym(so, "pengvin_dlssnr_record_v3"); a.destroy = (decltype(a.destroy)) dlsym(so, "pengvin_dlssnr_destroy_v1");
        if (a.create && a.record && a.destroy) { g_api = a; return true; }
        g_broken = "it is an older build: install Neural rendering again in PengVIn's launcher";
    }
    LOG_ERROR("neural provider: DLSSNR-AMD ({}): {}", g_host.library, g_broken); Say("DLSSNR-AMD: " + g_broken); return false;
}
// F5's own: neural/amd holds frame.spv, a library for each generation, every kernel once (spv/) and `sets`, a line for each: <path in the folder the library
// reads> <kernel>. That folder is made of links, with the user's model files beside them; the driver's compiled pipelines stay in it.
struct Mine { F5NetApi call {}; std::filesystem::path root; std::string broken; bool tried = false; } g_mine; // under g_making
bool Rdna3() { return g_host.library.find("rdna3") != std::string::npos; }
// The four RDNA 3 INT4 levels need the matching tables and quantized weights from this installation.
// Leave the original model, shaders and on-disk settings alone. A partial installation uses the adapter.
bool Levels(int network, int layers)
{
    if (!Rdna3() || !((network == 3 && layers >= 1) || (network == 2 && layers >= 3))) return true;
    if (layers > 3) return false;
    namespace fs = std::filesystem;
    const char* suffix[] = { "", "-balanced", "-performance", "-ultra" };
    const std::string model = network == 2 ? "CC_SMALL_FP8_OPTIMIZED" : "CC_SILVER_AARDWOLD_OPTIMIZED";
    const fs::path source = fs::path(g_host.root) / "dlssnr-amd" / (model + suffix[layers]);
    const fs::path data = g_mine.root / "dlssnr-amd", level = data / source.filename();
    try
    {
        if (!fs::is_directory(level / "shaders" / "temporal") || !fs::is_directory(source / "vit") ||
            !fs::is_regular_file(source / "settings.txt") || !fs::is_regular_file(data / (model + "_INT4.bin"))) return false;
        for (const char* part : { "settings.txt", "vit", "swin", "vit-sink" })
        {
            const auto from = source / part, to = level / part;
            std::error_code ec;
            if (fs::read_symlink(to, ec) == from) continue;
            if (fs::is_symlink(to)) fs::remove(to);
            if (fs::exists(from)) fs::create_symlink(from, to);
        }
        return true;
    }
    catch (const std::exception& e)
    {
        LOG_WARN("neural provider: could not use RDNA 3 INT4 tables, keeping PengVIn's adapter: {}", e.what());
        return false;
    }
}
// The optimized networks' kernels go with the weights of the release they were made for, told by how many a file holds (after its eight letters): 0.1.1's on
// RDNA3, 0.1.2's on RDNA4. The plain ones have NVIDIA's weights, the same in every release.
uint32_t Holds(const std::filesystem::path& at) { std::ifstream file(at, std::ios::binary); char kind[8] {}; uint32_t count = 0; return file.read(kind, 8) && file.read(reinterpret_cast<char*>(&count), 4) ? count : 0; }
const char* Pack(int network) { return network == 2 ? "CC_SMALL_FP8" : "CC_SILVER_AARDWOLD"; }
uint64_t Sum(const std::vector<char>& b) { uint64_t s = 0xcbf29ce484222325, w; for (size_t i = 0; i + 8 <= b.size(); i += 8) { memcpy(&w, &b[i], 8); s = (s ^ w) * 0x100000001b3; s ^= s >> 29; } return s ^ b.size(); }
std::vector<char> All(const std::filesystem::path& at) { std::ifstream f(at, std::ios::binary | std::ios::ate); if (!f) throw std::runtime_error(at.filename().string() + " is not here"); std::vector<char> b(size_t(f.tellg())); f.seekg(0); if (!f.read(b.data(), std::streamsize(b.size()))) throw std::runtime_error(at.filename().string() + " could not be read"); return b; }
// DLSSNR-AMD 0.1.2's own way (delta_weights.py apply): the plain model with the entries that differ XORed. It is made once from the user's file.
void Remake(int network, const std::filesystem::path& delta, const std::filesystem::path& out)
{
    namespace fs = std::filesystem; std::vector<char> pack = All(fs::path(g_host.root) / "dlssnr-amd" / (std::string(Pack(network)) + ".bin")); const std::vector<char> d = All(delta);
    auto get = [](const std::vector<char>& b, size_t at, auto& v) { if (at > b.size() || b.size() - at < sizeof v) throw std::runtime_error("a weights file ends early"); memcpy(&v, &b[at], sizeof v); };
    auto name = [&](const std::vector<char>& b, size_t& at) { uint32_t n; get(b, at, n); at += 4; if (n > b.size() - at) throw std::runtime_error("a weights file ends early"); std::string s(&b[at], n); at += n; return s; };
    if (pack.size() < 16 || memcmp(pack.data(), "NRMODEL1", 8) || d.size() < 12 || memcmp(d.data(), "NRXDIFF1", 8)) throw std::runtime_error("a weights file is of another kind");
    std::map<std::string, std::pair<uint64_t, uint64_t>> index; uint32_t count; get(pack, 8, count); size_t at = 16;
    for (uint32_t i = 0; i < count; ++i) { const auto n = name(pack, at); uint64_t from, size; get(pack, at, from); get(pack, at + 8, size); at += 16; if (from > pack.size() || size > pack.size() - from) throw std::runtime_error("a weights file ends early"); index[n] = { from, size }; }
    get(d, 8, count); at = 12;
    for (uint32_t i = 0; i < count; ++i)
    {
        const auto n = name(d, at); uint64_t size; get(d, at, size); at += 8; const auto to = index.find(n); if (to == index.end() || to->second.second != size || size > d.size() - at) throw std::runtime_error("the installed model is another one");
        for (uint64_t k = 0; k < size; ++k) pack[to->second.first + k] ^= d[at + k]; at += size;
    }
    if (Sum(pack) != (network == 2 ? 0xb1f90ef3be14a9ccull : 0xef1d21d51b84ba07ull)) throw std::runtime_error("the optimized weights did not come out as they should");
    const fs::path part = out.string() + ".part"; { std::ofstream f(part, std::ios::binary); f.write(pack.data(), std::streamsize(pack.size())); f.close(); if (!f) { std::error_code ec; fs::remove(part, ec); throw std::runtime_error("the optimized weights could not be written: is the disk full?"); } }
    fs::rename(part, out);
}
// After Prepare: the weights for an optimized network beside its kernels. False: PengVIn's adapter runs it
bool Fits(int network)
{
    if (network < 2) return true;
    namespace fs = std::filesystem; const std::string file = std::string(Pack(network)) + "_OPTIMIZED.bin"; const fs::path given = fs::path(g_host.root) / "dlssnr-amd" / file, at = g_mine.root / "dlssnr-amd" / file, own = g_mine.root / file; std::error_code ec;
    const uint32_t wanted = Rdna3() ? network == 2 ? 269u : 627u : network == 2 ? 255u : 599u; auto use = [&](const fs::path& to) { if (fs::read_symlink(at, ec) != to) { fs::remove(at, ec); fs::create_symlink(to, at); } return true; };
    try
    {
        if (Holds(given) == wanted) return use(given);
        if (Rdna3()) return false;
        if (Holds(own) != wanted) { LOG_INFO("neural provider: making {} of DLSSNR-AMD 0.1.2 from the installed model", file); Remake(network, F5Host::ModelRoot() / "amd" / (std::string(Pack(network)) + "_OPTIMIZED.delta"), own); }
        return use(own);
    }
    catch (const std::exception& e) { LOG_ERROR("neural provider: {} of DLSSNR-AMD 0.1.2 could not be made: {}", file, e.what()); return false; }
}
// A weights set for Preset B: rede/pesos.sh makes the plain network's model file with the set's changes in it. It runs with the plain kernels, in a folder of its own
// made of links to the others' (so nothing of the installed model is touched), whichever level is installed: an optimized level has other weights, which a set does not fit.
constexpr const char* SetFile = "WEIGHTS_CC_SMALL_FP8.B363EDC9.amd.bin";
int SetKind(const std::filesystem::path& file) // DlssNr::WeightsOutcome's answers
{
    std::error_code ec; const uint64_t bytes = std::filesystem::file_size(file, ec); if (ec) return 2;
    std::ifstream f(file, std::ios::binary); char kind[8] {}; uint32_t count = 0, pad = 0; if (!f.read(kind, 8) || !f.read((char*) &count, 4) || !f.read((char*) &pad, 4)) return 4;
    if (memcmp(kind, "NRMODEL1", 8) || !count || count > 4096) return 4;
    for (uint32_t i = 0; i < count; ++i) { uint32_t n = 0; uint64_t from = 0, size = 0; if (!f.read((char*) &n, 4) || n > 512 || !f.seekg(n, std::ios::cur) || !f.read((char*) &from, 8) || !f.read((char*) &size, 8) || from > bytes || size > bytes - from) return 4; }
    return 1;
}
std::filesystem::path SetRoot(const std::filesystem::path& file)
{
    namespace fs = std::filesystem; const std::string all = file.string(); char tag[24]; snprintf(tag, sizeof tag, "%016llx", (unsigned long long) std::hash<std::string> {}(all));
    const fs::path root = g_mine.root / "sets" / tag, to = root / "dlssnr-amd"; fs::create_directories(to); std::error_code ec;
    auto link = [&](const fs::path& target, const fs::path& at) { if (fs::read_symlink(at, ec) == target) return; fs::remove(at, ec); fs::create_symlink(target, at); };
    link(g_mine.root / "dlssnr-amd" / "shaders", to / "shaders"); link(file, to / "CC_SMALL_FP8.bin"); return root;
}
bool Prepare()
{
    namespace fs = std::filesystem; auto& m = g_mine; if (m.tried) return m.broken.empty(); m.tried = true;
    try
    {
        const fs::path from = F5Host::ModelRoot() / "amd"; const std::string kind = Rdna3() ? "rdna3" : "rdna4"; std::ifstream file(from / "sets"); if (!file) throw std::runtime_error("neural/amd is not here");
        std::stringstream all; all << file.rdbuf(); const std::string text = all.str(); uint64_t sum = 0xcbf29ce484222325; for (unsigned char c : text) sum = (sum ^ c) * 0x100000001b3; char tag[24]; snprintf(tag, sizeof tag, "-%08x", unsigned(sum ^ sum >> 32));
        const fs::path home = Util::DllPath().parent_path() / "amd"; fs::create_directories(home); m.root = home / (kind + tag); std::error_code ec;
        for (auto& old : fs::directory_iterator(home)) if (const auto name = old.path().filename().string(); old.path() != m.root && name.starts_with(kind + "-") && fs::exists(old.path() / ".f5", ec)) fs::remove_all(old.path(), ec); // an earlier version's links and pipelines
        fs::create_directories(m.root / "dlssnr-amd"); std::ofstream(m.root / ".f5") << "made by F5; may be deleted\n";
        auto link = [&](const fs::path& to, const fs::path& at) { if (fs::read_symlink(at, ec) == to) return; fs::remove(at, ec); fs::create_directories(at.parent_path()); fs::create_symlink(to, at); };
        std::string set, path, kernel; for (std::istringstream lines(text); lines >> set >> path >> kernel;) if (set == kind) link(from / "spv" / kernel, m.root / "dlssnr-amd" / path);
        for (auto& e : fs::directory_iterator(fs::path(g_host.root) / "dlssnr-amd")) if (e.path().extension() == ".bin" && !e.path().stem().string().ends_with("_OPTIMIZED")) link(e.path(), m.root / "dlssnr-amd" / e.path().filename());
        void* so = dlopen((from / ("libf5_" + kind + ".so")).c_str(), RTLD_NOW | RTLD_LOCAL); if (!so) { const char* e = dlerror(); throw std::runtime_error(e ? e : "its library does not load"); }
        auto& c = m.call; c.make = (decltype(c.make)) dlsym(so, "f5net_make"); c.shape = (decltype(c.shape)) dlsym(so, "f5net_shape"); c.keeps = (decltype(c.keeps)) dlsym(so, "f5net_keeps"); c.bind = (decltype(c.bind)) dlsym(so, "f5net_bind"); c.record = (decltype(c.record)) dlsym(so, "f5net_record"); c.drop = (decltype(c.drop)) dlsym(so, "f5net_drop");
        if (!c.make || !c.shape || !c.keeps || !c.bind || !c.record || !c.drop) throw std::runtime_error("its library is of another version");
    }
    catch (const std::exception& e) { m.broken = e.what(); LOG_ERROR("neural provider: F5's own AMD network is not available: {}", m.broken); }
    return m.broken.empty();
}
}

struct F5Amd::Net
{
    enum State { Building, Ready, Failed };
    uint32_t w = 0, h = 0; int network = -1, layers = 0; void* runtime = nullptr; std::unique_ptr<Backend> own; bool rests = false, large = false; std::string set; std::atomic<int>* got = nullptr; Net* next = nullptr; std::atomic<int> state { Building }; std::atomic<bool> gone { false }; std::thread worker; bool fresh = true, estimated = false; Controls last {}; unsigned age = 0;
    ~Net() { if (worker.joinable()) worker.join(); delete next; own.reset(); if (runtime) g_api.destroy(runtime); }
};
namespace
{
using Nets = std::vector<std::unique_ptr<F5Amd::Net>>;
std::atomic<int> g_leaving; /* dropped networks whose memory is not back yet */ auto& g_dropped = *new Nets; std::thread& g_sweeper = *new std::thread; std::atomic<bool> g_sweeping; // never destroyed at exit: the device is gone by then
}

bool F5Amd::On() { return g_on; }
bool F5Amd::Bare() { return g_on && g_bare; }
std::string F5Amd::Status() { std::lock_guard l(g_say); return g_status; }

F5Amd::Net* F5Amd::Make(uint32_t w, uint32_t h, bool large, const std::string& set, std::atomic<int>* got)
{
    if (!g_host.at.device) return nullptr;
    auto n = std::make_unique<Net>(); n->w = w; n->h = h; n->large = large; n->set = set; n->got = got; n->rests = Config::Instance()->DlssNrVitEvery.value_or_default() > 1; const int want = large ? 0 : 1, other = 1 - want;
    n->network = g_host.at.network[want]; n->layers = g_host.at.layers[want];
    if (n->network < 0 && g_host.at.network[other] >= 0) { n->network = g_host.at.network[other]; n->layers = g_host.at.layers[other]; LOG_WARN("neural provider: Preset {} is not installed with DLSSNR-AMD; the other one runs", large ? "A" : "B"); }
    if (n->network < 0) { Say("DLSSNR-AMD has no model installed."); LOG_ERROR("neural provider: DLSSNR-AMD has no model"); return nullptr; }
    Say("Building the network for this card. The first time takes a while; the picture stays as it is until then.");
    LOG_INFO("neural provider: DLSSNR-AMD network {} (layers {}) for {}x{} is being built", n->network, n->layers, w, h);
    static std::chrono::steady_clock::time_point asked {}; const auto now = std::chrono::steady_clock::now(); const bool settle = now - asked < std::chrono::seconds(2); asked = now;
    n->worker = std::thread([n = n.get(), host = g_host.at, root = g_host.root, mine = ++g_newest, settle]
    {
        // A slider on its way asks for one network after another, about two seconds of work each: only the one it stops at is built.
        for (int k = 0; settle && k < 8 && !n->gone; ++k) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        for (int k = 0; k < 50 && g_leaving && !n->gone; ++k) std::this_thread::sleep_for(std::chrono::milliseconds(20)); // the old size's memory first: the two together are more than a small card has
        std::lock_guard one(g_making); auto Say = [mine](std::string s) { if (mine == g_newest) ::Say(std::move(s)); };
        if (n->gone) { Say({}); n->state.store(Net::Failed, std::memory_order_release); return; }
        char why[512] = ""; static const bool adapter = getenv("F5_AMD_ADAPTER") != nullptr;
        auto run = [&](int network, int layers, const std::string& models)
        {
            // 0 and 3: SILVER_AARDWOLD and its optimized version, the larger network
            auto b = std::make_unique<Backend>(); b->gpu = host.gpu; b->d = host.device; b->sceneW = n->w; b->sceneH = n->h; b->scale = 1; b->large = network == 0 || network == 3;
            const F5NetMake make { sizeof make, host.family, n->w, n->h, host.instance, host.gpu, host.device, host.queue, host.queueContext, host.lock, host.unlock, models.c_str(), network, layers, n->rests };
            if (const int rc = b->init(F5Host::ModelRoot() / "amd", g_mine.call, make, why, sizeof why); !rc)
            {
                LOG_INFO("neural provider: F5's AMD network is ready, {}x{}, bottom {}", n->w, n->h, b->keeps ? "may rest" : "always runs"); g_bare = false; n->own = std::move(b); return true;
            }
            else LOG_ERROR("neural provider: F5's AMD network could not be built ({}): {}", rc, why);
            return false;
        };
        auto ready = [&] { Say({}); n->state.store(Net::Ready, std::memory_order_release); };
        if (!n->set.empty())
        {
            namespace fs = std::filesystem; const fs::path file = fs::path(n->set) / SetFile; const std::string name = fs::path(n->set).filename().string(); int kind = n->large ? 2 : SetKind(file);
            if (kind == 1)
            {
                bool ran = false; try { ran = !adapter && Prepare() && run(1, 1, SetRoot(file).string()); } catch (const std::exception& e) { LOG_ERROR("neural provider: the folder of the weights set could not be made: {}", e.what()); }
                if (ran) { LOG_INFO("neural provider: Model B weights: served from {}", name); if (n->got) *n->got = 1; ready(); return; }
                kind = 8;
            }
            LOG_WARN("neural provider: weights set {} is not in use ({}); the stock weights run", name, kind); if (n->got) *n->got = kind;
        }
        if (!adapter && Prepare() && Fits(n->network) && Levels(n->network, n->layers))
        {
            if (run(n->network, n->layers, g_mine.root.string())) { ready(); return; }
            LOG_WARN("neural provider: DLSSNR-AMD's adapter runs instead");
        }
        g_bare = true; why[0] = 0; if (!Open()) { n->state.store(Net::Failed, std::memory_order_release); return; }
        n->runtime = g_api.create(host.instance, host.gpu, host.device, host.queue, host.family, host.queueContext, host.lock, host.unlock, root.c_str(), n->w, n->h, VK_FORMAT_R16G16B16A16_SFLOAT, n->network, n->layers, why, sizeof why);
        if (n->runtime) { LOG_INFO("neural provider: DLSSNR-AMD is ready, {}x{}", n->w, n->h); Say({}); }
        else { LOG_ERROR("neural provider: DLSSNR-AMD could not be built for {}x{}: {}", n->w, n->h, why); Say(std::string("DLSSNR-AMD: ") + why); }
        n->state.store(n->runtime ? Net::Ready : Net::Failed, std::memory_order_release);
    });
    return n.release();
}

int F5Amd::Record(Net* n, VkCommandBuffer cmd, Picture in, Picture out, const Vectors& v, bool reset, const Tuning& t, unsigned long long frame, unsigned pass)
{
    const int state = n->state.load(std::memory_order_acquire); if (state == Net::Failed) return -1;
    auto& parts = Backend::parts;
    const bool measure = state == Net::Ready && parts.begin(g_host.at.device, g_host.at.gpu, cmd, frame);
    auto stamp = [&](Parts::Stage step) { if (measure) parts.mark(cmd, step); };
    // One barrier for all that turns at a place: each barrier alone drains the card.
    struct Turn { VkImage image; VkImageLayout from, to; };
    auto turn = [&](std::initializer_list<Turn> all)
    {
        VkImageMemoryBarrier b[3]; uint32_t count = 0;
        for (const auto& t : all) if (t.image && t.from != t.to) b[count++] = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, t.from, t.to, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, t.image, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
        if (count)
        {
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, count, b);
            stamp(Parts::Sync);
        }
    };
    const auto src = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, home = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR; // the adapter takes and leaves its picture as a swapchain's
    const bool inPlace = in.image == out.image; if (inPlace && state != Net::Ready) return 0; // a later pass: the picture is there already
    if (!inPlace)
    {
        turn({ { in.image, in.layout, src }, { out.image, VK_IMAGE_LAYOUT_UNDEFINED, dst } });
        const VkImageSubresourceLayers one { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }; const VkImageCopy whole { one, {}, one, {}, { n->w, n->h, 1 } };
        vkCmdCopyImage(cmd, in.image, src, out.image, dst, 1, &whole);
        stamp(Parts::Copy);
    }
    const Turn back { inPlace ? VK_NULL_HANDLE : in.image, src, in.layout };
    if (state != Net::Ready) { turn({ back, { out.image, dst, out.layout } }); return 0; }
    auto within = [](float x, float hi) { return std::isfinite(x) ? std::clamp(x, 0.f, hi) : 1.f; }; // outside of these the adapter refuses the frame
    Controls c {}; c.style = (uint32_t) std::clamp(t.style, 0, 2); c.intensity = within(t.intensity, 2); c.tone = within(t.tone, 2); c.structure = within(t.structure, 2); c.skinLinked = t.skin < 0; c.skin = c.skinLinked ? 1.f : within(t.skin, 2);
    c.history = 1; c.mask = t.mask; c.preHistory = c.grade = c.gradeFast = c.historyF16 = true;
    const Motion m { v.image, v.format, v.width, v.height, { v.scale[0], v.scale[1] } };
    const bool given = v.image != VK_NULL_HANDLE, again = reset || n->fresh || memcmp(&c, &n->last, sizeof c) || (!given && !n->estimated); // as PengVIn's own caller (Runtime::record)
    turn({ back, { out.image, inPlace ? in.layout : dst, home }, { v.image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL } });
    char why[512] = ""; const int rc = g_api.record(n->runtime, cmd, out.image, VK_FORMAT_R16G16B16A16_SFLOAT, n->w, n->h, again, &c, given ? &m : nullptr, why, sizeof why);
    stamp(Parts::Infer); // the external adapter exposes a single recording, not individual kernels
    turn({ { v.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL }, { out.image, home, out.layout } });
    if (rc < 0) { LOG_ERROR("neural provider: DLSSNR-AMD: {}", why); Say(std::string("DLSSNR-AMD: ") + why); return -1; }
    if (rc && measure) parts.finish(pass, n->w, n->h, n->network == 0 || n->network == 3, n->network, n->layers, "adapter");
    if (rc) { n->fresh = false; n->last = c; n->estimated = !given; }
    return rc ? 1 : 0;
}

Backend* F5Amd::Own(Net*& n, bool rests)
{
    if (n->state.load(std::memory_order_acquire) != Net::Ready || !n->own) return nullptr;
    if (rests && !n->rests && !n->next && !Rdna3()) n->next = Make(n->w, n->h, n->large, n->set, n->got); // the switch was turned on: this one runs until the other is there
    if (auto* next = n->next)
    {
        const int state = next->state.load(std::memory_order_acquire);
        if (state == Net::Ready && next->own) { n->next = nullptr; Drop(n); n = next; }
        else if (state != Net::Building) { n->next = nullptr; n->rests = true; Drop(next); }
    }
    return n->own.get();
}

void F5Amd::Drop(Net* n, bool idle) { if (n) { n->gone = true; if (idle) n->age = 32; ++g_leaving; g_dropped.emplace_back(n); } }
void F5Amd::Tick(bool now)
{
    const bool busy = g_sweeping; if (g_sweeper.joinable() && (now || !busy)) g_sweeper.join(); // read once: a sweep that ends meanwhile is joined next time
    if (now) { g_leaving -= int(g_dropped.size()); g_dropped.clear(); g_host.at.device = VK_NULL_HANDLE; return; }
    if (g_dropped.empty()) return;
    Nets old; for (auto& n : g_dropped) if (++n->age > 32 && !busy && n->state.load(std::memory_order_acquire) != Net::Building) old.push_back(std::move(n));
    std::erase_if(g_dropped, [](auto& n) { return !n; }); if (old.empty()) return;
    g_sweeping = true; // hundreds of megabytes and pipelines go back to the driver: not on the host's recording thread
    try { g_sweeper = std::thread([](Nets nets) { const int n = int(nets.size()); nets.clear(); g_leaving -= n; g_sweeping = false; }, std::move(old)); } catch (const std::exception&) { g_sweeping = false; }
}

extern "C" __attribute__((visibility("default"))) void pengvin_f5_amd_v1(const F5AmdHost* h)
{
    static_assert(sizeof(F5AmdHost) == 96 && offsetof(F5AmdHost, network) == 80);
    if (!h || h->size != sizeof(F5AmdHost)) return;
    g_host.library = h->library ? h->library : ""; g_host.root = h->root ? h->root : ""; g_host.at = *h; g_host.at.library = g_host.at.root = nullptr; g_on = true;
}
