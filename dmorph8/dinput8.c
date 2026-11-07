/* ============================================================================
 * dinput8.c — минимальный race-morph для WoW 3.3.5a (build 12340, x86).
 *
 * ПРОКСИ dinput8.dll: игра грузит его сама (статический импорт
 * DirectInput8Create), поэтому DllMain выполняется при старте процесса.
 * Все экспорты dinput8 пробрасываются в системную dinput8.dll.
 *
 * ТРИГГЕР: игра НЕ вызывает DirectInput8Create (проверено логом), поэтому
 * хуки DirectInput не годятся. Вместо них патчится IAT wow.exe:
 *   USER32.dll!PeekMessageA — насос сообщений, ГЛАВНЫЙ поток, каждый кадр
 *   WINMM.dll!timeGetTime   — страховочный триггер
 * Поток проверяется по владельцу окна игры (вызов UpdateDisplayInfo из
 * чужого потока крашит игру).
 *
 * Управление и сохранение выбора: аддон RaceMorph через Lua-мост.
 * Подмена касается только внешности локального игрока.
 *
 * Лог: dmorph8.log рядом с DLL.
 * ========================================================================== */

/* ------------------- минимальные типы (без SDK/CRT) ------------------- */
typedef unsigned char       u8;
typedef unsigned short      u16;
typedef unsigned int        u32;
typedef int                 i32;
typedef void*               HANDLE;
typedef void*               HMODULE;
typedef void*               FARPROC;
typedef void*               PVOID;
typedef unsigned long       DWORD;
typedef long                LONG;
typedef int                 BOOL;
typedef unsigned int        UINT;
typedef short               SHORT;

#define WINAPI __stdcall
#define TRUE  1
#define FALSE 0
#define NULL  ((void*)0)

/* ------------------- импорты (kernel32 / user32) ------------------- */
__declspec(dllimport) HMODULE WINAPI LoadLibraryA(const char* lpFileName);
__declspec(dllimport) HMODULE WINAPI GetModuleHandleA(const char* lpModuleName);
__declspec(dllimport) FARPROC WINAPI GetProcAddress(HMODULE hModule, const char* lpProcName);
__declspec(dllimport) DWORD   WINAPI GetModuleFileNameA(HMODULE hModule, char* lpFilename, DWORD nSize);
__declspec(dllimport) HANDLE  WINAPI CreateFileA(const char* lpFileName, DWORD dwDesiredAccess, DWORD dwShareMode, void* lpSecurity, DWORD dwCreation, DWORD dwFlags, HANDLE hTemplate);
__declspec(dllimport) int     WINAPI WriteFile(HANDLE hFile, const void* lpBuffer, DWORD nBytes, DWORD* nWritten, void* lpOverlapped);
__declspec(dllimport) int     WINAPI CloseHandle(HANDLE hObject);
__declspec(dllimport) UINT    WINAPI GetSystemDirectoryA(char* lpBuffer, UINT uSize);
__declspec(dllimport) int     WINAPI VirtualProtect(void* lpAddress, u32 dwSize, u32 flNewProtect, u32* lpflOldProtect);
__declspec(dllimport) DWORD   WINAPI GetTickCount(void);
__declspec(dllimport) DWORD   WINAPI GetCurrentThreadId(void);
__declspec(dllimport) DWORD   WINAPI GetCurrentProcessId(void);
__declspec(dllimport) int     WINAPI IsBadReadPtr(const void* lp, u32 ucb);
__declspec(dllimport) HANDLE  WINAPI CreateThread(void* lpAttr, u32 cbStack, DWORD (WINAPI* fn)(void*), void* param, DWORD flags, DWORD* tid);
__declspec(dllimport) void    WINAPI Sleep(DWORD ms);
__declspec(dllimport) int     WINAPI FlushInstructionCache(HANDLE process, const void* address, u32 size);
__declspec(dllimport) void*   WINAPI VirtualAlloc(void* address, u32 size, u32 type, u32 protect);
__declspec(dllimport) void*   WINAPI FindWindowA(const char* cls, const char* win);
__declspec(dllimport) void*   WINAPI GetForegroundWindow(void);
__declspec(dllimport) DWORD   WINAPI GetWindowThreadProcessId(void* hwnd, DWORD* pid);

#define PAGE_EXECUTE_READWRITE 0x40

/* ------------------- реальный системный dinput8 ------------------- */
static HMODULE g_realDinput = NULL;
static FARPROC r_DirectInput8Create = NULL;
static FARPROC r_DllGetClassObject  = NULL;
static FARPROC r_DllCanUnloadNow    = NULL;
static FARPROC r_DllRegisterServer  = NULL;
static FARPROC r_DllUnregisterServer= NULL;
static FARPROC r_GetdfDIJoystick    = NULL;

static void resolve_real_dinput(void)
{
    char path[300];
    UINT n;

    if (g_realDinput) return;
    g_realDinput = LoadLibraryA("C:\\Windows\\SysWOW64\\dinput8.dll");
    if (!g_realDinput) g_realDinput = LoadLibraryA("C:\\Windows\\System32\\dinput8.dll");
    if (!g_realDinput) {
        n = GetSystemDirectoryA(path, 280);
        if (n > 0 && n < 280) {
            path[n] = '\\'; path[n+1] = 'd'; path[n+2] = 'i'; path[n+3] = 'i';
            path[n+4] = 'n'; path[n+5] = 'p'; path[n+6] = 'u'; path[n+7] = 't';
            path[n+8] = '8'; path[n+9] = '.'; path[n+10] = 'd'; path[n+11] = 'l';
            path[n+12] = 'l'; path[n+13] = 0;
            g_realDinput = LoadLibraryA(path);
        }
    }
    if (g_realDinput) {
        r_DirectInput8Create  = GetProcAddress(g_realDinput, "DirectInput8Create");
        r_DllGetClassObject   = GetProcAddress(g_realDinput, "DllGetClassObject");
        r_DllCanUnloadNow     = GetProcAddress(g_realDinput, "DllCanUnloadNow");
        r_DllRegisterServer   = GetProcAddress(g_realDinput, "DllRegisterServer");
        r_DllUnregisterServer = GetProcAddress(g_realDinput, "DllUnregisterServer");
        r_GetdfDIJoystick     = GetProcAddress(g_realDinput, "GetdfDIJoystick");
    }
}

/* Player displays, not NPC variants with CreatureDisplayInfoExtra outfits.
 * Verified in local CreatureDisplayInfo.dbc: field 3 (Extra) is zero. */
static const u32 g_raceDisplayID[12][2] = {
    { 0,      0      }, /* 0  — нет */
    { 49,     50     }, /* 1  — Человек */
    { 51,     52     }, /* 2  — Орк */
    { 53,     54     }, /* 3  — Дворф */
    { 55,     56     }, /* 4  — Ночной эльф */
    { 57,     58     }, /* 5  — Нежить */
    { 59,     60     }, /* 6  — Таурен */
    { 1563,   1564   }, /* 7  — Гном */
    { 1478,   1479   }, /* 8  — Тролль */
    { 0,      0      }, /* 9  — (гоблин — нет в 3.3.5a) */
    { 15476,  15475  }, /* 10 — Эльф крови */
    { 16125,  16126  }, /* 11 — Дреней */
};

/* ------------------- выбор из аддона ------------------- */
static u32 g_race   = 0;
static u32 g_gender = 0;

static char g_logPath[300];

/* ------------------- строковые функции (без CRT) ------------------- */
static int my_strlen(const char* s) { int n = 0; while (s[n]) n++; return n; }

static int strieq(const char* a, const char* b)
{
    while (*a && *b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca += 32;
        if (cb >= 'A' && cb <= 'Z') cb += 32;
        if (ca != cb) return 0;
        a++; b++;
    }
    return (*a == 0 && *b == 0);
}

static void u32hex(u32 v, char* out)
{
    static const char hex[] = "0123456789abcdef";
    int i;
    for (i = 7; i >= 0; i--) { out[i] = hex[v & 0xF]; v >>= 4; }
    out[8] = 0;
}

/* ------------------- лог ------------------- */
static void log_append(const char* s)
{
    HANDLE h;
    DWORD w = 0;
    h = CreateFileA(g_logPath, 0x0004, 3, NULL, 4, 0x80, NULL);
    if (h == (HANDLE)-1) return;
    WriteFile(h, s, (DWORD)my_strlen(s), &w, NULL);
    WriteFile(h, "\r\n", 2, &w, NULL);
    CloseHandle(h);
}

static void log_msg(const char* msg)
{
    char line[160];
    int i = 0;
    const char* pre = "dmorph8: ";
    while (*pre) line[i++] = *pre++;
    while (*msg) line[i++] = *msg++;
    line[i] = 0;
    log_append(line);
}

static void log_hex(const char* msg, u32 val)
{
    char line[160];
    char hx[9];
    int i = 0, j;
    const char* pre = "dmorph8: ";
    while (*pre) line[i++] = *pre++;
    while (*msg) line[i++] = *msg++;
    line[i++] = '='; line[i++] = '0'; line[i++] = 'x';
    u32hex(val, hx);
    j = 0; while (hx[j]) line[i++] = hx[j++];
    line[i] = 0;
    log_append(line);
}

/* ------------------- смена расы (ТОЛЬКО главный поток) ------------------- */
typedef void (__attribute__((thiscall)) *UpdateDisplayInfoFn)(void* unit, int arg);
#ifndef ADDR_UPDATE_DISPLAY_INFO
#define ADDR_UPDATE_DISPLAY_INFO ((UpdateDisplayInfoFn)0x0073E410)
#endif
#ifndef BUILD_CHARACTER_ADDR
#define BUILD_CHARACTER_ADDR 0x0071D010
#endif
#ifndef EQUIPMENT_GATE_ADDR
#define EQUIPMENT_GATE_ADDR 0x007202C0
#endif

static int is_ok_ptr(u32 p) { return (p >= 0x00010000u && p < 0xFFFF0000u); }

static int readable(u32 p, u32 size)
{
    return is_ok_ptr(p) && size > 0 && size <= 0xFFFF0000u - p &&
           !IsBadReadPtr((void*)p, size);
}

/* This is the TLS context used by the client's own 0x4D3790 GetActiveGuid.
 * Do not use C79CE0+2ED0 here: a still-readable old context is not proof that
 * it belongs to the newly logged-in character. No cached world pointers. */
#ifndef CURRENT_MANAGER_FN
static u32 current_manager(void)
{
    u32 tlsArray, index, block, manager;
    __asm__ __volatile__("movl %%fs:0x2c, %0" : "=r"(tlsArray));
    if (!readable(0x00D439BC, 4)) return 0;
    index = *(u32*)0x00D439BC;
    if (index >= 4096 || !readable(tlsArray, (index + 1) * 4)) return 0;
    block = *(u32*)(tlsArray + index * 4);
    if (!readable(block, 12)) return 0;
    manager = *(u32*)(block + 8);
    return readable(manager, 0xC8) ? manager : 0;
}
#define CURRENT_MANAGER_FN current_manager
#endif

typedef u32 (__cdecl *ActivePlayerFn)(void);
#ifndef ACTIVE_PLAYER_FN
#define ACTIVE_PLAYER_FN ((ActivePlayerFn)0x004038F0)
#endif
static u32 g_lookupStage = 0xFFFFFFFFu;

static u32 lookup_result(u32 stage, u32 player)
{
    if (stage != g_lookupStage) log_hex("player lookup: status", stage);
    g_lookupStage = stage;
    return player;
}

static u32 validated_player(u32 manager, u32 player)
{
    if (!readable(manager, 0xC8)) return lookup_result(1, 0);
    if (!(*(u32*)(manager + 0xC0) | *(u32*)(manager + 0xC4))) return lookup_result(2, 0);
    if ((player & 3) || !readable(player, 0x40)) return lookup_result(4, 0);
    if (*(u32*)(player + 0x30) != *(u32*)(manager + 0xC0) ||
        *(u32*)(player + 0x34) != *(u32*)(manager + 0xC4)) return lookup_result(5, 0);
    if (*(u32*)(player + 0x14) != 4) return lookup_result(6, 0);
    return lookup_result(0, player);
}

static u32 local_player(void)
{
    u32 manager = CURRENT_MANAGER_FN();
    if (!readable(manager, 0xC8)) return lookup_result(1, 0);
    if (!(*(u32*)(manager + 0xC0) | *(u32*)(manager + 0xC4))) return lookup_result(2, 0);
#ifndef DMORPH8_TEST
    /* Actual engine lookup: active TLS GUID -> object lookup with player mask.
     * First CALL targets 0x4D3790; unlike a list walk, it uses the live context. */
    if (*(u32*)0x004038F0 != 0x0CFE9BE8u ||
        *(u16*)0x004038F4 != 0x6800u) return lookup_result(3, 0);
#endif
    return validated_player(manager, ACTIVE_PLAYER_FN());
}

static u32 g_ownerLo, g_ownerHi;
static u32 g_selectedDisplay, g_ownedDisplay, g_visualPlayer;
static u8 g_selectedRace;
static u8 g_originalGender, g_selectedGender;
static int g_enabled, g_genderOwned;

/* Unknown forms are preserved too. Warrior stances, priest Shadow Form and
 * rogue Stealth retain a humanoid body: keep skin, sex and gear enabled.
 * FORM_SHADOW=0x1C, FORM_STEALTH=0x1E (3.3.5a); never write the form field.
 * Also respect transformations without a form byte (e.g. polymorph). */
static int can_morph(u32 current, u32 native, u8 form, u32 owned)
{
    if (!native) return 0;
    if (form && form != 17 && form != 18 && form != 19 && form != 28 && form != 30) return 0;
    return current == native || (owned && current == owned);
}

/* Share one narrow eligibility check between skin and clothing. */
static u32 selected_humanoid_desc(u32 p)
{
    u32 desc;
    if (!p || p != g_visualPlayer || !g_enabled ||
        *(u32*)(p + 0x30) != g_ownerLo || *(u32*)(p + 0x34) != g_ownerHi) return 0;
    desc = *(u32*)(p + 8);
    if (!readable(desc, 0x1EC) || *(u32*)(desc + 0x10C) != g_selectedDisplay ||
        !can_morph(g_selectedDisplay, *(u32*)(desc + 0x110),
                   *(u8*)(desc + 0x1EB), g_selectedDisplay)) return 0;
    return desc;
}

/* Determine the visual race. This helper is NOT installed at 0x71A470:
 * BuildCharacterComponent bypasses that getter and reads the descriptor. */
static u32 __attribute__((thiscall)) model_race(void* unit)
{
    u32 p = (u32)unit, desc, extra;
    desc = selected_humanoid_desc(p);
    if (desc) return g_selectedRace;
    /* Original 0x71A470, byte-for-byte semantics (no recursion/trampoline). */
    extra = *(u32*)(p + 0x96C);
    if (extra) return *(u32*)(extra + 4);
    return *(u8*)(*(u32*)(p + 0xD0) + 0x44);
}

typedef u32 (__attribute__((thiscall)) *BuildCharacterFn)(void* unit, void* source, int useExtra);
static BuildCharacterFn g_buildCharacter;
static u32 g_paintCount, g_paintRace, g_paintNativeRace;
typedef u32 (__attribute__((thiscall)) *EquipmentGateFn)(void* unit);
static EquipmentGateFn g_equipmentGate;
static u32 g_gearOverrides;

/* 0x7202C0 is the client's visual equipment gate. Its normal fallback is
 * current display == native display. Base-race/gender morphs therefore
 * lose clothing, even though the skin builder itself is already fixed. */
static u32 __attribute__((thiscall)) hook_equipment_gate(void* unit)
{
    if (selected_humanoid_desc((u32)unit)) {
        if (!g_gearOverrides) log_msg("gear: local humanoid equipment enabled");
        g_gearOverrides++;
        return 1;
    }
    return g_equipmentGate(unit);
}

/* Eclipse intercepts BuildCharacterComponent at 0x71D010 and supplies the
 * worn race only while this synchronous painter reads the descriptor.
 * The generated component retains the chosen race after the field is put
 * back. Hooking the real builder also handles asynchronous model loads. */
static u32 __attribute__((thiscall)) hook_build_character(void* unit, void* source, int useExtra)
{
    u32 p = (u32)unit, desc = 0, result;
    u8 saved = 0, wanted = 0;
    if (!useExtra) desc = selected_humanoid_desc(p);
    if (desc) {
        saved = *(u8*)(desc + 0x5C);
        wanted = (u8)model_race(unit);
        *(u8*)(desc + 0x5C) = wanted;
    }
    result = g_buildCharacter(unit, source, useExtra);
    if (desc) {
        if (*(u8*)(desc + 0x5C) == wanted) *(u8*)(desc + 0x5C) = saved;
        if (!g_paintCount || g_paintRace != wanted) {
            log_hex("paint: original race", saved);
            log_hex("paint: texture race", wanted);
        }
        g_paintCount++;
        g_paintRace = wanted;
        g_paintNativeRace = saved;
    }
    return result;
}

/* Callers supply known whole, non-relative instruction sequences only. */
static void* detour_entry(u8* entry, void* replacement, const u8* original, u32 count)
{
    u8* trampoline;
    u32 oldProtect, ignored;
    u32 i;
    if (count < 5 || count > 16 || !readable((u32)entry, count)) return NULL;
    for (i = 0; i < count; i++) if (entry[i] != original[i]) return NULL;
    trampoline = (u8*)VirtualAlloc(NULL, count + 5, 0x3000, PAGE_EXECUTE_READWRITE);
    if (!trampoline) return NULL;
    for (i = 0; i < count; i++) trampoline[i] = entry[i];
    trampoline[count] = 0xE9;
    *(u32*)(trampoline + count + 1) = (u32)(entry + count) - ((u32)trampoline + count + 5);
    FlushInstructionCache((HANDLE)-1, trampoline, count + 5);
    if (!VirtualProtect(entry, count, PAGE_EXECUTE_READWRITE, &oldProtect)) return NULL;
    entry[0] = 0xE9;
    *(u32*)(entry + 1) = (u32)replacement - ((u32)entry + 5);
    for (i = 5; i < count; i++) entry[i] = 0x90;
    FlushInstructionCache((HANDLE)-1, entry, count);
    VirtualProtect(entry, count, oldProtect, &ignored);
    return trampoline;
}

static int install_appearance_hook(void)
{
    static int attempted;
    static const u8 original[] = {0x55,0x8B,0xEC,0x81,0xEC,0x78,0x01,0,0};
    if (attempted) return g_buildCharacter != NULL;
    attempted = 1;
    g_buildCharacter = (BuildCharacterFn)detour_entry((u8*)BUILD_CHARACTER_ADDR,
        (void*)hook_build_character, original, sizeof(original));
    if (!g_buildCharacter) { log_msg("paint: unsupported builder or detour failure"); return 0; }
    log_msg("paint: Eclipse builder path installed at 0x0071d010");
    return 1;
}

static int install_equipment_hook(void)
{
    static int attempted;
    /* mov eax,[ecx+8]; mov edx,[eax+8]: two whole non-relative instructions. */
    static const u8 original[] = {0x8B,0x41,8,0x8B,0x50,8};
    if (attempted) return g_equipmentGate != NULL;
    attempted = 1;
    g_equipmentGate = (EquipmentGateFn)detour_entry((u8*)EQUIPMENT_GATE_ADDR,
        (void*)hook_equipment_gate, original, sizeof(original));
    if (!g_equipmentGate) { log_msg("gear: unsupported gate or detour failure"); return 0; }
    log_msg("gear: visual equipment gate installed at 0x007202c0");
    return 1;
}

/* Break the old composite model association before building another race.
 * Only called for humanoid transitions, never on active druid/other forms. */
static void rebuild_humanoid(u32 player, u32 desc, u32 target)
{
    *(u32*)(desc + 0x10C) = 621;
    ADDR_UPDATE_DISPLAY_INFO((void*)player, 0);
    *(u32*)(desc + 0x10C) = target;
    ADDR_UPDATE_DISPLAY_INFO((void*)player, 0);
}

static void maintain_morph(int request)
{
    u32 player, vis, current, native, target, lo, hi;
    u8 gender, form, targetGender;
    int humanoid;

    player = local_player();
    g_visualPlayer = player;
    if (!player) {
        if (request) log_msg("apply: no player");
        return;
    }
    vis = *(u32*)(player + 0x08);
    if (!readable(vis, 0x1EC)) return;
    lo = *(u32*)(player + 0x30);
    hi = *(u32*)(player + 0x34);
    if (lo != g_ownerLo || hi != g_ownerHi) {
        log_msg(g_ownerLo || g_ownerHi ? "state: character changed; selection cleared" : "state: character initialized");
        g_ownerLo = lo; g_ownerHi = hi;
        g_originalGender = *(u8*)(vis + 0x5E);
        g_enabled = g_genderOwned = 0;
        g_ownedDisplay = g_selectedDisplay = 0;
    }
    if (request) {
        if (g_race == 0) {
            g_enabled = 0;
            log_msg("selection: disabled");
        } else {
            if (g_race > 11 || g_gender > 1 || !g_raceDisplayID[g_race][g_gender]) {
                log_msg("selection: invalid race/gender"); return;
            }
            g_selectedDisplay = g_raceDisplayID[g_race][g_gender];
            g_selectedRace = (u8)g_race;
            g_selectedGender = (u8)g_gender;
            g_enabled = 1;
            log_hex("selection: displayID", g_selectedDisplay);
        }
    }
    if (!g_enabled && !g_ownedDisplay && !g_genderOwned) return;
    current = *(u32*)(vis + 0x10C);
    native = *(u32*)(vis + 0x110); /* UNIT_FIELD_NATIVEDISPLAYID: read only */
    if (!current || !native) return; /* incomplete world/model update */
    form = *(u8*)(vis + 0x1EB); /* UNIT_FIELD_BYTES_2, byte 3 */
    gender = *(u8*)(vis + 0x5E);
    target = current;
    targetGender = gender;
    humanoid = can_morph(current, native, form, g_ownedDisplay);
    if (humanoid) {
        target = g_enabled ? g_selectedDisplay : native;
        targetGender = g_enabled ? g_selectedGender : g_originalGender;
    } else if (g_genderOwned) {
        targetGender = g_originalGender;
    }
    if (current == target && gender == targetGender && !(request && humanoid)) return;
    /* Refuse another executable layout before calling a fixed address. */
#ifndef DMORPH8_TEST
    if (!readable(0x0073E410, 6) ||
        *(u32*)0x0073E410 != 0x83EC8B55u ||
        *(u16*)0x0073E414 != 0x10ECu) {
        log_msg("apply: unsupported UpdateDisplayInfo signature"); return;
    }
#endif

    log_hex("apply: displayID", target);

    *(u32*)(vis + 0x10C) = target;
    *(u8* )(vis + 0x5E) = targetGender;
    g_genderOwned = targetGender != g_originalGender;
    if (target != current || can_morph(current, native, form, g_ownedDisplay))
        g_ownedDisplay = g_enabled && target == g_selectedDisplay ? target : 0;

    if (humanoid) rebuild_humanoid(player, vis, target);
    else ADDR_UPDATE_DISPLAY_INFO((void*)player, 1);
    log_msg("apply: done");
}

/* ------------------- триггер по хоткею (IAT-хуки) ------------------- */
static u32  g_lastTick    = 0;
static int  g_inTick = 0;

/* Tiny Lua bridge, verified against this Wow.exe's disassembly:
 * 818010 is cdecl(name, const char** out), NOT (lua_State*, name, out).
 * The helper balances the Lua stack itself. Only validated integers cross
 * the bridge; addon text is never executed as Lua code. */
typedef int (__cdecl *GetGlobalStringFn)(const char*, const char**);
typedef void (__cdecl *ExecuteLuaFn)(const char*, const char*, int);
static u32 g_addonAck, g_statusTick;

static int bridge_ready(void)
{
    const char* ready = NULL;
    if (!readable(0x00D3F78C, 4) || !readable(*(u32*)0x00D3F78C, 16)) return 0;
    /* Never enter Lua during another FrameScript execution. */
    if (!readable(0x00D413A0, 4) || *(u32*)0x00D413A0) return 0;
    if (*(u32*)0x00818010 != 0x8BEC8B55u ||
        *(u32*)0x00819210 != 0x51EC8B55u) return 0;
    return ((GetGlobalStringFn)0x00818010)("DMORPH8_READY", &ready) &&
           ready && ready[0] == '1' && ready[1] == 0;
}

/* Exact seq:race:gender protocol. Reject overflow, trailing data, NPC IDs. */
static int parse_addon_command(const char* text, u32* seq, u32* race, u32* gender)
{
    u32 values[3];
    int part, digits;
    for (part = 0; part < 3; part++) {
        values[part] = 0; digits = 0;
        while (*text >= '0' && *text <= '9') {
            if (++digits > 9) return 0;
            values[part] = values[part] * 10 + (u32)(*text++ - '0');
        }
        if (!digits || (part < 2 ? *text++ != ':' : *text != 0)) return 0;
    }
    if (!values[0] || values[1] > 11 || values[2] > 1) return 0;
    if (values[1] && !g_raceDisplayID[values[1]][values[2]]) return 0;
    *seq = values[0]; *race = values[1]; *gender = values[2];
    return 1;
}

static int poll_addon(void)
{
    const char* text = NULL;
    char command[40];
    u32 seq, race, gender;
    int i;
    if (!((GetGlobalStringFn)0x00818010)("DMORPH8_CMD", &text) || !text) return 0;
    for (i = 0; i < 39 && text[i]; i++) command[i] = text[i];
    if (i == 39 || i == 0) return 0;
    command[i] = 0;
    ((ExecuteLuaFn)0x00819210)("DMORPH8_CMD=''", "dmorph8", 0);
    if (!parse_addon_command(command, &seq, &race, &gender)) {
        log_msg("addon: invalid command"); return 0;
    }
    g_addonAck = seq;
    g_race = race; g_gender = gender;
    log_msg("addon: selection received");
    return 1;
}

static char* status_number(char* p, const char* name, u32 value)
{
    while (*name) *p++ = *name++;
    *p++ = '='; *p++ = '0'; *p++ = 'x';
    u32hex(value, p); p += 8; *p++ = ';';
    return p;
}

typedef struct BridgeStatus {
    u32 world, enabled, display, selected, form;
} BridgeStatus;

static void capture_bridge_status(BridgeStatus* status)
{
    u32 player = local_player(), vis;
    status->world = 0;
    status->enabled = (u32)g_enabled;
    status->selected = g_selectedDisplay;
    status->display = status->form = 0;
    if (!player) return;
    vis = *(u32*)(player + 8);
    if (!readable(vis, 0x1EC)) return;
    status->world = 1;
    status->display = *(u32*)(vis + 0x10C);
    status->form = *(u8*)(vis + 0x1EB);
}

static void publish_status(u32 now)
{
    char code[512];
    char* p = code;
    BridgeStatus status;
    if (g_statusTick && now - g_statusTick < 250) return;
    g_statusTick = now;
    capture_bridge_status(&status);
    p = status_number(p, "DMORPH8_VERSION", 4);
    p = status_number(p, "DMORPH8_BUILD", 13);
    p = status_number(p, "DMORPH8_HEARTBEAT", now);
    p = status_number(p, "DMORPH8_ACK", g_addonAck);
    p = status_number(p, "DMORPH8_WORLD", status.world);
    p = status_number(p, "DMORPH8_LOOKUP", g_lookupStage);
    p = status_number(p, "DMORPH8_ENABLED", status.enabled);
    p = status_number(p, "DMORPH8_DISPLAY", status.display);
    p = status_number(p, "DMORPH8_SELECTED", status.selected);
    p = status_number(p, "DMORPH8_FORM", status.form);
    p = status_number(p, "DMORPH8_PAINTS", g_paintCount);
    p = status_number(p, "DMORPH8_SKINRACE", g_paintRace);
    p = status_number(p, "DMORPH8_GEARCALLS", g_gearOverrides);
    *p = 0;
    ((ExecuteLuaFn)0x00819210)(code, "dmorph8", 0);
}

/* 1 = наш главный поток, 0 = другой поток, -1 = окно не наше/не найдено */
static int ours_thread(void* w)
{
    DWORD pid = 0, tid;
    if (!w) return -1;
    tid = GetWindowThreadProcessId(w, &pid);
    if (pid != GetCurrentProcessId() || tid == 0) return -1;
    return ((int)tid == (int)GetCurrentThreadId()) ? 1 : 0;
}

/* главный поток = поток, которому принадлежит окно игры */
static int is_main_thread(void)
{
    int r = ours_thread(GetForegroundWindow());
    if (r >= 0) return r;
    r = ours_thread(FindWindowA("GxWindowClass", NULL));
    if (r >= 0) return r;
    r = ours_thread(FindWindowA(NULL, "World of Warcraft"));
    if (r >= 0) return r;

    return 0;
}

static void tick(void)
{
    u32 now;
    int request = 0, addon;

    if (!is_main_thread() || g_inTick) return;

    now = GetTickCount();
    if (g_lastTick && (now - g_lastTick) < 60) return;
    g_lastTick = now;

    g_inTick = 1;
    if (!install_appearance_hook() || !install_equipment_hook()) { g_inTick = 0; return; }
    /* Bridge liveness belongs to the Lua session, not the current map.
     * Keep heartbeats during loading; commands wait for a player object. */
    addon = bridge_ready();
    if (addon && local_player() && poll_addon()) request = 1;
    maintain_morph(request);
    if (addon) publish_status(now);
    g_inTick = 0;
}

/* USER32.dll!PeekMessageA: насос сообщений, главный поток, каждый кадр */
static BOOL (WINAPI *r_PeekMessageA)(void*, void*, u32, u32, u32) = NULL;
static BOOL WINAPI hook_PeekMessageA(void* msg, void* hwnd, u32 mn, u32 mx, u32 rm)
{
    tick();
    if (!r_PeekMessageA) return 0;
    return r_PeekMessageA(msg, hwnd, mn, mx, rm);
}

/* WINMM.dll!timeGetTime: страховочный триггер */
static DWORD (WINAPI *r_timeGetTime)(void) = NULL;
static DWORD WINAPI hook_timeGetTime(void)
{
    tick();
    if (!r_timeGetTime) return GetTickCount();
    return r_timeGetTime();
}

/* ------------------- патч IAT wow.exe ------------------- */
static u32 rd32(const void* p) { return *(const u32*)p; }

static int patch_iat(const char* moduleName, const char* funcName, void* newFn, void** oldFn)
{
    u8* base = (u8*)GetModuleHandleA(NULL);
    u32 peOff, optOff, ddOff, impRva, i;
    u8* imp;

    if (!base) return 0;
    peOff = rd32(base + 0x3C);
    if (rd32(base + peOff) != 0x00004550u) return 0;    /* "PE\0\0" */
    optOff = peOff + 4 + 20;                            /* + IMAGE_FILE_HEADER */
    if (*(u16*)(base + optOff) != 0x10Bu) return 0;     /* PE32 only */
    ddOff = optOff + 96;                                /* DataDirectory */
    impRva = rd32(base + ddOff + 8);                    /* [1] = Import */
    if (!impRva) return 0;

    imp = base + impRva;
    for (i = 0; i < 512; i++, imp += 20) {
        u32 nameRva = rd32(imp + 12);
        u32 oft     = rd32(imp + 0);
        u32 ft      = rd32(imp + 16);
        if (!nameRva || !ft) break;                     /* конец таблицы */
        if (strieq((const char*)(base + nameRva), moduleName)) {
            u8* names = base + (oft ? oft : ft);
            u8* iat   = base + ft;
            int k;
            for (k = 0; k < 4096; k++) {
                u32 ent = rd32(names + k * 4);
                if (!ent) break;
                if (ent & 0x80000000u) continue;        /* импорт по ординалу */
                if (strieq((const char*)(base + ent + 2), funcName)) {
                    u32 oldProt = 0;
                    u32 cur = rd32(iat + k * 4);
                    if (!cur) return 0;             /* IAT ещё не заполнен — повторим позже */
                    if (!VirtualProtect(iat + k * 4, 4, PAGE_EXECUTE_READWRITE, &oldProt)) return 0;
                    if (oldFn) *oldFn = (void*)cur;
                    *(u32*)(iat + k * 4) = (u32)newFn;
                    VirtualProtect(iat + k * 4, 4, oldProt, &oldProt);
                    return 1;
                }
            }
        }
    }
    return 0;
}

static DWORD WINAPI init_thread(void* p)
{
    int i;
    (void)p;
    log_msg("init: thread start");
    for (i = 0; i < 600; i++) {
        if (!r_PeekMessageA &&
            patch_iat("USER32.dll", "PeekMessageA", (void*)hook_PeekMessageA, (void**)&r_PeekMessageA)) {
            log_hex("init: PeekMessageA orig", (u32)r_PeekMessageA);
        }
        if (!r_timeGetTime &&
            patch_iat("WINMM.dll", "timeGetTime", (void*)hook_timeGetTime, (void**)&r_timeGetTime)) {
            log_hex("init: timeGetTime orig", (u32)r_timeGetTime);
        }
        if (r_PeekMessageA) break;   /* главный триггер на месте */
        Sleep(100);
    }
    if (!r_PeekMessageA) log_msg("init: PeekMessageA NOT hooked");
    else log_msg("init: ready");
    return 0;
}

/* ------------------- экспорты DirectInput8 (проброс) ------------------- */
LONG WINAPI DirectInput8Create(void* hinst, DWORD version, void* riid, void** ppv, void* punk)
{
    typedef LONG (WINAPI *Fn)(void*, DWORD, void*, void**, void*);
    resolve_real_dinput();
    if (!r_DirectInput8Create) return 0x80004005L;
    return ((Fn)r_DirectInput8Create)(hinst, version, riid, ppv, punk);
}

LONG WINAPI DllGetClassObject(void* a, void* b, void** c)
{
    typedef LONG (WINAPI *Fn)(void*, void*, void**);
    resolve_real_dinput();
    if (!r_DllGetClassObject) return 0x80004005L;
    return ((Fn)r_DllGetClassObject)(a, b, c);
}

LONG WINAPI DllCanUnloadNow(void)
{
    typedef LONG (WINAPI *Fn)(void);
    resolve_real_dinput();
    if (!r_DllCanUnloadNow) return 0;
    return ((Fn)r_DllCanUnloadNow)();
}

LONG WINAPI DllRegisterServer(void)
{
    typedef LONG (WINAPI *Fn)(void);
    resolve_real_dinput();
    if (!r_DllRegisterServer) return 0x80004005L;
    return ((Fn)r_DllRegisterServer)();
}

LONG WINAPI DllUnregisterServer(void)
{
    typedef LONG (WINAPI *Fn)(void);
    resolve_real_dinput();
    if (!r_DllUnregisterServer) return 0x80004005L;
    return ((Fn)r_DllUnregisterServer)();
}

void* WINAPI GetdfDIJoystick(void)
{
    typedef void* (WINAPI *Fn)(void);
    resolve_real_dinput();
    if (!r_GetdfDIJoystick) return NULL;
    return ((Fn)r_GetdfDIJoystick)();
}

/* ------------------- DllMain ------------------- */
BOOL WINAPI DllMain(HMODULE hinstDLL, DWORD reason, void* reserved)
{
    char* p;
    (void)reserved;

    if (reason == 1 /*DLL_PROCESS_ATTACH*/) {
        GetModuleFileNameA(hinstDLL, g_logPath, 280);
        p = g_logPath;
        while (*p) p++;
        while (p > g_logPath && p[-1] != '\\' && p[-1] != '/') p--;
        p[0] = 'd'; p[1] = 'm'; p[2] = 'o'; p[3] = 'r'; p[4] = 'p';
        p[5] = 'h'; p[6] = '8'; p[7] = '.'; p[8] = 'l'; p[9] = 'o';
        p[10] = 'g'; p[11] = 0;
        log_msg("dinput8 DllMain attach (RaceMorph high-address support v13)");
        {
            HANDLE thread = CreateThread(NULL, 0, init_thread, NULL, 0, NULL);
            if (thread) CloseHandle(thread);
        }
    }
    return TRUE;
}
