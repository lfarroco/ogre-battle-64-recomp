#ifndef OGRE64_SDK_H
#define OGRE64_SDK_H

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef signed char s8;
typedef signed short s16;
typedef signed int s32;
typedef signed long long s64;
typedef float f32;
typedef double f64;

#ifndef OGRE_NULL
#define OGRE_NULL ((void*)0)
#endif

#ifndef OGRE_MODDING_H
#define OGRE_MODDING_H

#define RECOMP_IMPORT(mod, func) \
    _Pragma("GCC diagnostic push") \
    _Pragma("GCC diagnostic ignored \"-Wunused-parameter\"") \
    _Pragma("GCC diagnostic ignored \"-Wreturn-type\"") \
    __attribute__((noinline, weak, used, section(".recomp_import." mod))) func {} \
    _Pragma("GCC diagnostic pop")

#define RECOMP_EXPORT __attribute__((section(".recomp_export")))

#define RECOMP_PATCH __attribute__((section(".recomp_patch")))

#define RECOMP_FORCE_PATCH __attribute__((section(".recomp_force_patch")))

#define RECOMP_DECLARE_EVENT(func) \
    _Pragma("GCC diagnostic push") \
    _Pragma("GCC diagnostic ignored \"-Wunused-parameter\"") \
    __attribute__((noinline, weak, used, section(".recomp_event"))) void func {} \
    _Pragma("GCC diagnostic pop")

#define RECOMP_CALLBACK(mod, event) __attribute__((section(".recomp_callback." mod ":" #event)))

#define RECOMP_HOOK(func) __attribute__((section(".recomp_hook." func)))

#define RECOMP_HOOK_RETURN(func) __attribute__((section(".recomp_hook_return." func)))

#endif

#define OGRE_SCENE_REQUEST_BIT 0x8000u

#define OGRE_SCENE_LOADER 0x0002u
#define OGRE_SCENE_MISSION 0x0003u
#define OGRE_SCENE_TITLE 0x0004u
#define OGRE_SCENE_MAP 0x0005u
#define OGRE_SCENE_ORGANIZE 0x0006u
#define OGRE_SCENE_NAME_FORM 0x0007u
#define OGRE_SCENE_BOOT_INTRO 0x0009u
#define OGRE_SCENE_PUBLISHER_STILLS 0x000Au
#define OGRE_SCENE_ATTRACT_STORY 0x000Bu
#define OGRE_SCENE_ATTRACT_UNIT_INFO 0x000Cu
#define OGRE_SCENE_NEWGAME_STEP 0x000Du
#define OGRE_SCENE_BATTLE 0x000Eu
#define OGRE_SCENE_CREDITS 0x0011u
#define OGRE_SCENE_LOAD_GAME 0x0012u
#define OGRE_SCENE_CHAOS_FRAME 0x0013u
#define OGRE_SCENE_WITCH_DEN 0x0014u
#define OGRE_SCENE_CLOSING_MOVIE 0x0016u
#define OGRE_SCENE_TUTORIAL 0x0017u
#define OGRE_SCENE_PAK_MENU 0x0018u

#define OGRE_SAVE_COMMIT_MAGIC 0x37081383u
#define OGRE_SAVE_SUSPEND_SLOT 15u
#define OGRE_SAVE_SLOT_SIZE 0x1850u
#define OGRE_SAVE_RECORD15_OFFSET 0x30B0u
#define OGRE_SAVE_RECORD15_SIZE 0x4AE8u
#define OGRE_SAVE_IMAGE_SIZE 0x8000u

#define OGRE_INVENTORY_278_COUNT 278u
#define OGRE_INVENTORY_40_COUNT 40u
#define OGRE_BATTLE_REWARD_ITEMS_COUNT 20u
#define OGRE_OBJECT_DROP_TABLE_COUNT 35u

typedef struct {
    u16 id;
    u8 in_use;
    u8 count;
} OgreInventorySlot;

typedef struct {
    u16 type;
    u16 item_a;
    u16 item_b;
    u16 item_c;
} OgreObjectDropEntry;

typedef struct {
    u16 width;
    u16 height;
    s16 u;
    s16 v;
} OgreSpriteEntry;

typedef struct {
    u32 enter_fn;
    u32 update_fn;
    u32 hook_fn;
    u32 leave_fn;
    u32 bank_mask;
} OgreSceneDescriptor;

#define OGRE_ADDR_ACTIVE_SCENE_ID 0x800E810Eu
#define OGRE_ADDR_PENDING_SCENE 0x800C4C26u
#define OGRE_ADDR_ROOT_SCENE_ID 0x800E8214u
#define OGRE_ADDR_SCENE_DESCRIPTOR 0x800E8294u
#define OGRE_ADDR_NEWGAME_STEP 0x8018F1C0u
#define OGRE_ADDR_NEWGAME_NEXT_SCENE 0x8018F1C2u
#define OGRE_ADDR_FRAME_COUNTER 0x800AEFA4u
#define OGRE_ADDR_VI_RETRACE_COUNTER 0x800C4BCCu
#define OGRE_ADDR_PAD_REPORT_0 0x800E79B0u
#define OGRE_ADDR_SCENE_MODULE_MODE 0x801977E8u
#define OGRE_ADDR_SCENE03_MODE 0x80193700u
#define OGRE_ADDR_TUTORIAL_MODE 0x80196B0Cu
#define OGRE_ADDR_DL_CURSOR 0x800E9BA0u
#define OGRE_ADDR_SCREEN_STATE 0x80197B18u
#define OGRE_ADDR_MISSION_STATE_PTR 0x801AB870u

#define OGRE_ADDR_CHAOS_FRAME 0x801936C9u
#define OGRE_ADDR_GOLD 0x80196A8Cu
#define OGRE_ADDR_INVENTORY_278 0x80196B20u
#define OGRE_ADDR_INVENTORY_40 0x80193AE0u
#define OGRE_ADDR_BATTLE_REWARD_ITEMS 0x801936D8u
#define OGRE_ADDR_MAP_ITEM_COUNT 0x801F1002u
#define OGRE_ADDR_MAP_ITEM_IDS 0x801F1004u
#define OGRE_ADDR_OBJECT_DROP_TABLE 0x801EDB38u
#define OGRE_ADDR_SPRITE_TABLE 0x801A6FE0u

#define OGRE_ADDR_SAVE_IMAGE 0x800A83B8u
#define OGRE_ADDR_SAVE_DIRTY 0x800A83BCu
#define OGRE_ADDR_SAVE_SIGNATURE 0x800A8240u
#define OGRE_ADDR_SAVE_WRITE_SKIP 0x800C4800u

#define OGRE_ACTIVE_SCENE_ID (*(volatile u16*)OGRE_ADDR_ACTIVE_SCENE_ID)
#define OGRE_PENDING_SCENE (*(volatile u16*)OGRE_ADDR_PENDING_SCENE)
#define OGRE_ROOT_SCENE_ID (*(volatile u16*)OGRE_ADDR_ROOT_SCENE_ID)
#define OGRE_SCENE_DESCRIPTOR (*(OgreSceneDescriptor* volatile*)OGRE_ADDR_SCENE_DESCRIPTOR)
#define OGRE_NEWGAME_STEP (*(volatile u16*)OGRE_ADDR_NEWGAME_STEP)
#define OGRE_NEWGAME_NEXT_SCENE (*(volatile u16*)OGRE_ADDR_NEWGAME_NEXT_SCENE)
#define OGRE_FRAME_COUNTER (*(volatile u32*)OGRE_ADDR_FRAME_COUNTER)
#define OGRE_VI_RETRACE_COUNTER (*(volatile u32*)OGRE_ADDR_VI_RETRACE_COUNTER)
#define OGRE_PAD_REPORT_0 (*(volatile u16*)OGRE_ADDR_PAD_REPORT_0)
#define OGRE_SCENE_MODULE_MODE (*(volatile u32*)OGRE_ADDR_SCENE_MODULE_MODE)
#define OGRE_SCENE03_MODE (*(volatile u32*)OGRE_ADDR_SCENE03_MODE)
#define OGRE_TUTORIAL_MODE (*(volatile u32*)OGRE_ADDR_TUTORIAL_MODE)
#define OGRE_DL_CURSOR (*(volatile u32*)OGRE_ADDR_DL_CURSOR)
#define OGRE_SCREEN_STATE (*(volatile u32*)OGRE_ADDR_SCREEN_STATE)
#define OGRE_MISSION_STATE_PTR (*(volatile u32*)OGRE_ADDR_MISSION_STATE_PTR)

#define OGRE_CHAOS_FRAME (*(volatile u8*)OGRE_ADDR_CHAOS_FRAME)
#define OGRE_GOLD (*(volatile u32*)OGRE_ADDR_GOLD)
#define OGRE_INVENTORY_278 ((volatile OgreInventorySlot*)OGRE_ADDR_INVENTORY_278)
#define OGRE_INVENTORY_40 ((volatile OgreInventorySlot*)OGRE_ADDR_INVENTORY_40)
#define OGRE_BATTLE_REWARD_ITEMS ((volatile u16*)OGRE_ADDR_BATTLE_REWARD_ITEMS)
#define OGRE_MAP_ITEM_COUNT (*(volatile u8*)OGRE_ADDR_MAP_ITEM_COUNT)
#define OGRE_MAP_ITEM_IDS ((volatile u16*)OGRE_ADDR_MAP_ITEM_IDS)
#define OGRE_OBJECT_DROP_TABLE ((volatile OgreObjectDropEntry*)OGRE_ADDR_OBJECT_DROP_TABLE)
#define OGRE_SPRITE_TABLE ((const OgreSpriteEntry*)OGRE_ADDR_SPRITE_TABLE)

#define OGRE_SAVE_IMAGE (*(u8* volatile*)OGRE_ADDR_SAVE_IMAGE)
#define OGRE_SAVE_DIRTY (*(volatile u8*)OGRE_ADDR_SAVE_DIRTY)
#define OGRE_SAVE_SIGNATURE ((volatile char*)OGRE_ADDR_SAVE_SIGNATURE)
#define OGRE_SAVE_WRITE_SKIP (*(volatile u8*)OGRE_ADDR_SAVE_WRITE_SKIP)

static inline u16 ogre_active_scene_id(void) {
    return OGRE_ACTIVE_SCENE_ID;
}

static inline u16 ogre_pending_scene(void) {
    return OGRE_PENDING_SCENE;
}

static inline void ogre_request_scene(u16 scene_id) {
    OGRE_PENDING_SCENE = (u16)(OGRE_SCENE_REQUEST_BIT | (scene_id & 0x7FFFu));
}

static inline u16 ogre_newgame_step(void) {
    return OGRE_NEWGAME_STEP;
}

static inline u32 ogre_frame_counter(void) {
    return OGRE_FRAME_COUNTER;
}

static inline u32 ogre_vi_retrace_counter(void) {
    return OGRE_VI_RETRACE_COUNTER;
}

static inline u8 ogre_chaos_frame(void) {
    return OGRE_CHAOS_FRAME;
}

static inline void ogre_set_chaos_frame(u8 value) {
    OGRE_CHAOS_FRAME = value;
}

static inline u32 ogre_gold(void) {
    return OGRE_GOLD;
}

static inline void ogre_set_gold(u32 value) {
    OGRE_GOLD = value;
}

#define OGRE_FN_SCENE_MANAGER "func_80075BC0"
#define OGRE_FN_FRAME_UPDATE "func_80072398"
#define OGRE_FN_FRAME_TICK "func_80072944"
#define OGRE_FN_TASK_QUEUE_PROCESS "func_800765D8"
#define OGRE_FN_TASK_QUEUE_PUSH "func_80076F5C"
#define OGRE_FN_SCENE_SCRIPT_VM "func_80170974"
#define OGRE_FN_SCENE_02_ENTER "func_80178920"
#define OGRE_FN_SCENE_03_MISSION_ENTER "func_80173724"
#define OGRE_FN_SCENE_03_MISSION_UPDATE "func_801737CC"
#define OGRE_FN_SCENE_05_MAP_ENTER "func_8017B60C"
#define OGRE_FN_SCENE_06_ORGANIZE_ENTER "func_8017B6D0"
#define OGRE_FN_SCENE_07_NAME_ENTER "func_8017B794"
#define OGRE_FN_SCENE_SHARED_UPDATE "func_8017B858"
#define OGRE_FN_SCENE_SHARED_HOOK "func_8017B9C8"
#define OGRE_FN_SCENE_09_BOOT_UPDATE "func_80177DCC"
#define OGRE_FN_SCENE_0D_ENTER "func_80178568"
#define OGRE_FN_SCENE_0D_UPDATE "func_80178954"
#define OGRE_FN_SCENE_0D_HOOK "func_80178B40"
#define OGRE_FN_SCENE_0D_LEAVE "func_80178B7C"
#define OGRE_FN_SCENE_0E_BATTLE_ENTER "func_80177754"
#define OGRE_FN_SCENE_12_LOAD_ENTER "func_80178034"
#define OGRE_FN_SCENE_14_WITCH_DEN_ENTER "func_80178130"
#define OGRE_FN_SCENE_18_PAK_ENTER "func_8017BA60"
#define OGRE_FN_SCENE_18_PAK_UPDATE "func_8017BB28"

#define OGRE_FN_SAVE_SLOT_VALIDATE "func_8007541C"
#define OGRE_FN_SAVE_RECORD15_VALIDATE "func_80075578"
#define OGRE_FN_SAVE_LOAD_FIELDS "func_800749C0"
#define OGRE_FN_SAVE_SLOT_ERASE "func_80074834"
#define OGRE_FN_SAVE_SUSPEND_COMMIT "func_80074834"
#define OGRE_FN_SAVE_COMMIT "func_80074BF0"
#define OGRE_FN_SAVE_IMAGE_READ "func_80074CF0"
#define OGRE_FN_SAVE_IMAGE_WRITE "func_80074C58"
#define OGRE_FN_SAVE_SLOT_BLANK_HEADER "func_80074F9C"

#define OGRE_FN_BANKC_SCENE_0D_LEAVE_HELPER "func_ovlC_801B00D0"
#define OGRE_FN_BANKC_STEP_COMMAND_RUN "func_ovlC_80226FA8"
#define OGRE_FN_BANKC_STEP_COMMAND_DISPATCH "func_ovlC_8022683C"
#define OGRE_FN_BANKC_STEP_DESCRIPTOR_LOAD "func_ovlC_80227FF8"
#define OGRE_FN_BANKC_STEP_DESCRIPTOR_INTERP "func_ovlC_802282D8"
#define OGRE_FN_BANKE_SCENE_02_LOADER "func_ovlE_80198D28"
#define OGRE_FN_BANKE_SCENE_02_INIT_WORKER "func_ovlE_801980A0"
#define OGRE_FN_BANKH_SCENE_18_PAK_ENTER "func_ovlH_8019D67C"
#define OGRE_FN_BANKH_SCENE_18_PAK_UPDATE "func_ovlH_8019C69C"
#define OGRE_FN_BANKJ_BATTLE_RESULT_EXP "func_ovlJ_801D61C0"
#define OGRE_FN_BANKM_MAP_ENTER "func_ovlM_8019A7C0"
#define OGRE_FN_BANKM_MAP_UPDATE "func_ovlM_8019AF0C"
#define OGRE_FN_BANKM_MAP_HOOK "func_ovlM_801A103C"
#define OGRE_FN_BANKM_MAP_PARTY_DRAW "func_ovlM_801A2A7C"
#define OGRE_FN_BANKM_SPRITE_RECT_EMIT "func_ovlM_8019F83C"
#define OGRE_FN_BANKN_INVENTORY_ITEM_GRANT "func_ovlN_801DC740"
#define OGRE_FN_BANKN_MISSION_OBJECT_LIST_SCAN "func_ovlN_801D0B78"
#define OGRE_FN_BANKN_MISSION_ENTITY_WORK_LOOP "func_ovlN_801B2F4C"
#define OGRE_FN_BANKN_UNIT_MENU_WORK_LOOP "func_ovlN_80204C08"
#define OGRE_FN_BANKN_MAP_OBJECT_DROP_ROLL "func_ovlN_801AD6BC"
#define OGRE_FN_BANKN_MAP_GROUND_ITEM_GRANT "func_ovlN_801B9694"
#define OGRE_FN_BANKR_MAP_LOAD_ITEMS "func_ovlR_80215C38"
#define OGRE_FN_BANKS_ORGANIZE_ENTER "func_ovlS_801C19B0"
#define OGRE_FN_BANKS_ORGANIZE_UPDATE "func_ovlS_801C214C"
#define OGRE_FN_BANKS_ORGANIZE_HOOK "func_ovlS_801B7FC0"
#define OGRE_FN_BANKAH_BATTLE_PARTICIPANT_ALLOC "func_ovlAH_801D1508"
#define OGRE_FN_BANKAH_BATTLE_PARTICIPANT_TABLE_READ "func_ovlAH_801D0AAC"

RECOMP_IMPORT("*", void recomp_log(const char* message));
RECOMP_IMPORT("*", void* recomp_alloc(u32 size));
RECOMP_IMPORT("*", void recomp_free(void* ptr));

RECOMP_IMPORT("*", u32 osGetCount(void));
RECOMP_IMPORT("*", u64 osGetTime(void));

RECOMP_IMPORT("*", u16 func_80075A84(const void* data, u16 len, u32 seed));
RECOMP_IMPORT("*", u16 func_80075AC4(const void* data, u16 len));
RECOMP_IMPORT("*", u16 func_80075B00(const void* data, u16 len, u32 seed));
RECOMP_IMPORT("*", u16 func_80075B60(const void* data, u16 len));

RECOMP_IMPORT("*", const char* func_8016F500(u16 id));
RECOMP_IMPORT("*", void func_8016B774(void));

RECOMP_IMPORT("*", u32 func_8009DAF4(u32 asset_id));
RECOMP_IMPORT("*", void* func_8009DBB8(void* dst, u32 asset_id));
RECOMP_IMPORT("*", void* func_8009DD38(u32 asset_id));
RECOMP_IMPORT("*", u32 func_8007A7E0(const void* src));
RECOMP_IMPORT("*", u32 func_8007A110(void* dst, const void* src));

RECOMP_IMPORT("*", s32 func_8007541C(u32 slot, void* buf));
RECOMP_IMPORT("*", s32 func_80075578(void* buf));
RECOMP_IMPORT("*", void func_80074CF0(void* dst, u32 dev_off, u32 size));
RECOMP_IMPORT("*", void func_80074C58(const void* image));
RECOMP_IMPORT("*", void func_80074BF0(u32 magic));
RECOMP_IMPORT("*", void* func_80074AD4(u32 slot));
RECOMP_IMPORT("*", void func_80074834(u32 slot));
RECOMP_IMPORT("*", void func_800749C0(u32 slot));
RECOMP_IMPORT("*", void func_80074F9C(u32 slot));

RECOMP_IMPORT("*", void func_80093380(void* dst, u32 len));
RECOMP_IMPORT("*", void* func_80093060(const void* src, void* dst, u32 len));
RECOMP_IMPORT("*", s32 func_80092F50(const void* a, const void* b, u32 len));
RECOMP_IMPORT("*", void* func_80070F30(u32 size));
RECOMP_IMPORT("*", void func_800712C4(void* ptr));

static inline void ogre_log(const char* message) {
    recomp_log(message);
}

static inline void* ogre_recomp_alloc(u32 size) {
    return recomp_alloc(size);
}

static inline void ogre_recomp_free(void* ptr) {
    recomp_free(ptr);
}

static inline u32 ogre_os_get_count(void) {
    return osGetCount();
}

static inline u64 ogre_os_get_time(void) {
    return osGetTime();
}

static inline u16 ogre_checksum_sum_seeded(const void* data, u16 len, u32 seed) {
    return func_80075A84(data, len, seed);
}

static inline u16 ogre_checksum_sum(const void* data, u16 len) {
    return func_80075AC4(data, len);
}

static inline u16 ogre_checksum_bits_seeded(const void* data, u16 len, u32 seed) {
    return func_80075B00(data, len, seed);
}

static inline u16 ogre_checksum_bits(const void* data, u16 len) {
    return func_80075B60(data, len);
}

static inline const char* ogre_consumable_name(u16 id) {
    return func_8016F500(id);
}

static inline void ogre_inventory_rebuild_used(void) {
    func_8016B774();
}

static inline u32 ogre_asset_size(u32 asset_id) {
    return func_8009DAF4(asset_id);
}

static inline void* ogre_asset_load(void* dst, u32 asset_id) {
    return func_8009DBB8(dst, asset_id);
}

static inline void* ogre_asset_decode(u32 asset_id) {
    return func_8009DD38(asset_id);
}

static inline u32 ogre_lz_size(const void* src) {
    return func_8007A7E0(src);
}

static inline u32 ogre_lz_decompress(void* dst, const void* src) {
    return func_8007A110(dst, src);
}

static inline s32 ogre_save_slot_validate(u32 slot, void* buf) {
    return func_8007541C(slot, buf);
}

static inline s32 ogre_save_record15_validate(void* buf) {
    return func_80075578(buf);
}

static inline void ogre_save_image_read(void* dst, u32 dev_off, u32 size) {
    func_80074CF0(dst, dev_off, size);
}

static inline void ogre_save_image_write(const void* image) {
    func_80074C58(image);
}

static inline void ogre_save_commit(u32 magic) {
    func_80074BF0(magic);
}

static inline void* ogre_save_slot_summary_load(u32 slot) {
    return func_80074AD4(slot);
}

static inline void ogre_save_slot_erase(u32 slot) {
    func_80074834(slot);
}

static inline void ogre_save_load_fields(u32 slot) {
    func_800749C0(slot);
}

static inline void ogre_save_slot_blank_header(u32 slot) {
    func_80074F9C(slot);
}

static inline void ogre_bzero(void* dst, u32 len) {
    func_80093380(dst, len);
}

static inline void* ogre_bcopy(const void* src, void* dst, u32 len) {
    return func_80093060(src, dst, len);
}

static inline void* ogre_memcpy(void* dst, const void* src, u32 len) {
    return func_80093060(src, dst, len);
}

static inline s32 ogre_memcmp(const void* a, const void* b, u32 len) {
    return func_80092F50(a, b, len);
}

static inline void* ogre_malloc(u32 size) {
    return func_80070F30(size);
}

static inline void ogre_free(void* ptr) {
    func_800712C4(ptr);
}

#endif
