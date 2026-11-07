/* Offline x86 regression test. Runs in its own process, no WoW access. */
static unsigned int test_tls_manager;
static unsigned int __cdecl test_current_manager(void);
static unsigned int __cdecl test_active_player(void);
static unsigned int test_builder_entry;
static unsigned int test_equipment_entry;
static void __attribute__((thiscall)) test_rebuild(void* player, int force);
#define DMORPH8_TEST 1
#define CURRENT_MANAGER_FN test_current_manager
#define ACTIVE_PLAYER_FN test_active_player
#define BUILD_CHARACTER_ADDR test_builder_entry
#define EQUIPMENT_GATE_ADDR test_equipment_entry
#define ADDR_UPDATE_DISPLAY_INFO test_rebuild
#include "dinput8.c"

static u32 manager[0xC8 / 4];
static u32 other[0x40 / 4];
static u32 player[0x970 / 4];
static u32 connection[0x2ED4 / 4];
static u32 descriptors[0x200 / 4];
static u32 renderedRace, renderedGender, renderedGear, bounceCount;

static u32 __cdecl test_current_manager(void) { return test_tls_manager; }
static u32 __cdecl test_active_player(void)
{
    return readable(test_tls_manager,0xB0) ? *(u32*)(test_tls_manager+0xAC) : 0;
}

static u32 __attribute__((thiscall)) test_native_equipment_gate(void* unit)
{
    u32 desc = *(u32*)((u32)unit + 8);
    return *(u32*)(desc + 0x10C) == *(u32*)(desc + 0x110);
}

/* Regression for the actual failing path: the builder reads race directly
 * from the descriptor and never calls the model-race getter. */
static u32 __attribute__((thiscall)) test_native_builder(void* unit, void* source, int useExtra)
{
    u32 desc = *(u32*)((u32)unit + 8);
    (void)source;
    renderedRace = useExtra ? 2 : *(u8*)(desc + 0x5C);
    renderedGender = *(u8*)(desc + 0x5E);
    renderedGear = hook_equipment_gate(unit);
    return 0x1234;
}

static void __attribute__((thiscall)) test_rebuild(void* unit, int force)
{
    u32 desc = *(u32*)((u32)unit + 8);
    (void)force;
    if (*(u32*)(desc + 0x10C) == 621) bounceCount++;
    else hook_build_character(unit, unit, 0);
}

static int test_paint_detour(void)
{
    /* Execute the real x86 detour/trampoline against a tiny fake builder.
     * Its prologue matches the client; its body reads descriptor race directly
     * and returns it. Thus ECX, both stack arguments, RET 8 and restoration
     * are exercised without opening a game process. */
    const u8 code[] = {0x55,0x8B,0xEC,0x81,0xEC,0x78,1,0,0,
        0x8B,0x41,8,0x0F,0xB6,0x40,0x5C,0xC9,0xC2,8,0};
    u8* entry = (u8*)VirtualAlloc(NULL, 64, 0x3000, PAGE_EXECUTE_READWRITE);
    int i;
    u32 result;
    if (!entry) return 50;
    for(i=0;i<(int)sizeof(code);i++) entry[i]=code[i];
    FlushInstructionCache((HANDLE)-1, entry, sizeof(code));
    test_builder_entry=(u32)entry;
    if (!install_appearance_hook()) return 51;
    result=((BuildCharacterFn)entry)(player,player,0);
    if (result!=g_selectedRace || ((u8*)descriptors)[0x5C]!=6) return 52;
    ((u8*)descriptors)[0x1EB]=1;
    descriptors[0x10C/4]=892;
    result=((BuildCharacterFn)entry)(player,player,0);
    if(result!=6 || ((u8*)descriptors)[0x5C]!=6) return 53;
    return 0;
}

static int test_equipment_detour(void)
{
    /* Native fallback = display == native display, just like the failing
     * clothing branch. Execute the actual six-byte trampoline and RET. */
    const u8 code[] = {0x8B,0x41,8,0x8B,0x50,8,
        0x8B,0x90,0x10,1,0,0,0x3B,0x90,0x0C,1,0,0,
        0x0F,0x94,0xC0,0x0F,0xB6,0xC0,0xC3};
    u8* entry = (u8*)VirtualAlloc(NULL,64,0x3000,PAGE_EXECUTE_READWRITE);
    int i;
    if(!entry)return 60;
    for(i=0;i<(int)sizeof(code);i++)entry[i]=code[i];
    FlushInstructionCache((HANDLE)-1,entry,sizeof(code));
    test_equipment_entry=(u32)entry;
    if(!install_equipment_hook())return 61;
    ((u8*)descriptors)[0x1EB]=0;
    descriptors[0x10C/4]=g_selectedDisplay;
    if(((EquipmentGateFn)entry)(player)!=1 || g_equipmentGate(player)!=0)return 62;
    ((u8*)descriptors)[0x1EB]=1;
    descriptors[0x10C/4]=892;
    if(((EquipmentGateFn)entry)(player)!=0)return 63;
    g_enabled=0;
    descriptors[0x10C/4]=descriptors[0x110/4];
    if(((EquipmentGateFn)entry)(player)!=1)return 64;
    return 0;
}

static int test_forms(void)
{
    /* Fake objects and callback; no fixed-address memory reservations. */
    g_buildCharacter = test_native_builder;
    g_equipmentGate = test_native_equipment_gate;
    test_tls_manager = (u32)manager;
    connection[0x2ED0/4] = (u32)manager;
    manager[0xAC/4] = (u32)player;
    manager[0xC0/4] = player[0x30/4] = 123;
    manager[0xC4/4] = player[0x34/4] = 7;
    player[0x14/4] = 4;
    player[0x08/4] = (u32)descriptors;
    player[0xD0/4] = (u32)descriptors + 0x18;
    descriptors[0x10C/4] = descriptors[0x110/4] = 59;
    ((u8*)descriptors)[0x5C] = 6; /* native Tauren */
    ((u8*)descriptors)[0x5D] = 11; /* Druid: must never change */
    ((u8*)descriptors)[0x5E] = 0;
    g_race = 4; g_gender = 1;
    maintain_morph(1);
    if (descriptors[0x10C/4] != 56 || ((u8*)descriptors)[0x5E] != 1) return 12;
    if (renderedRace != 4 || !bounceCount || ((u8*)descriptors)[0x5C] != 6 ||
        ((u8*)descriptors)[0x5D] != 11) return 40;
    if(!renderedGear || test_native_equipment_gate(player))return 65;
    /* A later model-load callback outside maintain_morph must paint correctly
     * too, and the engine's return value must survive the wrapper. */
    renderedRace = 0;
    if (hook_build_character(player, player, 0) != 0x1234 || renderedRace != 4 ||
        ((u8*)descriptors)[0x5C] != 6) return 47;
    if (hook_build_character(player, 0, 1) != 0x1234 || renderedRace != 2 ||
        ((u8*)descriptors)[0x5C] != 6) return 48;
    /* Cat form remains a cat; original gender restored. */
    ((u8*)descriptors)[0x1EB] = 1;
    descriptors[0x10C/4] = 892;
    maintain_morph(0);
    if (descriptors[0x10C/4] != 892 || ((u8*)descriptors)[0x5E] != 0) return 13;
    if (model_race(player) != 6 || bounceCount != 1) return 41;
    if(renderedGear || hook_equipment_gate(player))return 66;
    g_race = 10; g_gender = 1;
    maintain_morph(1); /* F8 in cat form queues choice */
    if (descriptors[0x10C/4] != 892) return 14;
    ((u8*)descriptors)[0x1EB] = 0;
    descriptors[0x10C/4] = 59;
    maintain_morph(0);
    if (descriptors[0x10C/4] != 15475) return 15;
    if (renderedRace != 10 || ((u8*)descriptors)[0x5C] != 6) return 42;
    descriptors[0x10C/4] = 856; /* polymorph without form byte */
    maintain_morph(0);
    if (descriptors[0x10C/4] != 856) return 16;
    descriptors[0x10C/4] = 59;
    maintain_morph(0);
    if (descriptors[0x10C/4] != 15475) return 17;
    /* Instance loading removes the player object, then recreates it with
     * the same GUID. Selection and heartbeat payload must survive the gap. */
    {
        BridgeStatus status;
        u32 savedManager=test_tls_manager, savedGuid=g_ownerLo;
        test_tls_manager=0;
        maintain_morph(0);
        capture_bridge_status(&status);
        if(status.world || !status.enabled || status.selected!=15475 ||
            g_ownerLo!=savedGuid || status.display) return 70;
        test_tls_manager=savedManager;
        {
            static u32 recreatedPlayer[0x970/4], recreatedDescriptors[0x200/4];
            u32 i;
            for(i=0;i<0x970/4;i++) recreatedPlayer[i]=player[i];
            for(i=0;i<0x200/4;i++) recreatedDescriptors[i]=descriptors[i];
            recreatedPlayer[8/4]=(u32)recreatedDescriptors;
            recreatedPlayer[0xD0/4]=(u32)recreatedDescriptors+0x18;
            recreatedDescriptors[0x10C/4]=59;
            manager[0xAC/4]=(u32)recreatedPlayer;
            maintain_morph(0);
            capture_bridge_status(&status);
            if(!status.world || !status.enabled || status.display!=15475 ||
                g_ownerLo!=savedGuid || g_visualPlayer!=(u32)recreatedPlayer) return 74;
            manager[0xAC/4]=(u32)player;
        }
        descriptors[0x10C/4]=59;
        maintain_morph(0);
        capture_bridge_status(&status);
        if(!status.world || !status.enabled || status.display!=15475 ||
            g_ownerLo!=savedGuid) return 71;
        /* Temporary event transformation: keep selection, don't force it. */
        descriptors[0x10C/4]=123456;
        maintain_morph(0);
        capture_bridge_status(&status);
        if(!status.enabled || status.display!=123456 || status.selected!=15475) return 72;
        descriptors[0x10C/4]=59;
        maintain_morph(0);
        if(descriptors[0x10C/4]!=15475) return 73;
    }
    ((u8*)descriptors)[0x1EB] = 17; /* warrior stance */
    descriptors[0x10C/4] = 59;
    maintain_morph(0);
    if (descriptors[0x10C/4] != 15475) return 18;
    g_race = 0;
    maintain_morph(1);
    if (descriptors[0x10C/4] != 59 || ((u8*)descriptors)[0x5E] != 0) return 19;
    if (descriptors[0x110/4] != 59 || ((u8*)descriptors)[0x1EB] != 17) return 20;
    if (renderedRace != 6 || model_race(player) != 6) return 43;
    /* Character swap must not carry active selection to another GUID. */
    g_race = 4;
    maintain_morph(1);
    manager[0xC0/4] = player[0x30/4] = 124;
    descriptors[0x10C/4] = 59;
    maintain_morph(0);
    if (g_enabled || descriptors[0x10C/4] != 59) return 21;
    /* Actual relog regression: the legacy connection still names character A,
     * while the engine's TLS context has switched to a distinct manager B. */
    {
        static u32 managerB[0xC8/4], playerB[0x970/4], descriptorsB[0x200/4];
        BridgeStatus status;
        u32 i;
        g_race=4; g_gender=1;
        maintain_morph(1);
        for(i=0;i<0x970/4;i++)playerB[i]=player[i];
        for(i=0;i<0x200/4;i++)descriptorsB[i]=descriptors[i];
        playerB[8/4]=(u32)descriptorsB;
        playerB[0xD0/4]=(u32)descriptorsB+0x18;
        managerB[0xAC/4]=(u32)playerB;
        managerB[0xC0/4]=playerB[0x30/4]=125;
        managerB[0xC4/4]=playerB[0x34/4]=7;
        descriptorsB[0x10C/4]=descriptorsB[0x110/4]=51;
        ((u8*)descriptorsB)[0x5C]=2;
        ((u8*)descriptorsB)[0x5E]=0;
        test_tls_manager=(u32)managerB;
        if(connection[0x2ED0/4]!=(u32)manager || local_player()!=(u32)playerB)return 80;
        maintain_morph(0);
        capture_bridge_status(&status);
        if(!status.world || status.enabled || g_ownerLo!=125)return 81;
        g_race=1; g_gender=0;
        maintain_morph(1);
        if(descriptorsB[0x10C/4]!=49 || descriptors[0x10C/4]!=56)return 82;
        /* Old A returned by the engine must be rejected under B's GUID. */
        managerB[0xAC/4]=(u32)player;
        if(local_player())return 83;
        managerB[0xAC/4]=(u32)playerB;
        descriptors[0x10C/4]=59;
        ((u8*)descriptors)[0x5E]=0;
        test_tls_manager=(u32)manager;
        maintain_morph(0);
    }
    /* Every playable race/sex must select its own skin race, while native
     * race/class remain Tauren/Druid throughout the render callback. */
    {
        u32 r, sex;
        for (r=1; r<=11; r++) for (sex=0; sex<=1; sex++) {
            if (!g_raceDisplayID[r][sex]) continue;
            g_race=r; g_gender=sex;
            maintain_morph(1);
            if (model_race(player) != r || renderedRace != r || !renderedGear ||
                ((u8*)descriptors)[0x5C] != 6 || ((u8*)descriptors)[0x5D] != 11)
                return 44;
        }
    }
    /* The getter preserves NPC extra-data and other units verbatim. */
    {
        static u32 unrelated[0x970/4], extra[2];
        unrelated[8/4]=(u32)descriptors;
        unrelated[0xD0/4]=(u32)descriptors+0x18;
        if (model_race(unrelated)!=6) return 45;
        extra[1]=2;
        unrelated[0x96C/4]=(u32)extra;
        if (model_race(unrelated)!=2) return 46;
        hook_build_character(unrelated, unrelated, 0);
        if (renderedRace != 6 || ((u8*)descriptors)[0x5C] != 6) return 49;
        if(renderedGear || hook_equipment_gate(unrelated))return 67;
    }
    { int result=test_paint_detour(); if(result)return result; }
    return test_equipment_detour();
}

static int test_shadow_form(void)
{
    u32 sex;
    g_buildCharacter=test_native_builder;
    g_equipmentGate=test_native_equipment_gate;
    test_tls_manager=(u32)manager;
    manager[0xAC/4]=(u32)player;
    for(sex=0;sex<2;sex++) {
        u32 native=g_raceDisplayID[8][sex];
        manager[0xC0/4]=player[0x30/4]=200+sex;
        manager[0xC4/4]=player[0x34/4]=7;
        player[8/4]=(u32)descriptors;
        player[0xD0/4]=(u32)descriptors+0x18;
        player[0x14/4]=4;
        descriptors[0x10C/4]=descriptors[0x110/4]=native;
        ((u8*)descriptors)[0x5C]=8;
        ((u8*)descriptors)[0x5D]=5; /* Priest */
        ((u8*)descriptors)[0x5E]=(u8)sex;
        ((u8*)descriptors)[0x1EB]=28;
        /* Start already in Shadow Form: female applies immediately. */
        g_race=1;g_gender=1;
        maintain_morph(1);
        if(descriptors[0x10C/4]!=50 || renderedRace!=1 || renderedGender!=1 ||
            !renderedGear || ((u8*)descriptors)[0x1EB]!=28) return 90;
        /* Swap to male without leaving the aura. */
        g_gender=0;
        maintain_morph(1);
        if(descriptors[0x10C/4]!=49 || renderedGender!=0 || !renderedGear)return 91;
        /* Exit then re-enter Shadow Form: never restore native female gender
         * over a human male model (the previously broken user sequence). */
        ((u8*)descriptors)[0x1EB]=0;
        maintain_morph(0);
        ((u8*)descriptors)[0x1EB]=28;
        maintain_morph(0);
        hook_build_character(player,player,0);
        if(descriptors[0x10C/4]!=49 || renderedGender!=0 || renderedRace!=1 ||
            !renderedGear || !hook_equipment_gate(player))return 92;
        g_gender=1;
        maintain_morph(1);
        if(descriptors[0x10C/4]!=50 || renderedGender!=1 || !renderedGear)return 93;
        /* Reset must be immediate while the aura itself stays active. */
        g_race=0;
        maintain_morph(1);
        if(g_enabled || descriptors[0x10C/4]!=native || renderedGender!=sex ||
            renderedRace!=8 || !renderedGear || ((u8*)descriptors)[0x1EB]!=28)return 94;
        if(((u8*)descriptors)[0x5C]!=8 || ((u8*)descriptors)[0x5D]!=5 ||
            descriptors[0x110/4]!=native)return 95;
        ((u8*)descriptors)[0x1EB]=0;
        maintain_morph(0);
        if(descriptors[0x10C/4]!=native || ((u8*)descriptors)[0x5E]!=sex)return 96;
        /* Shadow Form doesn't override another actual transformation. */
        ((u8*)descriptors)[0x1EB]=28;
        descriptors[0x10C/4]=856;
        g_race=1;g_gender=0;
        maintain_morph(1);
        if(descriptors[0x10C/4]!=856 || hook_equipment_gate(player))return 97;
        descriptors[0x10C/4]=native;
        maintain_morph(0);
        if(descriptors[0x10C/4]!=49 || !hook_equipment_gate(player))return 98;
    }
    if(can_morph(59,59,1,0) || can_morph(59,59,5,0) ||
        can_morph(59,59,22,0) || can_morph(59,59,31,0) ||
        can_morph(59,59,99,0))return 99;
    return 0;
}

/* Regression: FORM_STEALTH must keep the selected sex, skin and worn gear,
 * and accept changes/reset without leaving stealth. The previous policy
 * restored native sex over the selected display and rejected both painters. */
static int test_rogue_stealth(void)
{
    u32 sex, race, gender, i;
    u8 snapshot[0x200];
    g_buildCharacter=test_native_builder;
    g_equipmentGate=test_native_equipment_gate;
    test_tls_manager=(u32)manager;
    manager[0xAC/4]=(u32)player;
    for(sex=0;sex<2;sex++) {
        u32 native=sex ? 58 : 57; /* Undead rogue, both original sexes. */
        manager[0xC0/4]=player[0x30/4]=300+sex;
        manager[0xC4/4]=player[0x34/4]=8;
        player[8/4]=(u32)descriptors;
        player[0xD0/4]=(u32)descriptors+0x18;
        player[0x14/4]=4;
        descriptors[0x10C/4]=descriptors[0x110/4]=native;
        ((u8*)descriptors)[0x5C]=5;
        ((u8*)descriptors)[0x5D]=4;
        ((u8*)descriptors)[0x5E]=(u8)sex;
        descriptors[0x1E8/4]=0x00030201; /* Preserve sheath/PvP/pet bytes. */
        g_race=1; g_gender=0;
        maintain_morph(1);
        ((u8*)descriptors)[0x1EB]=30;
        for(i=0;i<0x200;i++)snapshot[i]=((u8*)descriptors)[i];
        maintain_morph(0);
        hook_build_character(player,player,0);
        if(descriptors[0x10C/4]!=49 || renderedGender!=0 ||
            renderedRace!=1 || !renderedGear)return 100;
        /* Explicit selection while already stealthed: all twenty variants. */
        for(race=1;race<=11;race++) {
            if(race==9)continue;
            for(gender=0;gender<2;gender++) {
                g_race=race; g_gender=gender;
                maintain_morph(1);
                if(descriptors[0x10C/4]!=g_raceDisplayID[race][gender] ||
                    renderedRace!=race || renderedGender!=gender ||
                    !renderedGear || !hook_equipment_gate(player))return 101;
                /* Async repaint after exit/re-entry must use the same look. */
                ((u8*)descriptors)[0x1EB]=0;
                maintain_morph(0);
                ((u8*)descriptors)[0x1EB]=30;
                maintain_morph(0);
                hook_build_character(player,player,0);
                if(renderedRace!=race || renderedGender!=gender ||
                    !renderedGear)return 102;
                /* No change to form, gameplay flags, native race or items. */
                for(i=0;i<0x200;i++) {
                    if(i==0x5E || (i>=0x10C && i<0x110))continue;
                    if(((u8*)descriptors)[i]!=snapshot[i])return 103;
                }
            }
        }
        /* A real transformation still wins, even with stealth active. */
        descriptors[0x10C/4]=856;
        g_race=1;g_gender=0;
        maintain_morph(1);
        if(descriptors[0x10C/4]!=856 || hook_equipment_gate(player))return 104;
        descriptors[0x10C/4]=native;
        maintain_morph(0);
        if(descriptors[0x10C/4]!=49 || !hook_equipment_gate(player))return 105;
        g_race=0;
        maintain_morph(1);
        if(g_enabled || descriptors[0x10C/4]!=native || renderedGender!=sex ||
            renderedRace!=5 || !renderedGear || ((u8*)descriptors)[0x1EB]!=30)return 106;
        for(i=0;i<0x200;i++) {
            if(i==0x5E || (i>=0x10C && i<0x110))continue;
            if(((u8*)descriptors)[i]!=snapshot[i])return 107;
        }
    }
    return 0;
}

static int test_high_player(void)
{
    u32 p=(u32)VirtualAlloc((void*)0x90000000u,4096,0x3000,4);
    if(p!=0x90000000u)return 110;
    *(u32*)(p+0x30)=manager[0xC0/4]=123;
    *(u32*)(p+0x34)=manager[0xC4/4]=7;
    *(u32*)(p+0x14)=4;
    if(validated_player((u32)manager,p)!=p)return 111;
    if(readable(0xFFFFFFF0u,32) || readable(0,4))return 112;
    /* Map round trip with the same GUID: low -> loading -> high -> loading
     * -> low. Exercise the complete morph path, including high descriptors. */
    {
        u32 i, round;
        BridgeStatus status;
        g_buildCharacter=test_native_builder;
        g_equipmentGate=test_native_equipment_gate;
        player[8/4]=(u32)descriptors;
        player[0x14/4]=4;
        player[0x30/4]=123;player[0x34/4]=7;
        descriptors[0x10C/4]=descriptors[0x110/4]=58;
        ((u8*)descriptors)[0x5C]=5;
        ((u8*)descriptors)[0x5E]=1;
        ((u8*)descriptors)[0x1EB]=0;
        manager[0xAC/4]=(u32)player;
        test_tls_manager=(u32)manager;
        g_race=1;g_gender=0;
        maintain_morph(1);
        for(i=0;i<0x970;i++)((u8*)p)[i]=((u8*)player)[i];
        for(i=0;i<0x200;i++)((u8*)(p+0xA00))[i]=((u8*)descriptors)[i];
        *(u32*)(p+8)=p+0xA00;
        for(round=0;round<4;round++) {
            u32 target=(round&1)?(u32)player:p;
            u32 desc=*(u32*)(target+8);
            test_tls_manager=0;
            maintain_morph(0);capture_bridge_status(&status);
            if(status.world || !status.enabled)return 113;
            *(u32*)(desc+0x10C)=58;
            *(u8*)(desc+0x5E)=1;
            manager[0xAC/4]=target;
            test_tls_manager=(u32)manager;
            maintain_morph(0);capture_bridge_status(&status);
            if(!status.world || status.display!=49 || renderedRace!=1 ||
               renderedGender!=0 || !renderedGear)return 114;
        }
    }

    return 0;
}
int mainCRTStartup(void)
{
    u32 seq, race, gender;
    if (!parse_addon_command("123:4:1", &seq, &race, &gender) ||
        seq != 123 || race != 4 || gender != 1) return 30;
    if (!parse_addon_command("1:0:0", &seq, &race, &gender)) return 31;
    if (parse_addon_command("1:9:0", &seq, &race, &gender) ||
        parse_addon_command("0:4:1", &seq, &race, &gender) ||
        parse_addon_command("1:4:2", &seq, &race, &gender) ||
        parse_addon_command("1:4:1;print('x')", &seq, &race, &gender) ||
        parse_addon_command("1000000000:4:1", &seq, &race, &gender) ||
        parse_addon_command("1:4", &seq, &race, &gender)) return 32;
    manager[0xC0 / 4] = 0x12345678;
    manager[0xC4 / 4] = 0x07000000;
    manager[0xAC / 4] = (u32)other;
    other[0x30 / 4] = 0x12345678;
    other[0x34 / 4] = 0x08000000; /* same low GUID, different high */
    other[0x14 / 4] = 4;
    other[0x3C / 4] = (u32)player;
    player[0x30 / 4] = 0x12345678;
    player[0x34 / 4] = 0x07000000;
    player[0x14 / 4] = 4;
    if (validated_player((u32)manager,(u32)player) != (u32)player) return 1;
    if (validated_player((u32)manager,(u32)other)) return 2;
    player[0x14 / 4] = 3; /* reject a unit with matching GUID */
    if (validated_player((u32)manager,(u32)player)) return 2;
    player[0x14 / 4] = 4;
    manager[0xC0 / 4] = 0;
    manager[0xC4 / 4] = 0;
    if (validated_player((u32)manager,(u32)player)) return 3;
    manager[0xC0 / 4] = 1;
    if (validated_player((u32)manager,(u32)player)) return 4;
    if (validated_player((u32)manager,0) || validated_player((u32)manager,1)) return 6;
    if (validated_player(0,(u32)player) || validated_player(0x10000,(u32)player)) return 7;
    {int result=test_forms();if(result)return result;}
    {int result=test_shadow_form();if(result)return result;}
    {int result=test_rogue_stealth();if(result)return result;}
    return test_high_player();
}
