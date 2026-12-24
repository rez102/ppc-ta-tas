// Puyo Puyo Champions (Steam build 15209927) frame-accurate TAS player DLL.
// Movie: %TEMP%\puyo_esports_tas_movie.tas  |  Log: %TEMP%\puyo_esports_tas_player.log
#include <windows.h>
#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "movie.h"

namespace {

using namespace puyotas;

constexpr uintptr_t RVA_ROOT        = 0x570608;
constexpr uintptr_t RVA_MODE        = 0x3D6A7C;
constexpr uintptr_t RVA_VT_MANAGER  = 0x304068;
constexpr uintptr_t RVA_VT_PLAYER   = 0x2AC500;
constexpr uintptr_t RVA_VT_FIELD    = 0x2B1470;
constexpr uintptr_t RVA_VT_OP       = 0x2AD2C0;
constexpr uintptr_t RVA_VT_SCORE    = 0x2AFBD0;
constexpr uintptr_t RVA_VT_NEXT     = 0x2AC300;
constexpr uintptr_t RVA_VT_COLORBUF = 0x2AA128;
constexpr size_t    MGR_SEED_SLOT   = 17;
constexpr uintptr_t RVA_FN_SET_SEED = 0x1FC60;
constexpr size_t    OP_CMD_SLOT     = 24;
constexpr uintptr_t RVA_FN_SAMPLE   = 0x2CD80;
constexpr uint32_t  START_CLOCK     = 11;

uintptr_t g_base = 0;
FILE* g_log = nullptr;
wchar_t g_movie_path[MAX_PATH]{};

constexpr size_t kLines = 1 << 16;
char (*g_lines)[256] = nullptr;
std::atomic<size_t> g_head{0};
std::atomic<uint8_t> g_ready[kLines];

void logf(const char* fmt, ...) {
    if (!g_lines) return;
    size_t i = g_head.fetch_add(1, std::memory_order_relaxed);
    if (i >= kLines) return;
    va_list ap; va_start(ap, fmt);
    vsnprintf(g_lines[i], 256, fmt, ap);
    va_end(ap);
    g_ready[i].store(1, std::memory_order_release);
}

DWORD WINAPI writer_thread(void*) {
    size_t done = 0;
    for (;;) {
        Sleep(100);
        while (done < kLines && g_ready[done].load(std::memory_order_acquire)) {
            if (g_log) fprintf(g_log, "%s\n", g_lines[done]);
            ++done;
        }
        if (g_log) fflush(g_log);
    }
}

template <class T> bool rd(uintptr_t a, T& out) {
    SIZE_T n = 0;
    return a && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(a), &out, sizeof(T), &n) && n == sizeof(T);
}
template <class T = uintptr_t> T get(uintptr_t a) { T v{}; rd(a, v); return v; }
bool obj(uintptr_t addr, uintptr_t vt, uintptr_t& out) {
    uintptr_t p = get<uintptr_t>(addr);
    if (!p || get<uintptr_t>(p) != g_base + vt) return false;
    out = p; return true;
}

struct Session {
    uintptr_t manager{}, player{}, field{}, nxt{}, op{}, score{}, cb{};
    bool operator==(const Session&) const = default;
};

bool locate(Session& s) {
    if (get<uint32_t>(g_base + RVA_MODE) != 2) return false;
    if (!obj(g_base + RVA_ROOT, RVA_VT_MANAGER, s.manager)) return false;
    if (!obj(s.manager + 0x240, RVA_VT_PLAYER, s.player)) return false;
    if (!obj(s.player + 0x80, RVA_VT_FIELD, s.field)) return false;
    if (!obj(s.player + 0x98, RVA_VT_OP, s.op)) return false;
    if (!obj(s.player + 0xC0, RVA_VT_SCORE, s.score)) return false;
    uintptr_t nxt_v = 0;
    if (!obj(s.player + 0x90, RVA_VT_NEXT, nxt_v)) return false;
    s.nxt = nxt_v - 32;
    if (!obj(s.manager + 0x2C8, RVA_VT_COLORBUF, s.cb)) return false;
    return get<uintptr_t>(s.nxt + 0x30) == s.cb && get<uintptr_t>(s.nxt + 0x138) == 0 && get<uint8_t>(s.cb + 32) == 3;
}

uint32_t pclock(const Session& s) { return get<uint32_t>(s.player + 0x68); }
uint32_t fclock(const Session& s) { return get<uint32_t>(s.player + 0x74); }
uint32_t pstate(const Session& s) { return get<uint32_t>(s.player + 0x50); }
uint32_t phase(const Session& s)  { return get<uint32_t>(s.field + 0x2D0); }
uint32_t score(const Session& s)  { return get<uint32_t>(s.score + 0x3C); }

SRWLOCK g_lock = SRWLOCK_INIT;
enum class St { Idle, Playing, Failed, Done };
St g_st = St::Idle;
Movie g_movie{};
Session g_s{};
uint32_t g_lastClock = 0;
bool g_million = false;

bool load_movie(Movie& out) {
    std::ifstream in{std::filesystem::path(g_movie_path)};
    if (!in.good()) { logf("cannot open movie"); return false; }
    try { out = parse_movie(in); return true; }
    catch (const std::exception& e) { logf("movie parse error: %s", e.what()); return false; }
}

using SetSeed_t = void(__fastcall*)(void*, uint32_t);
using SampleCmd_t = uint64_t(__fastcall*)(void*);
SetSeed_t o_set_seed = nullptr;
SampleCmd_t o_sample_cmd = nullptr;

void __fastcall h_set_seed(void* mgr, uint32_t seed) {
    uint32_t use = seed;
    if (get<uint32_t>(g_base + RVA_MODE) == 2) {
        Movie m{};
        if (load_movie(m) && m.seed.has_value()) {
            use = *m.seed;
            logf("seed override: 0x%08X -> 0x%04X", seed, use);
        }
    }
    o_set_seed(mgr, use);
}

uint64_t __fastcall h_sample_cmd(void* op_ptr) {
    uint64_t ret = o_sample_cmd(op_ptr);
    AcquireSRWLockExclusive(&g_lock);
    if (g_st == St::Idle) {
        Session s{};
        if (locate(s) && s.op == reinterpret_cast<uintptr_t>(op_ptr) && pclock(s) <= START_CLOCK) {
            if (load_movie(g_movie)) {
                g_s = s; g_lastClock = pclock(s); g_million = false; g_st = St::Playing;
                logf("armed clock=%u frames=%zu", g_lastClock, g_movie.frames.size());
            } else {
                g_st = St::Failed;
            }
        }
    }
    if (g_st == St::Playing && reinterpret_cast<uintptr_t>(op_ptr) == g_s.op) {
        if (GetAsyncKeyState(VK_F12) & 0x8000) {
            logf("aborted by F12 at clock=%u score=%u", pclock(g_s), score(g_s));
            g_st = St::Failed;
        } else {
            uint32_t clk = pclock(g_s), sc = score(g_s);
            if (!g_million && sc >= 1000000) { logf("1,000,000pt clock=%u score=%u", clk, sc); g_million = true; }
            uint16_t cmd = 0;
            if (clk >= START_CLOCK) {
                size_t idx = clk - START_CLOCK;
                if (idx < g_movie.frames.size()) cmd = g_movie.frames[idx];
                else if (idx == g_movie.frames.size()) logf("movie end clock=%u score=%u", clk, sc);
            }
            auto* b = reinterpret_cast<uint8_t*>(op_ptr);
            *reinterpret_cast<uint16_t*>(b + 0x98) = cmd;
            b[0x9A] = 0; b[0x9B] = 0;
            if (clk % 600 == 0 && clk != g_lastClock) logf("clock=%u score=%u", clk, sc);
            g_lastClock = clk;
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
    return ret;
}

DWORD WINAPI watcher_thread(void*) {
    for (;;) {
        Sleep(10);
        Session s{};
        bool live = locate(s);
        AcquireSRWLockExclusive(&g_lock);
        if (!live) {
            if (g_st != St::Idle) { logf("session closed; idle"); g_st = St::Idle; }
        } else if (g_st == St::Playing && s == g_s) {
            uint32_t clk = pclock(s), sc = score(s), pst = pstate(s), fin = fclock(s);
            if (!g_million && sc >= 1000000) { logf("1,000,000pt clock=%u score=%u", clk, sc); g_million = true; }
            if (phase(s) == 9) { logf("top out clock=%u score=%u", clk, sc); g_st = St::Done; }
            else if ((pst == 3 || pst == 4 || pst == 5) && fin) { logf("clear finish_clock=%u score=%u", fin, sc); g_st = St::Done; }
        }
        ReleaseSRWLockExclusive(&g_lock);
    }
}

bool patch_ptr(void** slot, void* hook) {
    DWORD old = 0;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) return false;
    InterlockedExchangePointer(slot, hook);
    VirtualProtect(slot, sizeof(void*), old, &old);
    return true;
}

DWORD WINAPI init_thread(void*) {
    g_base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    g_lines = reinterpret_cast<char(*)[256]>(VirtualAlloc(nullptr, kLines * 256, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    wchar_t tmp[MAX_PATH]{}; GetTempPathW(MAX_PATH, tmp);
    wcscpy_s(g_movie_path, tmp); wcscat_s(g_movie_path, L"puyo_esports_tas_movie.tas");
    wcscat_s(tmp, L"puyo_esports_tas_player.log");
    g_log = _wfopen(tmp, L"w");
    if (!g_lines || !g_log) return 1;
    CreateThread(nullptr, 0, writer_thread, nullptr, 0, nullptr);
    o_set_seed = reinterpret_cast<SetSeed_t>(g_base + RVA_FN_SET_SEED);
    o_sample_cmd = reinterpret_cast<SampleCmd_t>(g_base + RVA_FN_SAMPLE);
    bool ok1 = patch_ptr(&reinterpret_cast<void**>(g_base + RVA_VT_MANAGER)[MGR_SEED_SLOT], reinterpret_cast<void*>(h_set_seed));
    bool ok2 = patch_ptr(&reinterpret_cast<void**>(g_base + RVA_VT_OP)[OP_CMD_SLOT], reinterpret_cast<void*>(h_sample_cmd));
    logf("loaded pid=%lu hooks=%d,%d", GetCurrentProcessId(), ok1 ? 1 : 0, ok2 ? 1 : 0);
    if (ok1 && ok2) CreateThread(nullptr, 0, watcher_thread, nullptr, 0, nullptr);
    return 0;
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        HMODULE self = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                           reinterpret_cast<LPCWSTR>(&DllMain), &self);
        CreateThread(nullptr, 0, init_thread, nullptr, 0, nullptr);
    }
    return TRUE;
}
