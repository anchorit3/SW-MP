#include "MpHooks.h"
#include "CampaignHooks.h"
#include "EscapePodHooks.h"
#include "FleetTransfer.h"
#include "LobbyScreen.h"
#include "LobbyText.h"
#include "../core/Logger.h"
#include "../core/TextEncoding.h"
#include "../game/HangarCatalog.h"
#include "../net/MpSession.h"

#include <MinHook.h>
#include <windows.h>
#include <intrin.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_set>

namespace swmp {

namespace {

constexpr uintptr_t kExpectedImgBase = 0x00400000;
constexpr DWORD     kSw1TimeStamp    = 0x430EFB16;
constexpr DWORD     kSw1SizeOfImage  = 0x00312000;

constexpr uintptr_t kAddrGlobalRoot     = 0x006DA200;
constexpr uintptr_t kAddrLuaState       = 0x006D9AD4;
constexpr uintptr_t kAddrSetPause       = 0x0048FC00; // WorldManager::SetPause(int mode)
constexpr uintptr_t kAddrOutputToScreenLog = 0x004F0D30; // InterfaceManager::OutputToScreenLog(const char* text, float duration)
constexpr uintptr_t kAddrBucketDeleteMarked = 0x00428360;
constexpr uint32_t  kVtblPortalGlow         = 0x0065CCE4;
constexpr size_t    kPortalGlowBucketOffset = 0x10 + 0x11 * 4;
constexpr uintptr_t kAddrStartLevel     = 0x00490090; // WorldManager::StartLevel(const char* level, int flag)
constexpr uintptr_t kAddrMainTick       = 0x00490270; // GameApp::MainTick()
constexpr uintptr_t kAddrPushScreen     = 0x004791B0; // UIScreenStack::PushScreen(int screenId, int flag)
constexpr uintptr_t kAddrSetState       = 0x004B5C00; // GameStateMachine::SetState(int state)
constexpr uintptr_t kAddrVfsFileExists  = 0x005C8570; // VFS::FileExists(const char* path)
constexpr uintptr_t kAddrGetPosition    = 0x00592530; // Carcass::GetPosition()
constexpr uintptr_t kAddrGetOrientation = 0x00592F80; // Carcass::GetOrientation()
constexpr uintptr_t kAddrCarcassApplyDmg= 0x00592FE0; // Carcass::ApplyDamage(...)
constexpr uintptr_t kAddrShipApplyDmg   = 0x005A31B0; // Ship::ApplyDamage(...)
constexpr uintptr_t kAddrShipPushCmd    = 0x005A4AA0; // Ship::CommandQueue::PushCommand(...)
constexpr uintptr_t kAddrCmdAttackCtor  = 0x0049FD80; // CommandAttack::ctor(void* target)
constexpr uintptr_t kAddrCmdAttackDtor  = 0x0049FDF0; // CommandAttack::dtor()
constexpr uintptr_t kAddrCmdAttackMissleCtor = 0x004A06A0; // CommandAttackMissle::ctor(void* target)
constexpr uintptr_t kAddrCmdAttackMissleDtor = 0x004A0710; // CommandAttackMissle::dtor()
constexpr uintptr_t kAddrCmdMoveCtor    = 0x004A3270; // CommandMove::ctor(const float* dest, uint32_t flags)
constexpr uintptr_t kAddrCmdMoveDtor    = 0x004A32F0; // CommandMove::dtor()
constexpr uintptr_t kAddrCmdStopCtor    = 0x004A3E90; // CommandStop::ctor(uint32_t stopFlag)
constexpr uintptr_t kAddrCmdStopDtor    = 0x004A3EF0; // CommandStop::dtor()
constexpr uintptr_t kAddrCmdEscortCtor  = 0x005466D0; // CommandEscort::ctor(void* target)
constexpr uintptr_t kAddrCmdEscortDtor  = 0x004A2090; // CommandEscort::dtor()
constexpr uintptr_t kAddrCmdDockCtor          = 0x004A1370; // CommandDock::ctor(void* targetBigShip)
constexpr uintptr_t kAddrCmdDockDtor          = 0x004A13E0; // CommandDock::dtor()
constexpr uintptr_t kAddrCmdComeToPortalCtor  = 0x004A16E0; // CommandComeToPortal::ctor(void* target)
constexpr uintptr_t kAddrCmdComeToPortalDtor  = 0x004A1750; // CommandComeToPortal::dtor()
constexpr uintptr_t kAddrCmdRoundPatrolCtor   = 0x004A3C60; // CommandRoundPatrol::ctor(const EngineVec3ArrayView*, uint32_t, uint32_t)
constexpr uintptr_t kAddrCmdRoundPatrolDtor   = 0x004A3A10; // CommandRoundPatrol::dtor()
constexpr uintptr_t kAddrHangarFindShipSlot   = 0x00599570; // int32_t __thiscall BigShipHangar::FindShipSlot(void* ship)
constexpr uintptr_t kAddrHangarGetShip        = 0x00599670; // void* __thiscall BigShipHangar::GetShip(int32_t slotIdx)
constexpr uintptr_t kAddrHangarLaunchShip     = 0x005996C0; // int32_t __thiscall BigShipHangar::LaunchShip(int32_t slotIdx)
constexpr uintptr_t kAddrHangarPlaceShip      = 0x00599AD0; // int32_t __thiscall BigShipHangar::PlaceShipToHangar(void* ship, int32_t flag)
constexpr uintptr_t kAddrGetGameApp     = 0x0041E080; // void* __cdecl GetGameApp()
constexpr uintptr_t kAddrGetProjMgr     = 0x0048F690; // void* __thiscall GameApp::GetProjectileManager()
constexpr uintptr_t kAddrRefPtGetPos    = 0x0041F050; // float* __thiscall RefPoint::GetPosition(float out[3])
constexpr uintptr_t kAddrRefPtGetOri    = 0x0041F0E0; // float* __thiscall RefPoint::GetOrientation(float out[4])
constexpr uintptr_t kAddrSpawnShot      = 0x004B1F20; // int __thiscall ProjectileManager::SpawnShot(...)
constexpr uintptr_t kAddrMissileLaunch  = 0x005B7C50; // void* __cdecl MissileLaunch(...)
constexpr uintptr_t kAddrStrCstr        = 0x00451880; // EngineString::c_str()
constexpr uintptr_t kAddrLuaDoString    = 0x005D4670; // int __cdecl lua_dostring(lua_State* L, const char* s)
constexpr uintptr_t kAddrCreateFloatMod = 0x0058E080; // ModuleContainer* __thiscall ModuleFactory::CreateFloatingModule(const char* modName)
constexpr uintptr_t kAddrComplexSpecExecBase = 0x005BC1D0; // int __thiscall ComplexSpecialAction::ExecuteBase(void* targetShip)
constexpr uintptr_t kAddrSimpleSpecExecBase  = 0x005C09A0; // int __thiscall SimpleSpecialAction::ExecuteBase()
constexpr uintptr_t kAddrPilotGetShip        = 0x004E5FD0; // void* __thiscall Pilot::GetShip()
constexpr uintptr_t kAddrShipGetPilot        = 0x005A1410; // void* __thiscall Ship::GetPilot()
constexpr uintptr_t kAddrSpecMapBegin        = 0x005C1670; // void* __thiscall SpecMap::begin(void** outIt)
constexpr uintptr_t kAddrSpecMapEnd          = 0x005C1680; // void* __thiscall SpecMap::end(void** outEnd)
constexpr uintptr_t kAddrSpecMapNeq          = 0x005C1650; // int __thiscall SpecMapIter::operator!=(void** other)
constexpr uintptr_t kAddrSpecMapNext         = 0x005C1690; // void* __thiscall SpecMapIter::operator++()
constexpr uintptr_t kAddrSpecMapVal          = 0x005C1A20; // void* __thiscall SpecMapIter::value()
constexpr uintptr_t kAddrShipAttachedRadarCollect = 0x0054F7F0; // int __thiscall ShipAttachedRadar::CollectVisible(void* outVisibleList)
constexpr uintptr_t kAddrMapRadarCollect          = 0x0054FA80; // int __thiscall MapRadar::CollectVisible(void* outVisibleList)
constexpr uintptr_t kAddrShipGetMaxRadarRange     = 0x005A2590; // float __thiscall Ship::GetMaxRadarRange()
constexpr uintptr_t kAddrPopScreen                = 0x00479000; // int __thiscall UIScreenStack::PopScreen(int32_t flag)
constexpr uintptr_t kAddrBaseWindow2Init          = 0x00529FB0; // int __thiscall BaseWindow2::Init()
constexpr uintptr_t kAddrSetCurrentTradeStation   = 0x00549630; // int __thiscall PlayerTeam::SetCurrentTradeStation(void* station)
constexpr uintptr_t kAddrRegisterLuaGlobal        = 0x0055FB60; // int __cdecl RegisterLuaGlobal(const char* name, int(__cdecl* fn)(void*))
constexpr uintptr_t kAddrListSeek                 = 0x0053D440; // void __thiscall EngineList::Seek(int32_t index)
constexpr uintptr_t kAddrModuleSlotGetModule      = 0x004F0FC0; // void* __thiscall ModuleSlot::GetModule()
constexpr uintptr_t kAddrShipAssignPilot          = 0x005A20B0;
constexpr uintptr_t kAddrPilotGetSideName         = 0x004E60E0;
constexpr uintptr_t kAddrInventoryAddModule       = 0x0059D290;
constexpr uintptr_t kAddrInventoryAddShip         = 0x0059DB20;
constexpr uintptr_t kAddrInventoryListEraseSlot   = 0x0059CC00;
constexpr uintptr_t kAddrRefCountRelease          = 0x0049CB40;
constexpr uintptr_t kAddrGetModuleFactory         = 0x0048F380; // void* __cdecl GetModuleFactory()
constexpr uintptr_t kAddrCreateModule             = 0x0058DE90; // void* __thiscall ModuleFactory::CreateModule(const char* modName)
constexpr uintptr_t kAddrShipMountModule          = 0x005A58C0; // int __thiscall Ship::MountModule(void* mod, int32_t slotIdx, int32_t checkValid)
constexpr uintptr_t kAddrShipUnmountModule        = 0x005A4040; // int __thiscall Ship::UnmountModule(void* mod)
constexpr uintptr_t kAddrGetCurrentState          = 0x004B5800; // int32_t __thiscall GameStateMachine::GetCurrentState()
constexpr uintptr_t kAddrShipGetFlight        = 0x005A1FF0; // void* __thiscall Ship::GetFlight()
constexpr uintptr_t kAddrFlightGetGroup       = 0x00550230; // void* __thiscall Flight::GetGroup()
constexpr uintptr_t kAddrFlightGetLeaderPilot = 0x00550A00; // void* __thiscall Flight::GetLeaderPilot()
constexpr uintptr_t kAddrFlightGetLeaderShip  = 0x00550AA0; // void* __thiscall Flight::GetLeaderShip()
constexpr uintptr_t kAddrFlightMemberGetShip  = 0x00548000; // void* __thiscall FlightMember::GetShip()
constexpr uintptr_t kAddrFlightAddPilot       = 0x00553370; // int   __thiscall Flight::AddPilot(void* pilot)
constexpr uintptr_t kAddrFlightRemovePilot    = 0x00552DA0; // int   __thiscall Flight::RemovePilot(void* pilot)
constexpr uintptr_t kAddrFlightSetLeaderPilot = 0x00553250; // void  __thiscall Flight::SetLeaderPilot(void* pilot)
constexpr uintptr_t kAddrFlightAutoPickLeader = 0x00553540; // void  __thiscall Flight::AutoPickLeader()
constexpr uintptr_t kAddrFlightIsVisible            = 0x00550380; // int   __thiscall Flight::IsVisible()
constexpr uintptr_t kAddrFlightGetCount             = 0x005507D0; // int   __thiscall Flight::GetCount()
constexpr uintptr_t kAddrGroupCreateFlight          = 0x005559C0; // void* __thiscall Group::CreateFlight(const char* name)
constexpr uintptr_t kAddrDeselectShip               = 0x004F18C0; // void  __thiscall SelectionManager::DeselectShip(void* ship)
constexpr uintptr_t kAddrContactBadgeUpdate         = 0x00520B80; // int   __thiscall ContactFlightBadge::Update(float dt)
constexpr uintptr_t kAddrContactBadgeRebuildShips   = 0x00520CE0; // void  __thiscall ContactFlightBadge::RebuildShips()
constexpr uintptr_t kAddrContactsPanelAddBadge      = 0x00520FD0; // void* __thiscall ContactsPanel::AddFlightBadge(void* flight)
constexpr uintptr_t kAddrContactsPanelTick          = 0x00521530; // void  __thiscall ContactsPanel::Tick(float dt)
constexpr uintptr_t kAddrGetLocManager            = 0x00418670; // void* __cdecl GetLocManager()
constexpr uintptr_t kAddrEngineStrCtor            = 0x0040A5C0; // void* __thiscall EngineString::ctor(const char* s)
constexpr uintptr_t kAddrEngineStrDtor            = 0x004035A0; // void  __thiscall EngineString::dtor()
constexpr uintptr_t kAddrEngineStrAssign          = 0x00403D40; // void* __thiscall EngineString::assign(const char* s)
constexpr uintptr_t kAddrLocKeyCtor               = 0x00451750; // void* __thiscall LocKey::ctor(const void* engineStr)
constexpr uintptr_t kAddrLocKeyDtor               = 0x00451770; // void  __thiscall LocKey::dtor()
constexpr uintptr_t kAddrLocMapFind               = 0x0046AD40; // void** __thiscall LocMap::find(void** outIter, const void* locKey)
constexpr uintptr_t kAddrInvalidEntityId          = 0x006D77D0; // uint32_t sentinel for unlocked LaunchController bay (+0x34)
constexpr uintptr_t kAddrResolveVoicePath         = 0x0057B040; // EngineString* __stdcall ResolveVoicePath(const char* relVoicePath)
constexpr uintptr_t kAddrFlightFindMemberByShip   = 0x00551BD0; // void* __thiscall Flight::FindMemberByShip(void* ship)
constexpr uintptr_t kAddrFlightMemberSetRole      = 0x00548110; // void  __thiscall FlightMember::SetRole(int32_t role)
constexpr uintptr_t kRetUiSetRole                 = 0x005253B1u; // HUD btAssign call site after 0x005253AC
constexpr uintptr_t kAddrModuleGetOwnerShip       = 0x0058C870; // void* __thiscall Module::GetOwnerShip()
constexpr uintptr_t kAddrWeaponEnable             = 0x005B39F0; // void  __thiscall WeaponModule::Enable()
constexpr uintptr_t kAddrWeaponDisable            = 0x005B3A00; // void  __thiscall WeaponModule::Disable()

constexpr float kTradeStationPos[3]     = { -390.0f, -15.0f, -340.0f };
constexpr float kTradeDockTriggerRadius = 95.0f;
constexpr float kTradeDockResetRadius   = 135.0f;

constexpr uint32_t  kVtblCmdAttack        = 0x0064F2EC;
constexpr uint32_t  kVtblCmdAttackMissle  = 0x0064F398;
constexpr uint32_t  kVtblCmdMove          = 0x0064F6FC;
constexpr uint32_t  kVtblCmdStop          = 0x0064F7A4;
constexpr uint32_t  kVtblCmdEscort        = 0x0064F58C;
constexpr uint32_t  kVtblCmdDock          = 0x0064F488; // CommandComeToHangar (dock in mothership hangar)
constexpr uint32_t  kVtblCmdComeToPortal  = 0x0064F4BC; // CommandComeToPortal
constexpr uint32_t  kVtblCmdRoundPatrol   = 0x0064F770; // CommandRoundPatrol
constexpr uint32_t  kVtblCmdDockWingman   = 0x0064F558;
constexpr uint32_t  kVtblModuleContainer  = 0x00665890;
constexpr uint32_t  kVtblPortal           = 0x006659A8;

// Verified Player UI Ship::PushCommand return addresses (0x004F7080..0x004F7A50 -> FlightAIControl)
constexpr uintptr_t kRetUiMove          = 0x00546387u;
constexpr uintptr_t kRetUiMoveToObject  = 0x00546AD5u;
constexpr uintptr_t kRetUiAttack        = 0x00546BB6u;
constexpr uintptr_t kRetUiAttackMissile = 0x00546CA6u;
constexpr uintptr_t kRetUiEscort        = 0x00546D53u;
constexpr uintptr_t kRetUiDock          = 0x0054642Fu;
constexpr uintptr_t kRetUiComeToPortal  = 0x00546E22u;
constexpr uintptr_t kRetUiStop          = 0x005464CFu;
constexpr uintptr_t kRetUiRoundPatrol   = 0x00546579u; // FlightAIControl::RoundPatrol

// Verified engine internal Ship::PushCommand return addresses
constexpr uintptr_t kRetLaunchExitMove            = 0x004C5662u; // LaunchController::LaunchShip exit Move
constexpr uintptr_t kRetFlightFormationMove       = 0x00547247u; // FlightAIControl::UpdateFormation wingman Move
constexpr uintptr_t kRetFlightTaskSwitch          = 0x005480E1u; // FlightAIControl CommandFlightShipTaskSwitch
constexpr uintptr_t kRetFlightBroadcastSkipLeader = 0x0054683Du; // FlightAIControl::BroadcastCommand (skipLeader=1)
constexpr uintptr_t kRetFlightBroadcastAll        = 0x005468A7u; // FlightAIControl::BroadcastCommand (skipLeader=0)
constexpr uintptr_t kRetWingmanForwardToLeader    = 0x004C8AC2u; // ShipAI wingman -> leader forwarding
constexpr uintptr_t kRetShipAiInternal1           = 0x004D7F9Fu;
constexpr uintptr_t kRetShipAiInternal2           = 0x004D7FFCu;
constexpr uintptr_t kRetShipAiInternal3           = 0x004D80DDu;
constexpr uintptr_t kRetShipAiInternal4           = 0x004D9BD9u;
constexpr uintptr_t kRetShipAiInternal5           = 0x004D9CDAu;
constexpr uintptr_t kRetShipAiInternal6           = 0x004DC699u;
constexpr uintptr_t kRetShipAiInternal7           = 0x004DC71Du;
constexpr uintptr_t kRetShipCollideNotify         = 0x005923A8u;
constexpr uintptr_t kRetGroupRelationNotify       = 0x0059E71Du;
constexpr uintptr_t kRetWeaponReact1              = 0x005AF505u;
constexpr uintptr_t kRetWeaponReact2              = 0x005B38A1u;
constexpr uintptr_t kRetWeaponReact3              = 0x005B3E17u;
constexpr uintptr_t kRetWeaponReact4              = 0x005B44A9u;
constexpr uintptr_t kRetWeaponReact5              = 0x005B58BBu;
constexpr uintptr_t kRetWeaponReact6              = 0x005B65BEu;
constexpr uintptr_t kRetPlaceToHangarNotify       = 0x0059AE49u; // BigShipHangar::PlaceShipToHangar notification
constexpr uintptr_t kRetWingmanSplitDock          = 0x004DF8FEu; // TaskComeToHangar wingman split + CommandComeToHangar
constexpr uint32_t  kVtblXmlInt          = 0x0066437C;
constexpr uint32_t  kVtableMapRadar0     = 0x0065D608;
constexpr uint32_t  kVtableMapRadar1     = 0x0065D600;

constexpr int32_t   kStateLoadLevel     = 0x0A;
constexpr int32_t   kStateMainMenu      = 0x0B;
constexpr int32_t   kStateIntroVideos   = 0x0C;
constexpr int32_t   kScreenIdBaseHangar = 5;

using FnShipGetFlight        = void* (__thiscall*)(void* ship);
using FnFlightGetGroup       = void* (__thiscall*)(void* flight);
using FnFlightGetLeaderPilot = void* (__thiscall*)(void* flight);
using FnFlightGetLeaderShip  = void* (__thiscall*)(void* flight);
using FnFlightMemberGetShip  = void* (__thiscall*)(void* member);
using FnFlightAddPilot       = int   (__thiscall*)(void* flight, void* pilot);
using FnFlightRemovePilot    = int   (__thiscall*)(void* flight, void* pilot);
using FnFlightSetLeaderPilot = void  (__thiscall*)(void* flight, void* pilot);
using FnFlightAutoPickLeader = void  (__thiscall*)(void* flight);
using FnFlightIsVisible           = int   (__thiscall*)(void* flight);
using FnFlightGetCount            = int   (__thiscall*)(void* flight);
using FnGroupCreateFlight         = void* (__thiscall*)(void* group, const char* name);
using FnShipOnFlightChanged       = void  (__thiscall*)(void* ship);
using FnDeselectShip              = void  (__thiscall*)(void* selMgr, void* ship);
using FnEventBusEmit              = void  (__thiscall*)(void* eventBus, const void* ev);
using FnContactBadgeUpdate        = int   (__thiscall*)(void* badge, float dt);
using FnContactBadgeRebuildShips  = void  (__thiscall*)(void* badge);
using FnContactsPanelAddBadge     = void* (__thiscall*)(void* panel, void* flight);
using FnContactsPanelTick         = void  (__thiscall*)(void* panel, float dt);
using FnFlightFindMemberByShip    = void* (__thiscall*)(void* flight, void* ship);
using FnFlightMemberSetRole       = void  (__thiscall*)(void* member, int32_t role);
using FnModuleGetOwnerShip        = void* (__thiscall*)(void* mod);
using FnWeaponToggle              = void  (__thiscall*)(void* mod);

FnFlightAddPilot        g_origFlightAddPilot        = nullptr;
FnFlightSetLeaderPilot  g_origFlightSetLeaderPilot  = nullptr;
FnFlightIsVisible       g_origFlightIsVisible       = nullptr;
FnContactBadgeUpdate    g_origContactBadgeUpdate    = nullptr;
FnContactsPanelAddBadge g_origContactsPanelAddBadge = nullptr;
FnContactsPanelTick     g_origContactsPanelTick     = nullptr;
FnFlightMemberSetRole   g_origFlightMemberSetRole   = nullptr;
FnWeaponToggle          g_origWeaponEnable          = nullptr;
FnWeaponToggle          g_origWeaponDisable         = nullptr;
ULONGLONG               g_lastContactsPanelSyncMs   = 0;
thread_local bool g_applyingRemoteFlight = false;
thread_local bool g_applyingRemoteStance = false;
uint32_t g_remoteFlightSeq = 0;

struct EngineRefPoint {
    float lastSoundTime; // +0x00
    void* parentNode;    // +0x04 (nullptr => world space)
    float pos[3];        // +0x08..+0x10
    float quat[4];       // +0x14..+0x20
};

#ifndef __INTELLISENSE__
static_assert(sizeof(EngineRefPoint) == 0x24, "EngineRefPoint must be 36 bytes");
#endif

using FnSetPause       = void         (__thiscall*)(void* thisPtr, int32_t mode);
using FnStartLevel     = void         (__thiscall*)(void* worldMgr, const char* levelName, int32_t flag);
using FnPushScreen     = void*        (__thiscall*)(void* uiStack, int32_t screenId, int32_t flag);
using FnSetState       = int          (__thiscall*)(void* fsm, int32_t state);
using FnVfsExists      = int          (__thiscall*)(void* vfs, const char* path);
using FnMainTick       = int          (__thiscall*)(void* thisPtr);
using FnGetPosition    = const float* (__thiscall*)(void* carcass);
using FnGetOrientation = const float* (__thiscall*)(void* carcass);
using FnSetPosition    = void         (__thiscall*)(void* carcass, const float* pos, int32_t flag);
using FnSetOrientation = void         (__thiscall*)(void* carcass, const float* quat, int32_t flag);
using FnDie            = void         (__thiscall*)(void* carcass);
using FnApplyDamage    = float        (__thiscall*)(void* carcass, float dmg, uint32_t a, uint32_t b, uint32_t c, uint32_t d);
using FnPushCommand    = int          (__thiscall*)(void* cmdQueuePlus4C0, const void* cmd);
using FnCmdAttackCtor  = void*        (__thiscall*)(void* cmdBuf, void* targetCarcass);
using FnCmdEscortCtor  = void*        (__thiscall*)(void* cmdBuf, void* targetCarcass);
struct EngineVec3ArrayView {
    const float* data;
    int32_t      count;
    int32_t      cap;
};

using FnCmdDockCtor        = void* (__thiscall*)(void* cmdBuf, void* targetBigShip);
using FnCmdRoundPatrolCtor = void* (__thiscall*)(void* cmdBuf, const EngineVec3ArrayView* waypoints, uint32_t param2, uint32_t param3);
using FnCmdMoveCtor    = void*        (__thiscall*)(void* cmdBuf, const float* destPos, uint32_t flags);
using FnCmdStopCtor    = void*        (__thiscall*)(void* cmdBuf, uint32_t stopFlag);
using FnCmdDtor        = void         (__thiscall*)(void* cmdBuf);
using FnHangarFindShipSlot = int32_t  (__thiscall*)(void* hangar, void* ship);
using FnHangarGetShip      = void*    (__thiscall*)(void* hangar, int32_t slotIdx);
using FnHangarLaunchShip   = int32_t  (__thiscall*)(void* hangar, int32_t slotIdx);
using FnHangarPlaceShip    = int32_t  (__thiscall*)(void* hangar, void* ship, int32_t flag);
using FnGetGameApp     = void*        (__cdecl*)();
using FnGetProjMgr     = void*        (__thiscall*)(void* gameApp);
using FnRefPtGetPos    = float*       (__thiscall*)(const void* refPt, float outPos[3]);
using FnRefPtGetOri    = float*       (__thiscall*)(const void* refPt, float outQuat[4]);
using FnSpawnShot      = int          (__thiscall*)(void* projMgr, void* refPt, const float* dir, uint32_t a2, uint32_t a3, uint32_t shotClass, uint32_t visualIdx, uint32_t a6, float damage, uint32_t shooterEntId);
using FnMissileLaunch  = void*        (__cdecl*)(const void* rocketDesc, void* ownerShip, const float* pos, const float* quat, float initSpeed, void* targetShip, uint32_t extraParam);
using FnStrCstr        = const char*  (__thiscall*)(const void* strField);
using FnLuaDoString    = int          (__cdecl*)(void* luaState, const char* code);
using FnCreateFloatMod = void*        (__thiscall*)(void* modFactory, const char* modName);
using FnComplexSpecBase = int         (__thiscall*)(void* thisSpecial, void* targetShip);
using FnSimpleSpecBase  = int         (__thiscall*)(void* thisSpecial);
using FnPilotGetShip    = void*       (__thiscall*)(void* pilot);
using FnShipGetPilot    = void*       (__thiscall*)(void* ship);
using FnSpecMapGetIter  = void*       (__thiscall*)(void* specMap, void** outIt);
using FnSpecMapNeq      = int         (__thiscall*)(void** it, void** other);
using FnSpecMapNext     = void*       (__thiscall*)(void** it);
using FnSpecMapVal      = void*       (__thiscall*)(void** it);
using FnSpecGetTypeId   = uint32_t    (__thiscall*)(void* thisSpecial);
using FnComplexSpecExec = int         (__thiscall*)(void* thisSpecial, void* targetShip);
using FnSimpleSpecExec  = void        (__thiscall*)(void* thisSpecial);
using FnShipAttachedRadarCollect = int (__thiscall*)(void* thisPtr, void* outVisibleList);
using FnMapRadarCollect          = int (__thiscall*)(void* thisPtr, void* outVisibleList);
using FnShipGetMaxRadarRange     = float(__thiscall*)(void* ship);
using FnPopScreen                = int  (__thiscall*)(void* uiStack, int32_t flag);
using FnBaseWindow2Init          = int  (__thiscall*)(void* baseWindow);
using FnSetCurrentTradeStation   = int  (__thiscall*)(void* playerTeam, void* stationCarcass);
using FnRegisterLuaGlobal        = int  (__cdecl*)(const char* name, int (__cdecl* fn)(void*));
using FnListSeek                 = void (__thiscall*)(void* listPtr, int32_t index);
using FnModuleSlotGetModule      = void*(__thiscall*)(void* slotPtr);
using FnGetModuleFactory         = void*(__cdecl*)();
using FnCreateModule             = void*(__thiscall*)(void* factory, const char* modName);
using FnShipMountModule          = int  (__thiscall*)(void* ship, void* mod, int32_t slotIdx, int32_t checkValid);
using FnShipUnmountModule        = int  (__thiscall*)(void* ship, void* mod);
using FnShipAssignPilot          = void (__thiscall*)(void* ship, void* pilot);
using FnPilotGetSideName         = const void*(__thiscall*)(void* pilot);
using FnInventoryAdd             = int  (__thiscall*)(void* inv, const char* name, int32_t count);
using FnInventoryListEraseSlot   = void (__thiscall*)(void* invList, void* slot);
using FnRefCountRelease          = void (__thiscall*)(void* refCountObj);
using FnCarcassSetName           = void (__thiscall*)(void* carcass, const char* name);
using FnXmlObjIsType             = int  (__thiscall*)(void* iface, uint32_t typeId);
using FnWidgetSetVisible         = void (__thiscall*)(void* widget, int32_t visible);
using FnSwitchBaseTab            = int  (__thiscall*)(void* tabIf, int32_t tabId);
using FnGetCurrentState          = int32_t(__thiscall*)(void* fsm);
using FnGetLocManager            = void*(__cdecl*)();
using FnEngineStrCtor            = void*(__thiscall*)(void* strBuf, const char* s);
using FnEngineStrDtor            = void (__thiscall*)(void* strBuf);
using FnEngineStrAssign          = void*(__thiscall*)(void* strBuf, const char* s);
using FnLocKeyCtor               = void*(__thiscall*)(void* keyBuf, const void* engineStr);
using FnLocKeyDtor               = void (__thiscall*)(void* keyBuf);
using FnLocMapFind               = void**(__thiscall*)(void* mapPtr, void** outIter, const void* locKey);
using FnResolveVoicePath         = void*(__stdcall*)(const char* relVoicePath);

struct NativeMapRadar {
    uint32_t vtbl0;      // +0x00
    uint32_t vtbl1;      // +0x04
    float    x;          // +0x08
    float    y;          // +0x0C
    float    z;          // +0x10
    float    radius;     // +0x14
    float    resolution; // +0x18
};
static_assert(sizeof(NativeMapRadar) == 0x1C, "NativeMapRadar must be 28 bytes");

FnSetPause        g_origSetPause        = nullptr;
FnPushScreen      g_origPushScreen      = nullptr;
FnSetState        g_origSetState        = nullptr;
FnMainTick        g_origMainTick        = nullptr;
FnApplyDamage     g_origCarcassApplyDmg = nullptr;
FnApplyDamage     g_origShipApplyDmg    = nullptr;
FnPushCommand     g_origShipPushCmd     = nullptr;
FnSpawnShot       g_origSpawnShot       = nullptr;
FnMissileLaunch   g_origMissileLaunch   = nullptr;
FnCreateFloatMod  g_origCreateFloatMod  = nullptr;
FnComplexSpecBase g_origComplexSpecBase = nullptr;
FnSimpleSpecBase  g_origSimpleSpecBase  = nullptr;
FnShipAttachedRadarCollect g_origShipAttachedRadarCollect = nullptr;
FnPopScreen                g_origPopScreen                = nullptr;
FnResolveVoicePath         g_origResolveVoicePath         = nullptr;
FnBaseWindow2Init          g_origBaseWindow2Init          = nullptr;
FnSetCurrentTradeStation   g_origSetCurrentTradeStation   = nullptr;
FnGetCurrentState          g_origGetCurrentState          = nullptr;
FnHangarLaunchShip         g_origHangarLaunchShip         = nullptr;
FnHangarPlaceShip          g_origHangarPlaceShip          = nullptr;

bool g_installed = false;
void* g_worldMgr = nullptr;
void* g_projMgr = nullptr;
void* g_uiScreenStack = nullptr;
void* g_activeBaseWindow2 = nullptr;
void* g_registeredLuaState = nullptr;
std::unordered_map<uint32_t, uint32_t> g_hostLocalIdToNetId;
std::unordered_map<void*, std::string> g_lootNameByPtr;
std::unordered_map<std::string, uint32_t> g_localPilotToNetId;
std::vector<StationStockItem> g_preTradeStationStock;
std::atomic<int32_t> g_currentPauseMode{-1};
std::atomic<bool> g_emptyArenaMapLoaded{false};
std::atomic<bool> g_matchEndDialogShown{false};
std::atomic<bool> g_returnToLobbyRequested{false};
std::atomic<ULONGLONG> g_arenaLoadStartedMs{0};
std::atomic<bool> g_coopRadarSharingActive{false};
std::atomic<bool> g_coopRadarScanLogged{false};
std::atomic<bool> g_baseHangarOpen{false};
std::atomic<bool> g_dockedAtShopStation{false};
std::atomic<bool> g_dockPromptActive{false};
std::atomic<bool> g_dockPromptSuppressedUntilExit{false};
std::atomic<int>  g_pendingDockAction{0};
ULONGLONG g_lastDockCheckMs = 0;
bool g_lobbyMenuLocPatched = false;
bool g_origPauseLocCached = false;
bool g_pauseLocAttributed = false;
std::string g_origPauseLoc[3];
bool g_autoBootEnabled = true;
bool g_introSkipped = false;
bool g_pendingAutoLoadArena = false;
bool g_autoArenaTriggered = false;
int  g_autoLoadWaitTicks = 0;
thread_local bool g_applyingRemotePause = false;
thread_local bool g_applyingRemoteOrder = false;
thread_local bool g_applyingRemoteDeath   = false;
thread_local bool g_applyingRemoteShot    = false;
thread_local bool g_applyingRemoteDock    = false;
thread_local bool g_applyingRemoteLoot    = false;
thread_local bool g_applyingRemoteSpecial = false;

constexpr uintptr_t kAddrPeekMsgBranch       = 0x00492810; // jz 0x11 at +7 (0x00492817)
constexpr uintptr_t kAddrMainTickBranch      = 0x00492857; // jz 0x40 at +7 (0x0049285E)
constexpr uintptr_t kAddrMouseCoopLoadInstr  = 0x00426C35; // 8B 3D C8 55 64 00: mov edi, [006455C8h]
constexpr uintptr_t kAddrDisclExclusiveConst = 0x006455C8; // DWORD 0x00000001 (DISCL_EXCLUSIVE)
bool g_bgPatchedPeek    = false;
bool g_bgPatchedTick    = false;
bool g_mouseCoopPatched = false;

bool ApplyNop2Patch(uintptr_t checkAddr, const uint8_t expected[9], uintptr_t nopAddr) {
    auto* chkPtr = reinterpret_cast<const uint8_t*>(checkAddr);
    if (std::memcmp(chkPtr, expected, 9) != 0) {
        MP_LOG_ERROR("Background patch signature mismatch @ 0x%08X", static_cast<uint32_t>(checkAddr));
        return false;
    }
    auto* patchPtr = reinterpret_cast<uint8_t*>(nopAddr);
    DWORD oldProt = 0;
    if (!VirtualProtect(patchPtr, 2, PAGE_EXECUTE_READWRITE, &oldProt)) {
        return false;
    }
    patchPtr[0] = 0x90;
    patchPtr[1] = 0x90;
    VirtualProtect(patchPtr, 2, oldProt, &oldProt);
    FlushInstructionCache(GetCurrentProcess(), patchPtr, 2);
    return true;
}

void RestoreJz2Patch(uintptr_t nopAddr, uint8_t relByte) {
    auto* patchPtr = reinterpret_cast<uint8_t*>(nopAddr);
    DWORD oldProt = 0;
    if (VirtualProtect(patchPtr, 2, PAGE_EXECUTE_READWRITE, &oldProt)) {
        patchPtr[0] = 0x74;
        patchPtr[1] = relByte;
        VirtualProtect(patchPtr, 2, oldProt, &oldProt);
        FlushInstructionCache(GetCurrentProcess(), patchPtr, 2);
    }
}

bool ApplyMouseCoopNonExclusivePatch() {
    static constexpr uint8_t kExpectedLoad[6] = { 0x8B, 0x3D, 0xC8, 0x55, 0x64, 0x00 };
    if (std::memcmp(reinterpret_cast<const uint8_t*>(kAddrMouseCoopLoadInstr), kExpectedLoad, 6) != 0) {
        return false;
    }
    auto* constPtr = reinterpret_cast<uint32_t*>(kAddrDisclExclusiveConst);
    if (*constPtr != 1u) {
        return false;
    }
    DWORD oldProt = 0;
    if (!VirtualProtect(constPtr, sizeof(uint32_t), PAGE_READWRITE, &oldProt)) {
        return false;
    }
    *constPtr = 2u; // DISCL_EXCLUSIVE -> DISCL_NONEXCLUSIVE
    VirtualProtect(constPtr, sizeof(uint32_t), oldProt, &oldProt);
    return true;
}

void RestoreMouseCoopPatch() {
    auto* constPtr = reinterpret_cast<uint32_t*>(kAddrDisclExclusiveConst);
    DWORD oldProt = 0;
    if (VirtualProtect(constPtr, sizeof(uint32_t), PAGE_READWRITE, &oldProt)) {
        *constPtr = 1u;
        VirtualProtect(constPtr, sizeof(uint32_t), oldProt, &oldProt);
    }
}

bool VerifyStarWolves1PE() {
    HMODULE exeMod = GetModuleHandleA(nullptr);
    if (!exeMod) return false;

    const auto* base = reinterpret_cast<const uint8_t*>(exeMod);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;

    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;

    const uintptr_t imgBase = reinterpret_cast<uintptr_t>(exeMod);
    const DWORD ts = nt->FileHeader.TimeDateStamp;
    const DWORD sz = nt->OptionalHeader.SizeOfImage;

    MP_LOG_INFO("Host PE: Base=0x%08X TS=0x%08X Size=0x%08X",
                static_cast<uint32_t>(imgBase), ts, sz);

    if (imgBase == kExpectedImgBase && ts == kSw1TimeStamp && sz == kSw1SizeOfImage) {
        return true;
    }

    MP_LOG_ERROR("Unsupported executable for StarWolvesMP (expected StarWolves.exe TS=0x%08X)", kSw1TimeStamp);
    return false;
}

void* ResolveWorldManager() {
    if (g_worldMgr) {
        return g_worldMgr;
    }
    __try {
        const auto rootPtr = *reinterpret_cast<const uintptr_t*>(kAddrGlobalRoot);
        if (!rootPtr) return nullptr;
        void* wm = *reinterpret_cast<void* const*>(rootPtr + 0x00);
        if (wm) {
            g_worldMgr = wm;
        }
        return wm;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

uintptr_t GetCarcassListHeadSEH() {
    __try {
        const uintptr_t root = *reinterpret_cast<const uintptr_t*>(kAddrGlobalRoot);
        if (!root) return 0;
        const uintptr_t sceneMgr = *reinterpret_cast<const uintptr_t*>(root + 0x18);
        if (!sceneMgr) return 0;
        const uintptr_t head = *reinterpret_cast<const uintptr_t*>(sceneMgr + 0x24);
        if (!head) return 0;
        return *reinterpret_cast<const uintptr_t*>(head + 0x08);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

bool TryStepCarcassNodeSEH(uintptr_t node, uintptr_t& outCarcass, uintptr_t& outNextNode) {
    __try {
        if (!node) return false;
        const uintptr_t itemPtr = *reinterpret_cast<const uintptr_t*>(node + 0x00);
        if (!itemPtr) return false;
        outCarcass = itemPtr - 8u;
        outNextNode = *reinterpret_cast<const uintptr_t*>(node + 0x08);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TryParseMpTag(const char* name, uint32_t& outId) {
    if (!name || name[0] != 'M' || name[1] != 'P' || name[2] != '_') {
        return false;
    }
    uint32_t val = 0;
    const char* p = name + 3;
    if (*p < '0' || *p > '9') return false;
    while (*p >= '0' && *p <= '9') {
        val = val * 10u + static_cast<uint32_t>(*p - '0');
        ++p;
    }
    if (val == 0u || (*p != '\0' && *p != '_')) {
        return false;
    }
    outId = val;
    return true;
}

bool TryReadCarcassNetIdNoBodyCheckSEH(uintptr_t carcassPtr, bool arenaOnly, uint32_t& outId) {
    __try {
        if (!carcassPtr) return false;
        const auto* base = reinterpret_cast<const uint8_t*>(carcassPtr);

        auto fnCstr = reinterpret_cast<FnStrCstr>(kAddrStrCstr);
        const char* name = fnCstr(base + 0x9C);
        uint32_t tagId = 0;
        if (TryParseMpTag(name, tagId)) {
            outId = tagId;
            return true;
        }
        if (arenaOnly) {
            return false;
        }

        const uint32_t id = *reinterpret_cast<const uint32_t*>(base + 0x94);
        if (id == 0u) return false;
        outId = id;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TryReadCarcassNetIdSEH(uintptr_t carcassPtr, bool arenaOnly, uint32_t& outId) {
    __try {
        if (!carcassPtr) return false;
        const auto* base = reinterpret_cast<const uint8_t*>(carcassPtr);
        void* physBody = *reinterpret_cast<void* const*>(base + 0x53C);
        void* odeBody  = *reinterpret_cast<void* const*>(base + 0x4C8);
        if (!physBody || !odeBody) {
            return false;
        }
        return TryReadCarcassNetIdNoBodyCheckSEH(carcassPtr, arenaOnly, outId);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool IsShipCarcassSEH(uintptr_t carcassPtr) {
    __try {
        if (!carcassPtr) return false;
        const auto* base = reinterpret_cast<const uint8_t*>(carcassPtr);
        const uintptr_t cmdQvtbl = *reinterpret_cast<const uintptr_t*>(base + 0x4C0);
        if (!cmdQvtbl) return false;
        return *reinterpret_cast<const uintptr_t*>(cmdQvtbl + 0x10) == kAddrShipPushCmd;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint32_t ReadLocalEntityIdSEH(uintptr_t carcassPtr) {
    __try {
        if (!carcassPtr) return 0u;
        return *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(carcassPtr) + 0x94);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0u;
    }
}

bool IsShipDockedSEH(void* carcass) {
    __try {
        if (!carcass) return false;
        const auto* base = reinterpret_cast<const uint8_t*>(carcass);
        return *reinterpret_cast<const uint32_t*>(base + 0x20) == 0u &&
               *reinterpret_cast<const uint32_t*>(base + 0x838) == 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void UpdateDockedShipVitalsSEH(void* carcass, float curHP, float curShield, bool hasShield) {
    __try {
        if (!carcass) return;
        auto* base = reinterpret_cast<uint8_t*>(carcass);
        if (*reinterpret_cast<const uint32_t*>(base + 0x20) != 0u) return;
        *reinterpret_cast<float*>(base + 0xD0) = curHP;
        if (hasShield && IsShipCarcassSEH(reinterpret_cast<uintptr_t>(carcass))) {
            *reinterpret_cast<float*>(base + 0xBE4) = curShield;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void* ReadBigShipHangarSEH(void* bigShip) {
    __try {
        if (!bigShip) return nullptr;
        return *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(bigShip) + 0xF5C);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void* HangarGetShipSEH(void* hangar, int32_t slotIdx) {
    __try {
        if (!hangar) return nullptr;
        auto fnGetShip = reinterpret_cast<FnHangarGetShip>(kAddrHangarGetShip);
        return fnGetShip(hangar, slotIdx);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

int32_t HangarFindShipSlotSEH(void* hangar, void* ship) {
    __try {
        if (!hangar || !ship) return -1;
        auto fnFind = reinterpret_cast<FnHangarFindShipSlot>(kAddrHangarFindShipSlot);
        return fnFind(hangar, ship);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

void ResetLaunchControllerBayLockSEH(void* hangar, bool zeroLaunchTimer) {
    __try {
        if (!hangar) return;
        void* launchCtrl = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(hangar) + 0x78);
        if (!launchCtrl) return;
        auto* lcBytes = reinterpret_cast<uint8_t*>(launchCtrl);
        *reinterpret_cast<uint32_t*>(lcBytes + 0x34) = *reinterpret_cast<const uint32_t*>(kAddrInvalidEntityId);
        if (zeroLaunchTimer) {
            *reinterpret_cast<float*>(lcBytes + 0x30) = 0.0f;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool TryReadShipStateSEH(uintptr_t carcassPtr, bool arenaOnly, LiveShipState& outState) {
    __try {
        uint32_t id = 0;
        if (!TryReadCarcassNetIdNoBodyCheckSEH(carcassPtr, arenaOnly, id)) {
            return false;
        }

        const auto* base = reinterpret_cast<const uint8_t*>(carcassPtr);
        const uint32_t bDead = *reinterpret_cast<const uint32_t*>(base + 0x20);
        const bool isShip = IsShipCarcassSEH(carcassPtr);
        void* physBody = *reinterpret_cast<void* const*>(base + 0x53C);
        void* odeBody  = *reinterpret_cast<void* const*>(base + 0x4C8);
        const uint32_t inSpace = *reinterpret_cast<const uint32_t*>(base + 0x838);
        const bool isDocked = isShip && (bDead == 0u) && (inSpace == 0u);

        if (!isDocked && (!physBody || !odeBody)) {
            return false;
        }

        const float curHP = *reinterpret_cast<const float*>(base + 0xD0);
        const float curShield = isShip ? *reinterpret_cast<const float*>(base + 0xBE4) : 0.0f;

        outState.entityId = id;
        outState.curHP = curHP;
        outState.curShield = curShield;
        outState.hasShield = isShip;
        outState.bDead = (bDead != 0u);
        outState.bDocked = isDocked;

        if (isDocked) {
            outState.pos[0] = outState.pos[1] = outState.pos[2] = 0.0f;
            outState.quat[0] = outState.quat[1] = outState.quat[2] = 0.0f;
            outState.quat[3] = 1.0f;
            return true;
        }

        auto fnPos = reinterpret_cast<FnGetPosition>(kAddrGetPosition);
        auto fnOri = reinterpret_cast<FnGetOrientation>(kAddrGetOrientation);
        const float* pos = fnPos(reinterpret_cast<void*>(carcassPtr));
        const float* ori = fnOri(reinterpret_cast<void*>(carcassPtr));
        if (!pos || !ori) return false;

        outState.pos[0] = pos[0];
        outState.pos[1] = pos[1];
        outState.pos[2] = pos[2];
        outState.quat[0] = ori[0];
        outState.quat[1] = ori[1];
        outState.quat[2] = ori[2];
        outState.quat[3] = ori[3];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TryReadShipTransformSEH(void* carcass, float outPos[3], float outQuat[4]) {
    __try {
        if (!carcass) return false;
        auto fnPos = reinterpret_cast<FnGetPosition>(kAddrGetPosition);
        auto fnOri = reinterpret_cast<FnGetOrientation>(kAddrGetOrientation);
        const float* pos = fnPos(carcass);
        const float* ori = fnOri(carcass);
        if (!pos || !ori) return false;
        outPos[0] = pos[0]; outPos[1] = pos[1]; outPos[2] = pos[2];
        if (outQuat) { outQuat[0] = ori[0]; outQuat[1] = ori[1]; outQuat[2] = ori[2]; outQuat[3] = ori[3]; }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ReadIsDeadSEH(void* carcass) {
    __try {
        if (!carcass) return true;
        return *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(carcass) + 0x20) != 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return true;
    }
}

bool KillShipNativeSEH(void* carcass) {
    __try {
        if (!carcass) return false;
        auto* base = reinterpret_cast<uint8_t*>(carcass);
        if (*reinterpret_cast<const uint32_t*>(base + 0x20) != 0u) {
            return false;
        }

        const bool isShip = IsShipCarcassSEH(reinterpret_cast<uintptr_t>(carcass));
        if (isShip) {
            *reinterpret_cast<float*>(base + 0xBE4) = 0.0f;
        }
        // Carcass::ApplyDamage clamps dmg to curHP; ensure curHP > 0 so the lethal transition executes natively.
        if (*reinterpret_cast<float*>(base + 0xD0) <= 0.0f) {
            *reinterpret_cast<float*>(base + 0xD0) = 1.0f;
        }

        if (isShip && g_origShipApplyDmg) {
            g_origShipApplyDmg(carcass, 999999.0f, 0u, 0u, 0u, 0u);
        } else if (g_origCarcassApplyDmg) {
            g_origCarcassApplyDmg(carcass, 999999.0f, 0u, 0u, 0u, 0u);
        }

        if (*reinterpret_cast<const uint32_t*>(base + 0x20) == 0u) {
            void** vtbl = *reinterpret_cast<void***>(carcass);
            *reinterpret_cast<float*>(base + 0xD0) = 0.0f;
            if (vtbl) {
                auto fnDie = reinterpret_cast<FnDie>(vtbl[27]); // +0x6C
                if (fnDie) fnDie(carcass);
            }
        }
        *reinterpret_cast<float*>(base + 0xD0) = 0.0f;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void ApplyShipTransformAndHpSEH(void* carcass, const float pos[3], const float quat[4],
                                float curHP, float curShield, bool hasShield, bool remoteDead) {
    __try {
        if (!carcass) return;
        auto* base = reinterpret_cast<uint8_t*>(carcass);
        void** vtbl = *reinterpret_cast<void***>(carcass);
        if (!vtbl) return;

        const uint32_t localDead = *reinterpret_cast<const uint32_t*>(base + 0x20);
        if (localDead != 0u) return;
        // Do not overwrite/teleport a fighter while it is docked inside the Mothership hangar.
        if (*reinterpret_cast<const uint32_t*>(base + 0x838) == 0u) return;

        void* physBody = *reinterpret_cast<void* const*>(base + 0x53C);
        void* odeBody  = *reinterpret_cast<void* const*>(base + 0x4C8);
        if (physBody && odeBody) {
            auto fnSetPos = reinterpret_cast<FnSetPosition>(vtbl[17]); // +0x44
            auto fnSetOri = reinterpret_cast<FnSetOrientation>(vtbl[18]); // +0x48
            if (fnSetPos) fnSetPos(carcass, pos, 0);
            if (fnSetOri) fnSetOri(carcass, quat, 0);
        }

        if (remoteDead) {
            MpHooks::KillShipNative(carcass);
        } else {
            *reinterpret_cast<float*>(base + 0xD0) = curHP;
            if (hasShield && IsShipCarcassSEH(reinterpret_cast<uintptr_t>(carcass))) {
                *reinterpret_cast<float*>(base + 0xBE4) = curShield;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool IsPlayerUiOrderRetAddr(uintptr_t retAddr) {
    return retAddr == kRetUiMove ||
           retAddr == kRetUiMoveToObject ||
           retAddr == kRetUiAttack ||
           retAddr == kRetUiAttackMissile ||
           retAddr == kRetUiEscort ||
           retAddr == kRetUiDock ||
           retAddr == kRetUiComeToPortal ||
           retAddr == kRetUiStop ||
           retAddr == kRetUiRoundPatrol;
}

bool IsFlightBroadcastRetAddr(uintptr_t retAddr) {
    return retAddr == kRetFlightBroadcastSkipLeader ||
           retAddr == kRetFlightBroadcastAll;
}

bool IsFleet2AllowedInternalRetAddr(uintptr_t retAddr) {
    return retAddr == kRetPlaceToHangarNotify ||
           retAddr == kRetFlightFormationMove ||
           retAddr == kRetLaunchExitMove ||
           retAddr == kRetFlightTaskSwitch ||
           retAddr == kRetFlightBroadcastSkipLeader ||
           retAddr == kRetFlightBroadcastAll ||
           retAddr == kRetWingmanForwardToLeader ||
           retAddr == kRetShipAiInternal1 ||
           retAddr == kRetShipAiInternal2 ||
           retAddr == kRetShipAiInternal3 ||
           retAddr == kRetShipAiInternal4 ||
           retAddr == kRetShipAiInternal5 ||
           retAddr == kRetShipAiInternal6 ||
           retAddr == kRetShipAiInternal7 ||
           retAddr == kRetShipCollideNotify ||
           retAddr == kRetGroupRelationNotify ||
           retAddr == kRetWeaponReact1 ||
           retAddr == kRetWeaponReact2 ||
           retAddr == kRetWeaponReact3 ||
           retAddr == kRetWeaponReact4 ||
           retAddr == kRetWeaponReact5 ||
           retAddr == kRetWeaponReact6 ||
           retAddr == kRetWingmanSplitDock;
}

bool IsClientTacticalBroadcastCmdVtbl(uint32_t vtbl) {
    return vtbl == kVtblCmdDock ||
           vtbl == kVtblCmdDockWingman ||
           vtbl == kVtblCmdComeToPortal ||
           vtbl == kVtblCmdRoundPatrol ||
           vtbl == kVtblCmdStop ||
           vtbl == kVtblCmdMove ||
           vtbl == kVtblCmdAttack ||
           vtbl == kVtblCmdAttackMissle ||
           vtbl == kVtblCmdEscort;
}

bool TryReadCarcassPosSEH(uintptr_t carcassPtr, float outPos[3]) {
    __try {
        if (!carcassPtr) return false;
        void* physBody = *reinterpret_cast<void* const*>(carcassPtr + 0x53C);
        if (!physBody) return false;
        auto fnGetPos = reinterpret_cast<FnGetPosition>(kAddrGetPosition);
        const float* p = fnGetPos(reinterpret_cast<void*>(carcassPtr));
        if (!p) return false;
        if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) {
            return false;
        }
        outPos[0] = p[0];
        outPos[1] = p[1];
        outPos[2] = p[2];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* FindPortalTargetByPosSEH(const float targetPos[3], float maxDist) {
    const float maxDistSq = maxDist * maxDist;
    uintptr_t node = GetCarcassListHeadSEH();
    void* bestPortal = nullptr;
    float bestPortalDistSq = maxDistSq;
    void* bestFallback = nullptr;
    float bestFallbackDistSq = maxDistSq;
    uint32_t guard = 0;
    while (node && guard < 4096u) {
        uintptr_t carcass = 0, nextNode = 0;
        if (!TryStepCarcassNodeSEH(node, carcass, nextNode)) break;
        bool skip = false;
        uint32_t vtbl = 0;
        __try {
            skip = (*reinterpret_cast<const uint32_t*>(carcass + 0x20) != 0u);
            vtbl = *reinterpret_cast<const uint32_t*>(carcass);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            skip = true;
        }
        if (!skip) {
            float pos[3] = { 0.0f, 0.0f, 0.0f };
            if (TryReadCarcassPosSEH(carcass, pos)) {
                const float dx = pos[0] - targetPos[0];
                const float dy = pos[1] - targetPos[1];
                const float dz = pos[2] - targetPos[2];
                const float distSq = dx * dx + dy * dy + dz * dz;
                if (distSq <= maxDistSq) {
                    if (vtbl == kVtblPortal) {
                        if (!bestPortal || distSq < bestPortalDistSq) {
                            bestPortal = reinterpret_cast<void*>(carcass);
                            bestPortalDistSq = distSq;
                        }
                    } else if (!IsShipCarcassSEH(carcass)) {
                        if (!bestFallback || distSq < bestFallbackDistSq) {
                            bestFallback = reinterpret_cast<void*>(carcass);
                            bestFallbackDistSq = distSq;
                        }
                    }
                }
            }
        }
        node = nextNode;
        ++guard;
    }
    return bestPortal ? bestPortal : bestFallback;
}

uint32_t TryReadCmdVtblSEH(const void* cmd) {
    __try {
        return cmd ? *reinterpret_cast<const uint32_t*>(cmd) : 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0u;
    }
}

void LogFilteredCmdOnce(const char* tag, uint32_t shipId, uint32_t vtbl, uintptr_t retAddr) {
    static std::mutex s_logMutex;
    static std::unordered_set<uint64_t> s_seen;
    const uint64_t key = (static_cast<uint64_t>(shipId) << 32) ^
                         (static_cast<uint64_t>(vtbl) << 16) ^
                         static_cast<uint64_t>(retAddr);
    {
        std::lock_guard<std::mutex> lock(s_logMutex);
        if (s_seen.size() >= 128u || !s_seen.insert(key).second) {
            return;
        }
    }
    MP_LOG_INFO("[%s] ship=#%u vtbl=0x%08X ret=0x%08X",
                tag, shipId, vtbl, static_cast<uint32_t>(retAddr));
}

bool TryExtractOrderSEH(void* cmdQueuePlus4C0, const void* cmd, bool arenaOnly,
                        OrderType& outType, uint32_t& outShipId, uint32_t& outTargetId,
                        float outDestPos[3], uint32_t& outMoveFlags) {
    __try {
        if (!cmdQueuePlus4C0 || !cmd) return false;
        const auto* ship = reinterpret_cast<const uint8_t*>(cmdQueuePlus4C0) - 0x4C0;
        if (!TryReadCarcassNetIdSEH(reinterpret_cast<uintptr_t>(ship), arenaOnly, outShipId)) {
            return false;
        }

        const uint32_t vtbl = *reinterpret_cast<const uint32_t*>(cmd);
        const auto* cmdBytes = reinterpret_cast<const uint8_t*>(cmd);
        if (vtbl == kVtblCmdMove) {
            outType = OrderType::Move;
            outTargetId = 0u;
            std::memcpy(outDestPos, cmdBytes + 0x08, sizeof(float) * 3);
            outMoveFlags = *reinterpret_cast<const uint32_t*>(cmdBytes + 0x14);
            return true;
        }
        if (vtbl == kVtblCmdAttack || vtbl == kVtblCmdEscort || vtbl == kVtblCmdAttackMissle) {
            const auto* target = *reinterpret_cast<const uint8_t* const*>(cmdBytes + 0x08);
            if (!target) return false;
            outType = (vtbl == kVtblCmdEscort)
                ? OrderType::Escort
                : ((vtbl == kVtblCmdAttackMissle) ? OrderType::AttackMissile : OrderType::Attack);
            outDestPos[0] = outDestPos[1] = outDestPos[2] = 0.0f;
            outMoveFlags = 0u;
            return TryReadCarcassNetIdSEH(reinterpret_cast<uintptr_t>(target), arenaOnly, outTargetId);
        }
        if (vtbl == kVtblCmdDock) {
            const auto* target = *reinterpret_cast<const uint8_t* const*>(cmdBytes + 0x08);
            if (!target) return false;
            outType = OrderType::Dock;
            outDestPos[0] = outDestPos[1] = outDestPos[2] = 0.0f;
            outMoveFlags = 0u;
            return TryReadCarcassNetIdNoBodyCheckSEH(reinterpret_cast<uintptr_t>(target), arenaOnly, outTargetId);
        }
        if (vtbl == kVtblCmdComeToPortal) {
            const auto* target = *reinterpret_cast<const uint8_t* const*>(cmdBytes + 0x08);
            if (!target) return false;
            const uint32_t targetVtbl = *reinterpret_cast<const uint32_t*>(target);
            if (targetVtbl == kVtblPortal &&
                TryReadCarcassPosSEH(reinterpret_cast<uintptr_t>(target), outDestPos)) {
                outType = OrderType::ComeToPortal;
                outTargetId = 0u;
                outMoveFlags = 0u;
                return true;
            }
            uint32_t targetId = 0u;
            if (TryReadCarcassNetIdNoBodyCheckSEH(reinterpret_cast<uintptr_t>(target), arenaOnly, targetId)) {
                outType = OrderType::Dock;
                outTargetId = targetId;
                outDestPos[0] = outDestPos[1] = outDestPos[2] = 0.0f;
                outMoveFlags = 1u;
                return true;
            }
            if (TryReadCarcassPosSEH(reinterpret_cast<uintptr_t>(target), outDestPos)) {
                outType = OrderType::ComeToPortal;
                outTargetId = 0u;
                outMoveFlags = 0u;
                return true;
            }
            return false;
        }
        if (vtbl == kVtblCmdStop) {
            outType = OrderType::Stop;
            outTargetId = 0u;
            outDestPos[0] = outDestPos[1] = outDestPos[2] = 0.0f;
            outMoveFlags = *reinterpret_cast<const uint32_t*>(cmdBytes + 0x08);
            return true;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TryExtractRoundPatrolOrderSEH(void* cmdQueuePlus4C0, const void* cmd, bool arenaOnly,
                                   MsgRoundPatrolOrder& outMsg) {
    __try {
        if (!cmdQueuePlus4C0 || !cmd) return false;
        const auto* ship = reinterpret_cast<const uint8_t*>(cmdQueuePlus4C0) - 0x4C0;
        uint32_t shipId = 0u;
        if (!TryReadCarcassNetIdSEH(reinterpret_cast<uintptr_t>(ship), arenaOnly, shipId)) {
            return false;
        }
        const uint32_t vtbl = *reinterpret_cast<const uint32_t*>(cmd);
        if (vtbl != kVtblCmdRoundPatrol) {
            return false;
        }
        const auto* cmdBytes = reinterpret_cast<const uint8_t*>(cmd);
        const float* pts = *reinterpret_cast<const float* const*>(cmdBytes + 0x08);
        const int32_t count = *reinterpret_cast<const int32_t*>(cmdBytes + 0x0C);
        if (!pts || count <= 0) {
            return false;
        }
        const uint8_t n = static_cast<uint8_t>((count > kMaxPatrolWaypoints) ? kMaxPatrolWaypoints : count);
        for (uint32_t i = 0; i < static_cast<uint32_t>(n) * 3u; ++i) {
            if (!std::isfinite(pts[i])) {
                return false;
            }
        }
        std::memset(&outMsg, 0, sizeof(outMsg));
        outMsg.hdr = { MsgType::RoundPatrolOrder, 0, kProtocolVersion };
        outMsg.shipId = shipId;
        outMsg.param2 = *reinterpret_cast<const uint32_t*>(cmdBytes + 0x18);
        outMsg.param3 = *reinterpret_cast<const uint32_t*>(cmdBytes + 0x14);
        outMsg.waypointCount = n;
        std::memcpy(outMsg.waypoints, pts, static_cast<size_t>(n) * sizeof(float) * 3u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool IsFlightLeaderSEH(void* ship) {
    __try {
        if (!ship || !IsShipCarcassSEH(reinterpret_cast<uintptr_t>(ship))) return false;
        auto fnGetFlight = reinterpret_cast<FnShipGetFlight>(kAddrShipGetFlight);
        auto fnGetLeader = reinterpret_cast<FnFlightGetLeaderShip>(kAddrFlightGetLeaderShip);
        void* flight = fnGetFlight(ship);
        if (!flight) return true; // standalone ship with no flight
        void* leader = fnGetLeader(flight);
        return (!leader || leader == ship);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return true;
    }
}

bool ExecuteRemoteOrderSEH(void* ship, OrderType orderType, void* targetShip, const float destPos[3], uint32_t moveFlags) {
    __try {
        if (!ship || !g_origShipPushCmd) return false;
        auto fnGetFlight = reinterpret_cast<FnShipGetFlight>(kAddrShipGetFlight);
        auto fnGetLeader = reinterpret_cast<FnFlightGetLeaderShip>(kAddrFlightGetLeaderShip);
        void* flight = fnGetFlight(ship);
        void* leader = flight ? fnGetLeader(flight) : nullptr;
        if (leader && leader != ship) {
            // Never push leader-level commands directly onto a wingman (would overwrite TaskWingman with TaskStand).
            ship = leader;
        }
        if (IsShipDockedSEH(ship)) return false;
        alignas(8) uint8_t cmdBuf[64] = {};
        void* cmdQueue = reinterpret_cast<uint8_t*>(ship) + 0x4C0;

        if (orderType == OrderType::Move) {
            auto ctor = reinterpret_cast<FnCmdMoveCtor>(kAddrCmdMoveCtor);
            auto dtor = reinterpret_cast<FnCmdDtor>(kAddrCmdMoveDtor);
            ctor(cmdBuf, destPos, moveFlags);
            g_origShipPushCmd(cmdQueue, cmdBuf);
            dtor(cmdBuf);
            return true;
        }
        if (orderType == OrderType::Attack && targetShip) {
            auto ctor = reinterpret_cast<FnCmdAttackCtor>(kAddrCmdAttackCtor);
            auto dtor = reinterpret_cast<FnCmdDtor>(kAddrCmdAttackDtor);
            ctor(cmdBuf, targetShip);
            g_origShipPushCmd(cmdQueue, cmdBuf);
            dtor(cmdBuf);
            return true;
        }
        if (orderType == OrderType::AttackMissile && targetShip) {
            auto ctor = reinterpret_cast<FnCmdAttackCtor>(kAddrCmdAttackMissleCtor);
            auto dtor = reinterpret_cast<FnCmdDtor>(kAddrCmdAttackMissleDtor);
            ctor(cmdBuf, targetShip);
            g_origShipPushCmd(cmdQueue, cmdBuf);
            dtor(cmdBuf);
            return true;
        }
        if (orderType == OrderType::Escort && targetShip) {
            auto ctor = reinterpret_cast<FnCmdEscortCtor>(kAddrCmdEscortCtor);
            auto dtor = reinterpret_cast<FnCmdDtor>(kAddrCmdEscortDtor);
            ctor(cmdBuf, targetShip);
            g_origShipPushCmd(cmdQueue, cmdBuf);
            dtor(cmdBuf);
            return true;
        }
        if (orderType == OrderType::Dock && targetShip) {
            const uintptr_t ctorAddr = (moveFlags == 1u) ? kAddrCmdComeToPortalCtor : kAddrCmdDockCtor;
            const uintptr_t dtorAddr = (moveFlags == 1u) ? kAddrCmdComeToPortalDtor : kAddrCmdDockDtor;
            auto ctor = reinterpret_cast<FnCmdDockCtor>(ctorAddr);
            auto dtor = reinterpret_cast<FnCmdDtor>(dtorAddr);
            ctor(cmdBuf, targetShip);
            g_origShipPushCmd(cmdQueue, cmdBuf);
            dtor(cmdBuf);
            return true;
        }
        if (orderType == OrderType::ComeToPortal) {
            if (!destPos || !std::isfinite(destPos[0]) || !std::isfinite(destPos[1]) || !std::isfinite(destPos[2])) {
                return false;
            }
            void* portalTarget = FindPortalTargetByPosSEH(destPos, 30.0f);
            if (!portalTarget) {
                return false;
            }
            auto ctor = reinterpret_cast<FnCmdDockCtor>(kAddrCmdComeToPortalCtor);
            auto dtor = reinterpret_cast<FnCmdDtor>(kAddrCmdComeToPortalDtor);
            ctor(cmdBuf, portalTarget);
            g_origShipPushCmd(cmdQueue, cmdBuf);
            dtor(cmdBuf);
            return true;
        }
        if (orderType == OrderType::Stop) {
            auto ctor = reinterpret_cast<FnCmdStopCtor>(kAddrCmdStopCtor);
            auto dtor = reinterpret_cast<FnCmdDtor>(kAddrCmdStopDtor);
            ctor(cmdBuf, moveFlags);
            g_origShipPushCmd(cmdQueue, cmdBuf);
            dtor(cmdBuf);
            return true;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ExecuteRemoteRoundPatrolSEH(void* ship, const MsgRoundPatrolOrder& msg) {
    __try {
        if (!ship || !g_origShipPushCmd) return false;
        if (msg.waypointCount == 0u || msg.waypointCount > kMaxPatrolWaypoints) return false;
        for (uint32_t i = 0; i < static_cast<uint32_t>(msg.waypointCount); ++i) {
            if (!std::isfinite(msg.waypoints[i][0]) ||
                !std::isfinite(msg.waypoints[i][1]) ||
                !std::isfinite(msg.waypoints[i][2])) {
                return false;
            }
        }
        auto fnGetFlight = reinterpret_cast<FnShipGetFlight>(kAddrShipGetFlight);
        auto fnGetLeader = reinterpret_cast<FnFlightGetLeaderShip>(kAddrFlightGetLeaderShip);
        void* flight = fnGetFlight(ship);
        void* leader = flight ? fnGetLeader(flight) : nullptr;
        if (leader && leader != ship) {
            ship = leader;
        }
        if (IsShipDockedSEH(ship)) return false;
        alignas(8) uint8_t cmdBuf[64] = {};
        void* cmdQueue = reinterpret_cast<uint8_t*>(ship) + 0x4C0;
        EngineVec3ArrayView view{
            &msg.waypoints[0][0],
            static_cast<int32_t>(msg.waypointCount),
            static_cast<int32_t>(msg.waypointCount)
        };
        auto ctor = reinterpret_cast<FnCmdRoundPatrolCtor>(kAddrCmdRoundPatrolCtor);
        auto dtor = reinterpret_cast<FnCmdDtor>(kAddrCmdRoundPatrolDtor);
        ctor(cmdBuf, &view, msg.param2, msg.param3);
        g_origShipPushCmd(cmdQueue, cmdBuf);
        dtor(cmdBuf);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TryFindMountedModuleSlotIndexSEH(void* ship, void* targetMod, uint8_t& outSlotIndex) {
    __try {
        if (!ship || !targetMod) return false;
        auto* bytes = reinterpret_cast<uint8_t*>(ship);
        auto fnSeek = reinterpret_cast<FnListSeek>(kAddrListSeek);
        auto fnSlotGetMod = reinterpret_cast<FnModuleSlotGetModule>(kAddrModuleSlotGetModule);
        const int32_t holderCount = std::clamp(*reinterpret_cast<const int32_t*>(bytes + 0xDF0), 0, 32);
        void* holdersList = bytes + 0xDE8;
        uint32_t idx = 0;
        for (int32_t hi = 0; hi < holderCount; ++hi) {
            fnSeek(holdersList, hi);
            void* hNode = *reinterpret_cast<void**>(bytes + 0xDE8 + 0x0C);
            void* holder = hNode ? *reinterpret_cast<void**>(hNode) : nullptr;
            if (!holder) continue;
            auto* hBytes = reinterpret_cast<uint8_t*>(holder);
            const int32_t slotCount = std::clamp(*reinterpret_cast<const int32_t*>(hBytes + 0x44), 0, 32);
            void* slotsList = hBytes + 0x3C;
            for (int32_t si = 0; si < slotCount; ++si) {
                fnSeek(slotsList, si);
                void* sNode = *reinterpret_cast<void**>(hBytes + 0x3C + 0x0C);
                void* slot = sNode ? *reinterpret_cast<void**>(sNode) : nullptr;
                if (!slot) continue;
                void* mod = fnSlotGetMod(slot);
                if (!mod) continue;
                if (mod == targetMod) {
                    outSlotIndex = static_cast<uint8_t>(idx);
                    return true;
                }
                ++idx;
                if (idx >= 64u) return false;
            }
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* FindMountedModuleBySlotIndexSEH(void* ship, uint8_t slotIndex) {
    __try {
        if (!ship || slotIndex >= 64u) return nullptr;
        auto* bytes = reinterpret_cast<uint8_t*>(ship);
        auto fnSeek = reinterpret_cast<FnListSeek>(kAddrListSeek);
        auto fnSlotGetMod = reinterpret_cast<FnModuleSlotGetModule>(kAddrModuleSlotGetModule);
        const int32_t holderCount = std::clamp(*reinterpret_cast<const int32_t*>(bytes + 0xDF0), 0, 32);
        void* holdersList = bytes + 0xDE8;
        uint32_t idx = 0;
        for (int32_t hi = 0; hi < holderCount; ++hi) {
            fnSeek(holdersList, hi);
            void* hNode = *reinterpret_cast<void**>(bytes + 0xDE8 + 0x0C);
            void* holder = hNode ? *reinterpret_cast<void**>(hNode) : nullptr;
            if (!holder) continue;
            auto* hBytes = reinterpret_cast<uint8_t*>(holder);
            const int32_t slotCount = std::clamp(*reinterpret_cast<const int32_t*>(hBytes + 0x44), 0, 32);
            void* slotsList = hBytes + 0x3C;
            for (int32_t si = 0; si < slotCount; ++si) {
                fnSeek(slotsList, si);
                void* sNode = *reinterpret_cast<void**>(hBytes + 0x3C + 0x0C);
                void* slot = sNode ? *reinterpret_cast<void**>(sNode) : nullptr;
                if (!slot) continue;
                void* mod = fnSlotGetMod(slot);
                if (!mod) continue;
                if (idx == slotIndex) {
                    return mod;
                }
                ++idx;
                if (idx >= 64u) return nullptr;
            }
        }
        return nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool TryReadWeaponEnabledFlagSEH(void* mod, uint32_t& outEnabled) {
    __try {
        if (!mod) return false;
        outEnabled = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(mod) + 0x9EC);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool IsWeaponToggleModuleSEH(void* mod) {
    __try {
        if (!mod) return false;
        const uintptr_t vtbl = *reinterpret_cast<const uintptr_t*>(mod);
        return vtbl != 0 && *reinterpret_cast<const uintptr_t*>(vtbl + 0x70) == kAddrWeaponEnable;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* TryGetModuleOwnerShipSEH(void* mod) {
    __try {
        if (!mod) return nullptr;
        auto fnOwner = reinterpret_cast<FnModuleGetOwnerShip>(kAddrModuleGetOwnerShip);
        return fnOwner(mod);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool TryReadFlightMemberShipIdSEH(void* member, bool arenaOnly, uint32_t& outShipId) {
    __try {
        if (!member) return false;
        auto fnGetShip = reinterpret_cast<FnFlightMemberGetShip>(kAddrFlightMemberGetShip);
        void* ship = fnGetShip(member);
        if (!ship) return false;
        return TryReadCarcassNetIdNoBodyCheckSEH(reinterpret_cast<uintptr_t>(ship), arenaOnly, outShipId);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ApplyRemoteWingRoleSEH(void* ship, int32_t role) {
    __try {
        if (!ship || !g_origFlightMemberSetRole || role < 0 || role > 3) return false;
        if (!IsShipCarcassSEH(reinterpret_cast<uintptr_t>(ship))) return false;
        auto fnGetFlight = reinterpret_cast<FnShipGetFlight>(kAddrShipGetFlight);
        auto fnFindMember = reinterpret_cast<FnFlightFindMemberByShip>(kAddrFlightFindMemberByShip);
        void* flight = fnGetFlight(ship);
        if (!flight) return false;
        void* member = fnFindMember(flight, ship);
        if (!member) return false;
        g_origFlightMemberSetRole(member, role);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ApplyRemoteWeaponToggleSEH(void* ship, uint8_t slotIndex, bool enabled) {
    __try {
        if (!ship || !g_origWeaponEnable || !g_origWeaponDisable) return false;
        if (!IsShipCarcassSEH(reinterpret_cast<uintptr_t>(ship))) return false;
        void* mod = FindMountedModuleBySlotIndexSEH(ship, slotIndex);
        if (!mod || !IsWeaponToggleModuleSEH(mod)) return false;
        if (enabled) {
            g_origWeaponEnable(mod);
        } else {
            g_origWeaponDisable(mod);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TryReadFlightMemberRoleSEH(void* member, int32_t& outRole) {
    __try {
        if (!member) return false;
        outRole = *reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(member) + 0x04);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void __fastcall Hook_FlightMemberSetRole(void* ecx, void*, int32_t role) {
    const uintptr_t retAddr = reinterpret_cast<uintptr_t>(_ReturnAddress());
    int32_t prevRole = -1;
    const bool hadPrev = TryReadFlightMemberRoleSEH(ecx, prevRole);
    g_origFlightMemberSetRole(ecx, role);
    if (g_applyingRemoteStance || retAddr != kRetUiSetRole || role < 0 || role > 3 ||
        (hadPrev && prevRole == role)) {
        return;
    }
    const bool isClient = MpSession::IsClientSyncActive();
    const bool isHost = MpSession::IsHostSyncActive();
    if (!isClient && !isHost) {
        return;
    }
    const bool arenaMode = MpSession::IsArenaModeActive();
    uint32_t shipId = 0u;
    if (!TryReadFlightMemberShipIdSEH(ecx, arenaMode, shipId)) {
        return;
    }
    const bool owned = isClient ? (!arenaMode || IsFleet2NetId(shipId)) : (!arenaMode || IsFleet1NetId(shipId));
    if (owned) {
        MpSession::OnLocalShipStanceChanged(StanceKind::WingRole, shipId, 0u, role);
    }
}

void HandleWeaponToggleHook(void* mod, bool enable) {
    uint32_t prevEnabled = 0u;
    const bool hadPrev = TryReadWeaponEnabledFlagSEH(mod, prevEnabled);
    if (enable) {
        g_origWeaponEnable(mod);
    } else {
        g_origWeaponDisable(mod);
    }
    if (g_applyingRemoteStance || !hadPrev || prevEnabled == (enable ? 1u : 0u)) {
        return;
    }
    const bool isClient = MpSession::IsClientSyncActive();
    const bool isHost = MpSession::IsHostSyncActive();
    if (!isClient && !isHost) {
        return;
    }
    void* ownerShip = TryGetModuleOwnerShipSEH(mod);
    if (!ownerShip) {
        return;
    }
    const bool arenaMode = MpSession::IsArenaModeActive();
    uint32_t shipId = 0u;
    if (!TryReadCarcassNetIdSEH(reinterpret_cast<uintptr_t>(ownerShip), arenaMode, shipId)) {
        return;
    }
    const bool owned = isClient ? (!arenaMode || IsFleet2NetId(shipId)) : (!arenaMode || IsFleet1NetId(shipId));
    if (!owned) {
        return;
    }
    uint8_t slotIdx = 0u;
    if (!TryFindMountedModuleSlotIndexSEH(ownerShip, mod, slotIdx)) {
        return;
    }
    MpSession::OnLocalShipStanceChanged(StanceKind::WeaponToggle, shipId, slotIdx, enable ? 1 : 0);
}

void __fastcall Hook_WeaponEnable(void* ecx, void*) {
    HandleWeaponToggleHook(ecx, true);
}

void __fastcall Hook_WeaponDisable(void* ecx, void*) {
    HandleWeaponToggleHook(ecx, false);
}

int RunLuaStringSEH(const char* luaCode) {
    __try {
        void* L = *reinterpret_cast<void* const*>(kAddrLuaState);
        if (!L || !luaCode) return -1;
        auto fnDoStr = reinterpret_cast<FnLuaDoString>(kAddrLuaDoString);
        return fnDoStr(L, luaCode);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -2;
    }
}

float ReadCurHpSEH(void* carcass) {
    __try {
        return carcass ? *reinterpret_cast<const float*>(reinterpret_cast<const uint8_t*>(carcass) + 0xD0) : 0.0f;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0.0f;
    }
}

constexpr const char* kPauseLocKeys[3] = {
    "#UI_HINTGAMEPAUSED",
    "#UI_HINTGAME2X",
    "#UI_HINTGAME4X",
};

bool PatchLocMapEntrySEH(const char* upperKey, const char* textCp1250);

bool ReadLocMapEntrySEH(const char* upperKey, char* outBuf, size_t outBufSize) {
    if (!outBuf || outBufSize == 0) return false;
    outBuf[0] = '\0';
    __try {
        auto fnGetLoc = reinterpret_cast<FnGetLocManager>(kAddrGetLocManager);
        void* locMgr = fnGetLoc ? fnGetLoc() : nullptr;
        if (!locMgr) return false;

        auto fnStrCtor  = reinterpret_cast<FnEngineStrCtor>(kAddrEngineStrCtor);
        auto fnStrDtor  = reinterpret_cast<FnEngineStrDtor>(kAddrEngineStrDtor);
        auto fnKeyCtor  = reinterpret_cast<FnLocKeyCtor>(kAddrLocKeyCtor);
        auto fnKeyDtor  = reinterpret_cast<FnLocKeyDtor>(kAddrLocKeyDtor);
        auto fnMapFind  = reinterpret_cast<FnLocMapFind>(kAddrLocMapFind);

        alignas(8) uint8_t keyStrBuf[0x24] = {};
        void* internKey = nullptr;
        fnStrCtor(keyStrBuf, upperKey);
        fnKeyCtor(&internKey, keyStrBuf);

        void* mapPtr = reinterpret_cast<uint8_t*>(locMgr) + 0x34;
        void* endNode = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(locMgr) + 0x3C);
        void* iter = nullptr;
        fnMapFind(mapPtr, &iter, &internKey);

        fnKeyDtor(&internKey);
        fnStrDtor(keyStrBuf);

        if (!iter || iter == endNode) {
            return false;
        }

        const char* val = *reinterpret_cast<const char* const*>(reinterpret_cast<const uint8_t*>(iter) + 0x0C + 0x1C);
        if (!val || !val[0]) {
            return false;
        }
        std::strncpy(outBuf, val, outBufSize - 1);
        outBuf[outBufSize - 1] = '\0';
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        outBuf[0] = '\0';
        return false;
    }
}

bool CacheOriginalPauseHudLabels() {
    if (g_origPauseLocCached) return true;
    char buf[256] = {};
    if (!ReadLocMapEntrySEH(kPauseLocKeys[0], buf, sizeof(buf))) {
        return false;
    }
    g_origPauseLoc[0] = buf;
    for (size_t i = 1; i < 3; ++i) {
        if (ReadLocMapEntrySEH(kPauseLocKeys[i], buf, sizeof(buf))) {
            g_origPauseLoc[i] = buf;
        }
    }
    g_origPauseLocCached = true;
    return true;
}

void UpdatePauseHudAttribution(const char* actorUtf8) {
    if (!actorUtf8 || !actorUtf8[0]) return;
    if (!CacheOriginalPauseHudLabels()) return;
    const std::string actorCp = Utf8ToCp1250(actorUtf8);
    for (size_t i = 0; i < 3; ++i) {
        if (g_origPauseLoc[i].empty()) continue;
        const std::string updated = g_origPauseLoc[i] + " (" + actorCp + ")";
        PatchLocMapEntrySEH(kPauseLocKeys[i], updated.c_str());
    }
    g_pauseLocAttributed = true;
}

void __fastcall Hook_SetPause(void* ecx, void*, int32_t mode) {
    g_worldMgr = ecx;
    if (lobby::ShouldIgnoreScreenPause()) {
        return;
    }
    if (g_applyingRemotePause) {
        g_currentPauseMode.store(mode, std::memory_order_release);
        g_origSetPause(ecx, mode);
        return;
    }
    if (mode == g_currentPauseMode.load(std::memory_order_acquire)) {
        g_origSetPause(ecx, mode);
        return;
    }

    int32_t targetMode = mode;
    std::string actor;
    if (!MpSession::OnLocalPauseRequested(mode, targetMode, actor)) {
        return;
    }
    if (!actor.empty()) {
        UpdatePauseHudAttribution(actor.c_str());
    } else {
        MpHooks::RestorePauseHudLabels();
    }
    g_currentPauseMode.store(targetMode, std::memory_order_release);
    g_origSetPause(ecx, targetMode);
}

void EnforceArenaNoCampaignUiFlagSEH() {
    __try {
        void* wm = ResolveWorldManager();
        if (!wm) return;
        // Keep Hangar enabled (0) so 'B' key and HUD Hangar button work in MP.
        *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(wm) + 0x1B4) = 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}


void* FindCarcassByExactNameSEH(const char* targetName) {
    if (!targetName || !targetName[0]) return nullptr;
    uintptr_t node = GetCarcassListHeadSEH();
    uint32_t guard = 0;
    while (node && guard < 4096u) {
        uintptr_t carcass = 0, nextNode = 0;
        if (!TryStepCarcassNodeSEH(node, carcass, nextNode)) break;
        __try {
            if (carcass) {
                auto fnCstr = reinterpret_cast<FnStrCstr>(kAddrStrCstr);
                const char* name = fnCstr(reinterpret_cast<const uint8_t*>(carcass) + 0x9C);
                if (name && std::strcmp(name, targetName) == 0) {
                    return reinterpret_cast<void*>(carcass);
                }
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
        node = nextNode;
        ++guard;
    }
    return nullptr;
}

void* FindCarcassByNetIdNoBodyCheckSEH(uint32_t targetNetId) {
    if (targetNetId == 0u) return nullptr;
    uintptr_t node = GetCarcassListHeadSEH();
    uint32_t guard = 0;
    while (node && guard < 4096u) {
        uintptr_t carcass = 0, nextNode = 0;
        if (!TryStepCarcassNodeSEH(node, carcass, nextNode)) break;
        uint32_t id = 0;
        if (TryReadCarcassNetIdNoBodyCheckSEH(carcass, true, id) && id == targetNetId) {
            return reinterpret_cast<void*>(carcass);
        }
        node = nextNode;
        ++guard;
    }
    return nullptr;
}

void SetWidgetVisibleSEH(void* widget, int32_t visible) {
    __try {
        if (!widget) return;
        void** vtbl = *reinterpret_cast<void***>(widget);
        if (!vtbl || !vtbl[11]) return; // +0x2C
        reinterpret_cast<FnWidgetSetVisible>(vtbl[11])(widget, visible);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SwitchBaseWindowTabSEH(void* baseWin, int32_t tabId) {
    __try {
        if (!baseWin) return;
        void* tabIf = reinterpret_cast<uint8_t*>(baseWin) + 0x44;
        void** vtbl = *reinterpret_cast<void***>(tabIf);
        if (!vtbl || !vtbl[1]) return; // +0x04
        reinterpret_cast<FnSwitchBaseTab>(vtbl[1])(tabIf, tabId);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

int32_t ReadTopScreenIdSEH(void* uiStack) {
    __try {
        if (!uiStack) return -1;
        void* topNode = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(uiStack) + 0x04);
        if (!topNode) return -1;
        void* screenPtr = *reinterpret_cast<void* const*>(topNode);
        if (!screenPtr) return -1;
        return *reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(screenPtr) + 0x24);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

int __cdecl LuaCb_DockShopYes(void*) {
    g_pendingDockAction.store(1, std::memory_order_release);
    return 0;
}

int __cdecl LuaCb_DockShopNo(void*) {
    g_pendingDockAction.store(2, std::memory_order_release);
    return 0;
}

int __cdecl LuaCb_ReturnToLobby(void*) {
    g_returnToLobbyRequested.store(true, std::memory_order_release);
    return 0;
}

void EnsureDockLuaCallbacksRegisteredSEH() {
    __try {
        void* L = *reinterpret_cast<void* const*>(kAddrLuaState);
        if (!L || L == g_registeredLuaState) return;
        auto fnReg = reinterpret_cast<FnRegisterLuaGlobal>(kAddrRegisterLuaGlobal);
        fnReg("MP_NativeDockYes", &LuaCb_DockShopYes);
        fnReg("MP_NativeDockNo", &LuaCb_DockShopNo);
        if (!g_autoBootEnabled) fnReg("MP_ReturnToLobby", &LuaCb_ReturnToLobby);
        g_registeredLuaState = L;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void* __fastcall Hook_PushScreen(void* ecx, void*, int32_t screenId, int32_t flag) {
    g_uiScreenStack = ecx;
    if (g_emptyArenaMapLoaded.load(std::memory_order_acquire) && screenId == kScreenIdBaseHangar) {
        g_baseHangarOpen.store(true, std::memory_order_release);
        if (g_dockedAtShopStation.load(std::memory_order_acquire)) {
            MpHooks::SnapshotStationStock();
        }
    }
    return g_origPushScreen(ecx, screenId, flag);
}

int __fastcall Hook_PopScreen(void* ecx, void*, int32_t flag) {
    g_uiScreenStack = ecx;
    const int32_t topScreenId = ReadTopScreenIdSEH(ecx);
    const int ret = g_origPopScreen(ecx, flag);
    if (g_emptyArenaMapLoaded.load(std::memory_order_acquire) && topScreenId == kScreenIdBaseHangar) {
        g_baseHangarOpen.store(false, std::memory_order_release);
        const bool wasDockedAtShop = g_dockedAtShopStation.exchange(false, std::memory_order_acq_rel);
        g_activeBaseWindow2 = nullptr;
        MpSession::OnLocalHangarClosed(wasDockedAtShop);
    }
    return ret;
}

int __fastcall Hook_BaseWindow2Init(void* ecx, void*) {
    const int ret = g_origBaseWindow2Init(ecx);
    g_activeBaseWindow2 = ecx;
    if (g_emptyArenaMapLoaded.load(std::memory_order_acquire)) {
        auto* bytes = reinterpret_cast<uint8_t*>(ecx);
        void* btTabShop        = *reinterpret_cast<void**>(bytes + 0xD4);
        void* btTabBlackMarket = *reinterpret_cast<void**>(bytes + 0xD8);
        void* pWinBut          = *reinterpret_cast<void**>(bytes + 0xDC);
        void* bWinNext         = *reinterpret_cast<void**>(bytes + 0xE0);
        void* bWinPrev         = *reinterpret_cast<void**>(bytes + 0xE4);

        // Missions, Black Market, and Campaign navigation must remain hidden in MP.
        SetWidgetVisibleSEH(btTabBlackMarket, 0);
        SetWidgetVisibleSEH(pWinBut, 0);
        SetWidgetVisibleSEH(bWinNext, 0);
        SetWidgetVisibleSEH(bWinPrev, 0);

        const bool showShop = g_dockedAtShopStation.load(std::memory_order_acquire) &&
                              (FindCarcassByExactNameSEH("MP_SHOP_STATION") != nullptr);
        SetWidgetVisibleSEH(btTabShop, showShop ? 1 : 0);
    }
    return ret;
}

int __fastcall Hook_SetCurrentTradeStation(void* ecx, void*, void* stationCarcass) {
    if (g_emptyArenaMapLoaded.load(std::memory_order_acquire) &&
        g_dockedAtShopStation.load(std::memory_order_acquire)) {
        void* shop = FindCarcassByExactNameSEH("MP_SHOP_STATION");
        if (shop) {
            stationCarcass = shop;
        }
    }
    return g_origSetCurrentTradeStation(ecx, stationCarcass);
}

int32_t __fastcall Hook_GetCurrentState(void* ecx, void*) {
    if (g_emptyArenaMapLoaded.load(std::memory_order_acquire) &&
        g_dockedAtShopStation.load(std::memory_order_acquire)) {
        const uintptr_t retAddr = reinterpret_cast<uintptr_t>(_ReturnAddress());
        // Unlock Mothership mount/unmount, slot editing, and keep "Stocznia" tab active
        // across Info / Buy / Sell popups (0x00527B87 = BaseWindow2::OnActivate) while docked at Bastion-7.
        if (retAddr == 0x00508944u ||
            retAddr == 0x00513B5Au ||
            retAddr == 0x00518EF6u ||
            retAddr == 0x00519334u ||
            retAddr == 0x00527B87u ||
            retAddr == 0x005281E8u) {
            return 6; // StateInterMission (!= 5)
        }
    }
    return g_origGetCurrentState(ecx);
}

int32_t __fastcall Hook_HangarPlaceShip(void* ecx, void*, void* fighterShip, int32_t flag) {
    if (!g_applyingRemoteDock && fighterShip) {
        const bool arenaMode = MpSession::IsArenaModeActive();
        uint32_t shipNetId = 0u;
        const bool hasNetId = TryReadCarcassNetIdNoBodyCheckSEH(
            reinterpret_cast<uintptr_t>(fighterShip), arenaMode, shipNetId);

        if (MpSession::IsClientSyncActive()) {
            // Client must not autonomously complete docking before Host;
            // Host streams bDocked = true and Client docks deterministically via ForceDockShipNative.
            if (!arenaMode || (hasNetId && shipNetId != 0u)) {
                return 0;
            }
        } else if (MpSession::IsHostSyncActive() && arenaMode && hasNetId && IsFleet2NetId(shipNetId)) {
            // Engine physical dock completion (0x004C7D47) hardcodes Player 1's PLAYER_MOTHERSHIP hangar.
            // Redirect Fleet 2 fighters into Player 2's Mothership (#2001) hangar instead.
            void* p2Base = FindCarcassByNetIdNoBodyCheckSEH(2001u);
            void* p2Hangar = ReadBigShipHangarSEH(p2Base);
            if (p2Hangar) {
                ecx = p2Hangar;
                MP_LOG_INFO("[DOCK] Host placed Fleet2 ship #%u into Mothership #2001 hangar", shipNetId);
            }
        }
    }
    return g_origHangarPlaceShip(ecx, fighterShip, flag);
}

int32_t __fastcall Hook_HangarLaunchShip(void* ecx, void*, int32_t slotIdx) {
    if (!g_applyingRemoteDock && MpSession::IsClientSyncActive()) {
        const bool arenaMode = MpSession::IsArenaModeActive();
        void* ship = HangarGetShipSEH(ecx, slotIdx);
        uint32_t shipNetId = 0u;
        const bool hasNetId = ship && TryReadCarcassNetIdNoBodyCheckSEH(
            reinterpret_cast<uintptr_t>(ship), arenaMode, shipNetId);
        if (hasNetId && (!arenaMode || IsFleet2NetId(shipNetId))) {
            const float zero[3] = { 0.0f, 0.0f, 0.0f };
            MpSession::OnLocalClientOrder(
                OrderType::Undock, shipNetId, IsFleet2NetId(shipNetId) ? 2001u : 1001u, zero, 0u);
            return 1;
        }
    }
    return g_origHangarLaunchShip(ecx, slotIdx);
}

bool PatchLocMapEntrySEH(const char* upperKey, const char* textCp1250) {
    __try {
        auto fnGetLoc = reinterpret_cast<FnGetLocManager>(kAddrGetLocManager);
        void* locMgr = fnGetLoc ? fnGetLoc() : nullptr;
        if (!locMgr) return false;

        auto fnStrCtor   = reinterpret_cast<FnEngineStrCtor>(kAddrEngineStrCtor);
        auto fnStrDtor   = reinterpret_cast<FnEngineStrDtor>(kAddrEngineStrDtor);
        auto fnStrAssign = reinterpret_cast<FnEngineStrAssign>(kAddrEngineStrAssign);
        auto fnKeyCtor   = reinterpret_cast<FnLocKeyCtor>(kAddrLocKeyCtor);
        auto fnKeyDtor   = reinterpret_cast<FnLocKeyDtor>(kAddrLocKeyDtor);
        auto fnMapFind   = reinterpret_cast<FnLocMapFind>(kAddrLocMapFind);

        alignas(8) uint8_t keyStrBuf[0x24] = {};
        void* internKey = nullptr;
        fnStrCtor(keyStrBuf, upperKey);
        fnKeyCtor(&internKey, keyStrBuf);

        void* mapPtr = reinterpret_cast<uint8_t*>(locMgr) + 0x34;
        void* endNode = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(locMgr) + 0x3C);
        void* iter = nullptr;
        fnMapFind(mapPtr, &iter, &internKey);

        fnKeyDtor(&internKey);
        fnStrDtor(keyStrBuf);

        if (!iter || iter == endNode) {
            return false;
        }

        void* valStr = reinterpret_cast<uint8_t*>(iter) + 0x0C;
        fnStrAssign(valStr, textCp1250);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool PatchLocMapEntry(const char* upperKey, const char* polishUtf8, const char* englishFallback) {
    const std::string text = Utf8ToCp1250(lobby::IsPolish() ? polishUtf8 : englishFallback);
    return PatchLocMapEntrySEH(upperKey, text.c_str());
}

void EnsureLobbyMenuLocPatched() {
    if (g_lobbyMenuLocPatched) return;
    lobby::DetectLanguage();
    const bool ok1 = PatchLocMapEntry("#UI_QUITTOMENU", "Wyjdź do lobby", "Quit to lobby");
    const bool ok2 = PatchLocMapEntry("#UI_QUITTOMENUHINT", "Wyjdź do lobby multiplayer", "Quit to multiplayer lobby");
    const bool ok3 = PatchLocMapEntry("#UI_DIALOGRETTOMAINMENU", "Wrócić do lobby?", "Return to lobby?");
    if (ok1 || ok2 || ok3) {
        g_lobbyMenuLocPatched = true;
        MP_LOG_INFO("[UI] Patched InGameMenu Quit-to-Lobby labels (menu=%d hint=%d dlg=%d)",
                    ok1 ? 1 : 0, ok2 ? 1 : 0, ok3 ? 1 : 0);
    }
}

int __fastcall Hook_SetState(void* ecx, void*, int32_t state) {
    if (ecx && !g_worldMgr) {
        g_worldMgr = reinterpret_cast<uint8_t*>(ecx) - 0x11C;
    }
    if (state == kStateLoadLevel) {
        MpHooks::ResetDockingStationState();
        g_registeredLuaState = nullptr;
    }
    if (g_matchEndDialogShown.load(std::memory_order_acquire) &&
        MpSession::IsHeadlessMatchEnded() &&
        state != kStateLoadLevel) {
        MP_LOG_INFO("[MATCH] Mission exit triggered (state=%d) — returning to MP Launcher", state);
        MpSession::FlushHeadlessResult();
        Logger::Shutdown();
        ExitProcess(0);
    }
    if (g_emptyArenaMapLoaded.load(std::memory_order_acquire) &&
        g_autoArenaTriggered &&
        state == kStateMainMenu &&
        MpSession::IsHeadlessMatch()) {
        MP_LOG_INFO("[MATCH] Quit to Lobby triggered — returning to MP Launcher");
        MpSession::FlushHeadlessResult();
        Logger::Shutdown();
        ExitProcess(0);
    }
    if (state == kStateIntroVideos && g_autoBootEnabled && !g_introSkipped) {
        g_introSkipped = true;
        MP_LOG_INFO("[BOOT] Skipping intro videos -> MainMenu");
        state = kStateMainMenu;
    }
    if (state == kStateMainMenu) {
        lobby::CloseMissionChatIfOpen();
        g_baseHangarOpen.store(false, std::memory_order_release);
        g_dockedAtShopStation.store(false, std::memory_order_release);
        g_dockPromptActive.store(false, std::memory_order_release);
        g_dockPromptSuppressedUntilExit.store(false, std::memory_order_release);
        g_activeBaseWindow2 = nullptr;
        g_matchEndDialogShown.store(false, std::memory_order_release);
        g_pendingDockAction.store(0, std::memory_order_release);
        MpHooks::RestorePauseHudLabels();
    }
    if (state == kStateMainMenu && !g_autoBootEnabled && g_emptyArenaMapLoaded.load(std::memory_order_acquire)) {
        MpSession::LeaveMatch();
        lobby::ReopenAfterMatch();
    }
    if (state == kStateMainMenu || state == kStateLoadLevel) {
        MpHooks::CleanupStaleLevelEffects();
    }
    const int ret = g_origSetState(ecx, state);
    if (state == kStateMainMenu && !g_autoBootEnabled) {
        g_emptyArenaMapLoaded.store(false, std::memory_order_release);
        g_pendingAutoLoadArena = false;
    }
    if (state == kStateMainMenu && g_autoBootEnabled && !g_autoArenaTriggered &&
        !MpSession::IsHeadlessMatchEnded()) {
        g_pendingAutoLoadArena = true;
        g_autoLoadWaitTicks = 0;
    }
    return ret;
}

int __fastcall Hook_MainTick(void* ecx, void*) {
    FleetTransfer::TickSpike1Hotkeys();
    EscapePodHooks::Tick();
    CampaignHooks::Tick();
    lobby::Tick();
    const bool matchAborted = MpSession::ConsumeMatchAborted();
    const bool matchClosed = g_returnToLobbyRequested.exchange(false, std::memory_order_acq_rel);
    if ((matchAborted || matchClosed) && !g_autoBootEnabled &&
        g_emptyArenaMapLoaded.load(std::memory_order_acquire)) {
        lobby::CloseMissionChatIfOpen();
        if (void* worldManager = ResolveWorldManager()) {
            Hook_SetState(static_cast<uint8_t*>(worldManager) + 0x11C, nullptr, kStateMainMenu);
        }
    }
    if (g_pendingAutoLoadArena) {
        if (++g_autoLoadWaitTicks >= 3) {
            g_pendingAutoLoadArena = false;
            g_autoArenaTriggered = true;
            MpHooks::LoadEmptyArenaLevel();
        }
    }
    if (g_emptyArenaMapLoaded.load(std::memory_order_acquire)) {
        EnforceArenaNoCampaignUiFlagSEH();
        EnsureDockLuaCallbacksRegisteredSEH();
        EnsureLobbyMenuLocPatched();

        const int dockAct = g_pendingDockAction.exchange(0, std::memory_order_acq_rel);
        if (dockAct == 1) {
            g_dockPromptActive.store(false, std::memory_order_release);
            g_dockPromptSuppressedUntilExit.store(true, std::memory_order_release);
            if (g_uiScreenStack && g_origPushScreen &&
                FindCarcassByExactNameSEH("MP_SHOP_STATION") != nullptr &&
                !g_baseHangarOpen.load(std::memory_order_acquire)) {
                g_dockedAtShopStation.store(true, std::memory_order_release);
                g_baseHangarOpen.store(true, std::memory_order_release);
                MpHooks::SnapshotStationStock();
                g_origPushScreen(g_uiScreenStack, kScreenIdBaseHangar, 0);
                if (g_activeBaseWindow2) {
                    SwitchBaseWindowTabSEH(g_activeBaseWindow2, 2);
                }
            }
        } else if (dockAct == 2) {
            g_dockPromptActive.store(false, std::memory_order_release);
            g_dockPromptSuppressedUntilExit.store(true, std::memory_order_release);
        }

        const ULONGLONG nowMs = GetTickCount64();
        if (nowMs - g_lastDockCheckMs >= 250u) {
            g_lastDockCheckMs = nowMs;
            if (MpSession::IsArenaModeActive() &&
                !g_matchEndDialogShown.load(std::memory_order_acquire) &&
                !g_baseHangarOpen.load(std::memory_order_acquire) &&
                !g_dockPromptActive.load(std::memory_order_acquire)) {
                const uint32_t myBaseId = MpSession::IsHostSyncActive()
                    ? 1001u
                    : (MpSession::IsClientSyncActive() ? 2001u : 0u);
                if (myBaseId != 0u && FindCarcassByExactNameSEH("MP_SHOP_STATION") != nullptr) {
                    void* myBase = FindCarcassByNetIdNoBodyCheckSEH(myBaseId);
                    if (myBase && !ReadIsDeadSEH(myBase)) {
                        float pos[3] = {};
                        float quat[4] = {};
                        if (TryReadShipTransformSEH(myBase, pos, quat)) {
                            const float dx = pos[0] - kTradeStationPos[0];
                            const float dy = pos[1] - kTradeStationPos[1];
                            const float dz = pos[2] - kTradeStationPos[2];
                            const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
                            if (dist >= kTradeDockResetRadius) {
                                g_dockPromptSuppressedUntilExit.store(false, std::memory_order_release);
                            } else if (dist <= kTradeDockTriggerRadius &&
                                       !g_dockPromptSuppressedUntilExit.load(std::memory_order_acquire)) {
                                g_dockPromptActive.store(true, std::memory_order_release);
                                g_dockPromptSuppressedUntilExit.store(true, std::memory_order_release);
                                static constexpr const char* kDockPromptLuaUtf8 =
                                    "if ShowMsgBox and MP_OnDockShopYes and MP_OnDockShopNo then\n"
                                    "  ShowMsgBox(\"STACJA HANDLOWA BASTION-7\", "
                                    "\"Statek-Baza zbliżył się do Stacji Handlowej Bastion-7.|"
                                    "Czy chcesz zadokować i otworzyć sklep stacji?\", "
                                    "MP_OnDockShopYes, MP_OnDockShopNo)\n"
                                    "end\n";
                                const std::string luaCp1250 = Utf8ToCp1250(kDockPromptLuaUtf8);
                                if (RunLuaStringSEH(luaCp1250.c_str()) != 0) {
                                    g_dockPromptActive.store(false, std::memory_order_release);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    MpSession::TickOnGameThread();
    return g_origMainTick(ecx);
}

float ApplyDamageWithSync(FnApplyDamage origFn, void* ecx, float dmg, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    if (!g_applyingRemoteDeath && MpSession::ShouldSuppressClientDamage()) {
        return ReadCurHpSEH(ecx);
    }
    if (!g_applyingRemoteDeath && MpSession::IsHostSyncActive()) {
        const bool wasDead = ReadIsDeadSEH(ecx);
        uint32_t netId = 0;
        const bool hasId = TryReadCarcassNetIdNoBodyCheckSEH(
            reinterpret_cast<uintptr_t>(ecx), MpSession::IsArenaModeActive(), netId);
        const float retHp = origFn(ecx, dmg, a, b, c, d);
        if (hasId && !wasDead && (retHp <= 0.0f || ReadIsDeadSEH(ecx))) {
            MpSession::OnHostShipDestroyed(netId);
        }
        return retHp;
    }
    return origFn(ecx, dmg, a, b, c, d);
}

float __fastcall Hook_CarcassApplyDamage(void* ecx, void*, float dmg, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    if (EscapePodHooks::ShouldBlockCarcassDamage(ecx, dmg)) {
        return ReadCurHpSEH(ecx);
    }
    return ApplyDamageWithSync(g_origCarcassApplyDmg, ecx, dmg, a, b, c, d);
}

float __fastcall Hook_ShipApplyDamage(void* ecx, void*, float dmg, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    return ApplyDamageWithSync(g_origShipApplyDmg, ecx, dmg, a, b, c, d);
}

bool TryRemapVariantBVoicePathSEH(const char* relVoicePath, char outBuf[260]) {
    __try {
        if (!relVoicePath || _strnicmp(relVoicePath, "MP_", 3) != 0) {
            return false;
        }
        const char* sep = nullptr;
        for (size_t i = 3; i < 64u && relVoicePath[i] != '\0'; ++i) {
            if (relVoicePath[i] == '\\' || relVoicePath[i] == '/') {
                sep = relVoicePath + i;
                break;
            }
        }
        if (!sep) return false;
        const size_t dirLen = static_cast<size_t>(sep - relVoicePath);
        if (dirLen < 6u || _strnicmp(sep - 2, "_B", 2) != 0) {
            return false;
        }
        const size_t baseLen = dirLen - 5u; // strip "MP_" prefix and "_B" suffix
        if (baseLen == 0u || baseLen > 32u) return false;
        const char* filePart = sep + 1;
        if (_strnicmp(filePart, relVoicePath, dirLen) != 0 || filePart[dirLen] != '_') {
            return false;
        }
        const char* rest = filePart + dirLen; // starts with '_'
        char baseName[40] = {};
        std::memcpy(baseName, relVoicePath + 3, baseLen);
        baseName[baseLen] = '\0';
        const int written = std::snprintf(outBuf, 260, "%s\\%s%s",
                                          baseName, baseName, rest);
        return (written > 0 && written < 260);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* __stdcall Hook_ResolveVoicePath(const char* relVoicePath) {
    char remapped[260] = {};
    if (TryRemapVariantBVoicePathSEH(relVoicePath, remapped)) {
        return g_origResolveVoicePath(remapped);
    }
    return g_origResolveVoicePath(relVoicePath);
}

int __fastcall Hook_ShipPushCommand(void* ecx, void*, const void* cmd) {
    if (!g_applyingRemoteOrder) {
        const uintptr_t retAddr = reinterpret_cast<uintptr_t>(_ReturnAddress());
        const bool arenaMode = MpSession::IsArenaModeActive();
        const uint32_t cmdVtbl = TryReadCmdVtblSEH(cmd);
        const uintptr_t ecxAddr = reinterpret_cast<uintptr_t>(ecx);
        uint32_t rawShipId = 0u;
        const bool hasRawShipId = (ecxAddr >= 0x4C0u) &&
            TryReadCarcassNetIdNoBodyCheckSEH(ecxAddr - 0x4C0u, arenaMode, rawShipId);

        if (MpSession::IsClientSyncActive()) {
            if (retAddr == kRetPlaceToHangarNotify) {
                return g_origShipPushCmd(ecx, cmd);
            }
            if (retAddr == kRetLaunchExitMove || retAddr == kRetFlightFormationMove) {
                return 1; // suppress internal LaunchController exit Move & local formation Move on Client
            }
            if (arenaMode && hasRawShipId && (IsFleet1NetId(rawShipId) || IsPirateWaveNetId(rawShipId))) {
                return 1; // suppress ALL Client local AI (extracted or not) on Host's Fleet 1 and Pirate waves
            }
            if (!arenaMode || (hasRawShipId && IsFleet2NetId(rawShipId))) {
                if (IsPlayerUiOrderRetAddr(retAddr)) {
                    if (cmdVtbl == kVtblCmdRoundPatrol) {
                        MsgRoundPatrolOrder patrolMsg{};
                        if (TryExtractRoundPatrolOrderSEH(ecx, cmd, arenaMode, patrolMsg)) {
                            MpSession::OnLocalClientRoundPatrol(patrolMsg);
                            return 1;
                        }
                        LogFilteredCmdOnce("ORDER-CLIENT-UNHANDLED", rawShipId, cmdVtbl, retAddr);
                        return 1;
                    }
                    OrderType type{};
                    uint32_t shipId = 0, targetId = 0, moveFlags = 0;
                    float destPos[3] = { 0.0f, 0.0f, 0.0f };
                    if (TryExtractOrderSEH(ecx, cmd, arenaMode, type, shipId, targetId, destPos, moveFlags)) {
                        MpSession::OnLocalClientOrder(type, shipId, targetId, destPos, moveFlags);
                        if (type == OrderType::Stop || type == OrderType::Dock) {
                            return g_origShipPushCmd(ecx, cmd);
                        }
                        return 1;
                    }
                    LogFilteredCmdOnce("ORDER-CLIENT-UNHANDLED", rawShipId, cmdVtbl, retAddr);
                    return 1;
                }
                if (retAddr == kRetFlightTaskSwitch) {
                    return g_origShipPushCmd(ecx, cmd);
                }
                if (IsFlightBroadcastRetAddr(retAddr) && IsClientTacticalBroadcastCmdVtbl(cmdVtbl)) {
                    return g_origShipPushCmd(ecx, cmd);
                }
                if (retAddr == kRetWingmanSplitDock && cmdVtbl == kVtblCmdDock) {
                    return g_origShipPushCmd(ecx, cmd);
                }
                LogFilteredCmdOnce("AI-BLOCK-CLIENT", rawShipId, cmdVtbl, retAddr);
                return 1; // suppress Client local AI / non-UI commands so Client never sends fake orders or drifts
            }
        } else if (MpSession::IsHostSyncActive()) {
            if (arenaMode && hasRawShipId && IsFleet2NetId(rawShipId)) {
                bool allowFleet2Internal =
                    (retAddr == kRetPlaceToHangarNotify) ||
                    (retAddr == kRetFlightTaskSwitch);
                if (!allowFleet2Internal && rawShipId != 2001u) {
                    allowFleet2Internal =
                        IsFleet2AllowedInternalRetAddr(retAddr) ||
                        ((cmdVtbl == kVtblCmdDock || cmdVtbl == kVtblCmdDockWingman || cmdVtbl == kVtblCmdComeToPortal) &&
                         !IsPlayerUiOrderRetAddr(retAddr));
                }
                if (!allowFleet2Internal) {
                    LogFilteredCmdOnce("AI-BLOCK-HOST-F2", rawShipId, cmdVtbl, retAddr);
                    return 1; // shield #2001 Mothership and #2002..#2007 fighters from Host aGrp autonomous AI
                }
            }
            MsgRoundPatrolOrder patrolMsg{};
            const bool extractedPatrol = (cmdVtbl == kVtblCmdRoundPatrol) &&
                TryExtractRoundPatrolOrderSEH(ecx, cmd, arenaMode, patrolMsg);
            OrderType type{};
            uint32_t shipId = 0, targetId = 0, moveFlags = 0;
            float destPos[3] = { 0.0f, 0.0f, 0.0f };
            const bool extracted = !extractedPatrol &&
                TryExtractOrderSEH(ecx, cmd, arenaMode, type, shipId, targetId, destPos, moveFlags);
            const int ret = g_origShipPushCmd(ecx, cmd);
            if (extractedPatrol &&
                retAddr != kRetFlightFormationMove &&
                retAddr != kRetLaunchExitMove &&
                (!arenaMode || IsFleet1NetId(patrolMsg.shipId))) {
                MpSession::OnHostRoundPatrolExecuted(patrolMsg);
            } else if (extracted &&
                type != OrderType::Dock &&
                retAddr != kRetFlightFormationMove &&
                retAddr != kRetLaunchExitMove &&
                (!arenaMode || IsFleet1NetId(shipId))) {
                MpSession::OnHostOrderExecuted(type, shipId, targetId, destPos, moveFlags);
            }
            return ret;
        }
    }
    return g_origShipPushCmd(ecx, cmd);
}

void* ResolveProjectileManager() {
    if (g_projMgr) {
        return g_projMgr;
    }
    __try {
        auto fnGetApp = reinterpret_cast<FnGetGameApp>(kAddrGetGameApp);
        auto fnGetPm  = reinterpret_cast<FnGetProjMgr>(kAddrGetProjMgr);
        void* app = fnGetApp ? fnGetApp() : nullptr;
        void* pm  = (app && fnGetPm) ? fnGetPm(app) : nullptr;
        if (pm) {
            g_projMgr = pm;
        }
        return pm;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void CopyCstrSEH(const char* src, char* dst, size_t dstSize) {
    if (!dst || dstSize == 0) return;
    dst[0] = '\0';
    if (!src) return;
    __try {
        std::strncpy(dst, src, dstSize - 1);
        dst[dstSize - 1] = '\0';
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        dst[0] = '\0';
    }
}

bool TryCaptureWeaponShotSEH(void* refPt, const float* dirVec3, MsgWeaponShot& outMsg) {
    __try {
        if (!refPt || !dirVec3) return false;
        auto fnGetPos = reinterpret_cast<FnRefPtGetPos>(kAddrRefPtGetPos);
        auto fnGetOri = reinterpret_cast<FnRefPtGetOri>(kAddrRefPtGetOri);
        fnGetPos(refPt, outMsg.pos);
        fnGetOri(refPt, outMsg.quat);
        outMsg.dir[0] = dirVec3[0];
        outMsg.dir[1] = dirVec3[1];
        outMsg.dir[2] = dirVec3[2];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TryCaptureMissileLaunchSEH(const void* rocketDesc, void* ownerShip, void* targetShip,
                                const float* launchPos, const float* launchQuat,
                                float initSpeed, uint32_t extraParam, bool arenaMode,
                                MsgMissileLaunch& outMsg) {
    __try {
        if (!rocketDesc || !ownerShip || !launchPos || !launchQuat) return false;
        uint32_t ownerNetId = 0;
        if (!TryReadCarcassNetIdNoBodyCheckSEH(reinterpret_cast<uintptr_t>(ownerShip), arenaMode, ownerNetId)) {
            return false;
        }
        uint32_t targetNetId = 0;
        if (targetShip) {
            TryReadCarcassNetIdNoBodyCheckSEH(reinterpret_cast<uintptr_t>(targetShip), arenaMode, targetNetId);
        }

        const auto* descBytes = reinterpret_cast<const uint8_t*>(rocketDesc);
        const char* rocketName   = *reinterpret_cast<const char* const*>(descBytes + 0x88);
        const char* guidanceName = *reinterpret_cast<const char* const*>(descBytes + 0x100);
        const char* warheadName  = *reinterpret_cast<const char* const*>(descBytes + 0x178);

        outMsg = {};
        outMsg.hdr = { MsgType::MissileLaunch, 0, kProtocolVersion };
        outMsg.ownerNetId  = ownerNetId;
        outMsg.targetNetId = targetNetId;
        outMsg.pos[0] = launchPos[0]; outMsg.pos[1] = launchPos[1]; outMsg.pos[2] = launchPos[2];
        outMsg.quat[0] = launchQuat[0]; outMsg.quat[1] = launchQuat[1]; outMsg.quat[2] = launchQuat[2]; outMsg.quat[3] = launchQuat[3];
        outMsg.initSpeed  = initSpeed;
        outMsg.extraParam = extraParam;
        CopyCstrSEH(rocketName,   outMsg.rocketName,   sizeof(outMsg.rocketName));
        CopyCstrSEH(guidanceName, outMsg.guidanceName, sizeof(outMsg.guidanceName));
        CopyCstrSEH(warheadName,  outMsg.warheadName,  sizeof(outMsg.warheadName));
        return outMsg.rocketName[0] && outMsg.guidanceName[0] && outMsg.warheadName[0];
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ReplayWeaponShotSEH(void* projMgr, EngineRefPoint* refPt, const MsgWeaponShot& msg, uint32_t localShooterEntId) {
    __try {
        if (!projMgr || !g_origSpawnShot || !refPt) return false;
        g_origSpawnShot(projMgr, refPt, msg.dir, msg.arg2, msg.arg3, msg.shotClass,
                        msg.visualIdx, msg.arg6, msg.damage, localShooterEntId);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ReplayMissileLaunchSEH(const MsgMissileLaunch& msg, void* localOwnerShip, void* localTargetShip) {
    __try {
        if (!g_origMissileLaunch || !localOwnerShip) return false;
        alignas(8) uint8_t fakeRocketDesc[0x190] = {};
        *reinterpret_cast<const char**>(fakeRocketDesc + 0x88)  = msg.rocketName;
        *reinterpret_cast<const char**>(fakeRocketDesc + 0x100) = msg.guidanceName;
        *reinterpret_cast<const char**>(fakeRocketDesc + 0x178) = msg.warheadName;
        return g_origMissileLaunch(fakeRocketDesc, localOwnerShip, msg.pos, msg.quat,
                                   msg.initSpeed, localTargetShip, msg.extraParam) != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int __fastcall Hook_SpawnShot(void* ecx, void*, void* refPt, const float* dirVec3,
                              uint32_t arg2, uint32_t arg3, uint32_t shotClass,
                              uint32_t visualIdx, uint32_t arg6, float damage, uint32_t shooterEntId) {
    g_projMgr = ecx;
    if (!g_applyingRemoteShot && MpSession::IsClientSyncActive()) {
        return 1;
    }

    const int ret = g_origSpawnShot(ecx, refPt, dirVec3, arg2, arg3, shotClass, visualIdx, arg6, damage, shooterEntId);

    if (!g_applyingRemoteShot && MpSession::IsHostSyncActive()) {
        const bool arenaMode = MpSession::IsArenaModeActive();
        uint32_t shooterNetId = 0;
        auto it = g_hostLocalIdToNetId.find(shooterEntId);
        if (it != g_hostLocalIdToNetId.end()) {
            shooterNetId = it->second;
        } else if (!arenaMode) {
            shooterNetId = shooterEntId;
        }

        if (!arenaMode || shooterNetId != 0u) {
            MsgWeaponShot msg{};
            msg.hdr = { MsgType::WeaponShot, 0, kProtocolVersion };
            msg.shooterNetId = shooterNetId;
            msg.arg2 = arg2;
            msg.arg3 = arg3;
            msg.shotClass = shotClass;
            msg.visualIdx = visualIdx;
            msg.arg6 = arg6;
            msg.damage = damage;
            if (TryCaptureWeaponShotSEH(refPt, dirVec3, msg)) {
                MpSession::OnHostWeaponShot(msg);
            }
        }
    }
    return ret;
}

void* __cdecl Hook_MissileLaunch(const void* rocketDesc, void* ownerShip, const float* launchPos,
                                 const float* launchQuat, float initSpeed, void* targetShip, uint32_t extraParam) {
    if (!g_applyingRemoteShot && MpSession::IsClientSyncActive()) {
        return nullptr;
    }

    MsgMissileLaunch missileMsg{};
    bool shouldBroadcast = false;
    if (!g_applyingRemoteShot && MpSession::IsHostSyncActive()) {
        shouldBroadcast = TryCaptureMissileLaunchSEH(
            rocketDesc, ownerShip, targetShip, launchPos, launchQuat,
            initSpeed, extraParam, MpSession::IsArenaModeActive(), missileMsg);
    }

    void* missile = g_origMissileLaunch(rocketDesc, ownerShip, launchPos, launchQuat, initSpeed, targetShip, extraParam);
    if (missile != nullptr && shouldBroadcast) {
        MpSession::OnHostMissileLaunch(missileMsg);
    }
    return missile;
}

void* __fastcall Hook_CreateFloatingModule(void* modFactory, void*, const char* modName) {
    if (!g_applyingRemoteLoot && !EscapePodHooks::IsSpawningClientProxy() && MpSession::IsClientSyncActive()) {
        return nullptr; // Client only spawns loot containers synced from Host
    }
    void* container = g_origCreateFloatMod(modFactory, modName);
    if (container && modName && modName[0]) {
        g_lootNameByPtr[container] = modName;
    }
    return container;
}

bool TryReadSpecialMetaSEH(void* thisSpecial, bool arenaOnly, uint32_t& outCasterNetId, uint32_t& outActionType) {
    __try {
        if (!thisSpecial) return false;
        void* pilot = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(thisSpecial) + 0xE4);
        if (!pilot) return false;
        auto fnPilotGetShip = reinterpret_cast<FnPilotGetShip>(kAddrPilotGetShip);
        void* casterShip = fnPilotGetShip ? fnPilotGetShip(pilot) : nullptr;
        if (!casterShip) return false;
        if (!TryReadCarcassNetIdNoBodyCheckSEH(reinterpret_cast<uintptr_t>(casterShip), arenaOnly, outCasterNetId)) {
            return false;
        }
        void** vtbl = *reinterpret_cast<void***>(thisSpecial);
        if (!vtbl || !vtbl[5]) return false;
        outActionType = reinterpret_cast<FnSpecGetTypeId>(vtbl[5])(thisSpecial);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* FindPilotSpecialActionSEH(void* casterShip, uint32_t actionType) {
    __try {
        if (!casterShip) return nullptr;
        auto fnShipGetPilot = reinterpret_cast<FnShipGetPilot>(kAddrShipGetPilot);
        void* pilot = fnShipGetPilot ? fnShipGetPilot(casterShip) : nullptr;
        if (!pilot) return nullptr;

        auto fnBegin = reinterpret_cast<FnSpecMapGetIter>(kAddrSpecMapBegin);
        auto fnEnd   = reinterpret_cast<FnSpecMapGetIter>(kAddrSpecMapEnd);
        auto fnNeq   = reinterpret_cast<FnSpecMapNeq>(kAddrSpecMapNeq);
        auto fnNext  = reinterpret_cast<FnSpecMapNext>(kAddrSpecMapNext);
        auto fnVal   = reinterpret_cast<FnSpecMapVal>(kAddrSpecMapVal);
        void* specMap = reinterpret_cast<uint8_t*>(pilot) + 0x6A0;

        void* it = nullptr;
        void* endIt = nullptr;
        fnBegin(specMap, &it);
        fnEnd(specMap, &endIt);

        uint32_t guard = 0;
        while (fnNeq(&it, &endIt) && guard < 64u) {
            void* spec = fnVal(&it);
            if (spec) {
                void** vtbl = *reinterpret_cast<void***>(spec);
                if (vtbl && vtbl[5] && reinterpret_cast<FnSpecGetTypeId>(vtbl[5])(spec) == actionType) {
                    return spec;
                }
            }
            fnNext(&it);
            ++guard;
        }
        return nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool CollectShipCombatHudStateSEH(void* ship, uint32_t shipId, MsgShipCombatHudSync& outMsg) {
    __try {
        if (!ship || !IsShipCarcassSEH(reinterpret_cast<uintptr_t>(ship))) return false;
        std::memset(&outMsg, 0, sizeof(outMsg));
        outMsg.hdr = { MsgType::ShipCombatHudSync, 0, kProtocolVersion };
        outMsg.shipId = shipId;

        auto* bytes = reinterpret_cast<uint8_t*>(ship);
        auto fnSeek = reinterpret_cast<FnListSeek>(kAddrListSeek);
        auto fnSlotGetMod = reinterpret_cast<FnModuleSlotGetModule>(kAddrModuleSlotGetModule);
        const int32_t holderCount = std::clamp(*reinterpret_cast<const int32_t*>(bytes + 0xDF0), 0, 32);
        void* holdersList = bytes + 0xDE8;
        uint32_t idx = 0;
        for (int32_t hi = 0; hi < holderCount && idx < 64u; ++hi) {
            fnSeek(holdersList, hi);
            void* hNode = *reinterpret_cast<void**>(bytes + 0xDE8 + 0x0C);
            void* holder = hNode ? *reinterpret_cast<void**>(hNode) : nullptr;
            if (!holder) continue;
            auto* hBytes = reinterpret_cast<uint8_t*>(holder);
            const int32_t slotCount = std::clamp(*reinterpret_cast<const int32_t*>(hBytes + 0x44), 0, 32);
            void* slotsList = hBytes + 0x3C;
            for (int32_t si = 0; si < slotCount && idx < 64u; ++si) {
                fnSeek(slotsList, si);
                void* sNode = *reinterpret_cast<void**>(hBytes + 0x3C + 0x0C);
                void* slot = sNode ? *reinterpret_cast<void**>(sNode) : nullptr;
                if (!slot) continue;
                void* mod = fnSlotGetMod(slot);
                if (!mod) continue;
                if (IsWeaponToggleModuleSEH(mod) && outMsg.rocketCount < kMaxSyncedRocketSlots) {
                    const int32_t rawAmmo = *reinterpret_cast<const int32_t*>(
                        reinterpret_cast<const uint8_t*>(mod) + 0x7A0);
                    const int32_t clamped = std::clamp(rawAmmo, 0, 32767);
                    RocketAmmoEntry& e = outMsg.rockets[outMsg.rocketCount++];
                    e.slotIndex = static_cast<uint8_t>(idx);
                    e.reserved = 0u;
                    e.ammoCount = static_cast<int16_t>(clamped);
                }
                ++idx;
            }
        }

        auto fnShipGetPilot = reinterpret_cast<FnShipGetPilot>(kAddrShipGetPilot);
        void* pilot = fnShipGetPilot ? fnShipGetPilot(ship) : nullptr;
        if (pilot) {
            auto fnBegin = reinterpret_cast<FnSpecMapGetIter>(kAddrSpecMapBegin);
            auto fnEnd   = reinterpret_cast<FnSpecMapGetIter>(kAddrSpecMapEnd);
            auto fnNeq   = reinterpret_cast<FnSpecMapNeq>(kAddrSpecMapNeq);
            auto fnNext  = reinterpret_cast<FnSpecMapNext>(kAddrSpecMapNext);
            auto fnVal   = reinterpret_cast<FnSpecMapVal>(kAddrSpecMapVal);
            void* specMap = reinterpret_cast<uint8_t*>(pilot) + 0x6A0;
            void* it = nullptr;
            void* endIt = nullptr;
            fnBegin(specMap, &it);
            fnEnd(specMap, &endIt);
            uint32_t guard = 0;
            while (fnNeq(&it, &endIt) && guard < 64u && outMsg.specialCount < kMaxSyncedSpecials) {
                void* spec = fnVal(&it);
                if (spec) {
                    void** vtbl = *reinterpret_cast<void***>(spec);
                    if (vtbl && vtbl[5]) {
                        const auto* sbytes = reinterpret_cast<const uint8_t*>(spec);
                        const uint32_t actionType = reinterpret_cast<FnSpecGetTypeId>(vtbl[5])(spec);
                        const int32_t charges = *reinterpret_cast<const int32_t*>(sbytes + 0xC0);
                        const float cd = *reinterpret_cast<const float*>(sbytes + 0xCC);
                        SpecialStateEntry& se = outMsg.specials[outMsg.specialCount++];
                        se.actionType = actionType;
                        se.charges = (charges < 0) ? 0 : charges;
                        se.cooldown = (std::isfinite(cd) && cd > 0.0f) ? cd : 0.0f;
                    }
                }
                fnNext(&it);
                ++guard;
            }
        }
        return outMsg.rocketCount > 0u || outMsg.specialCount > 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ApplyRemoteShipCombatHudStateSEH(void* ship, const MsgShipCombatHudSync& msg) {
    __try {
        if (!ship || !IsShipCarcassSEH(reinterpret_cast<uintptr_t>(ship))) return false;
        bool anyApplied = false;
        const uint8_t rCount = (std::min)(msg.rocketCount, kMaxSyncedRocketSlots);
        for (uint8_t i = 0; i < rCount; ++i) {
            const RocketAmmoEntry& e = msg.rockets[i];
            void* mod = FindMountedModuleBySlotIndexSEH(ship, e.slotIndex);
            if (mod && IsWeaponToggleModuleSEH(mod)) {
                *reinterpret_cast<int32_t*>(reinterpret_cast<uint8_t*>(mod) + 0x7A0) =
                    (e.ammoCount > 0) ? static_cast<int32_t>(e.ammoCount) : 0;
                anyApplied = true;
            }
        }
        const uint8_t sCount = (std::min)(msg.specialCount, kMaxSyncedSpecials);
        for (uint8_t i = 0; i < sCount; ++i) {
            const SpecialStateEntry& se = msg.specials[i];
            void* spec = FindPilotSpecialActionSEH(ship, se.actionType);
            if (spec) {
                auto* sbytes = reinterpret_cast<uint8_t*>(spec);
                *reinterpret_cast<int32_t*>(sbytes + 0xC0) = (se.charges >= 0) ? se.charges : 0;
                *reinterpret_cast<float*>(sbytes + 0xCC) =
                    (std::isfinite(se.cooldown) && se.cooldown >= 0.0f) ? se.cooldown : 0.0f;
                anyApplied = true;
            }
        }
        return anyApplied;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ExecuteRemoteSpecialSEH(void* casterShip, void* targetShip, uint32_t actionType, bool isComplex, bool isClientReplay) {
    __try {
        void* spec = FindPilotSpecialActionSEH(casterShip, actionType);
        if (!spec) return false;
        if (isComplex && !targetShip) return false;

        auto* sbytes = reinterpret_cast<uint8_t*>(spec);
        int32_t& charges = *reinterpret_cast<int32_t*>(sbytes + 0xC0);
        float& cooldown  = *reinterpret_cast<float*>(sbytes + 0xCC);
        if (isClientReplay) {
            cooldown = 0.0f;
            if (charges <= 0) {
                charges = 1;
            }
        } else if (charges > 0 && cooldown > 0.0f && cooldown <= 2.5f) {
            cooldown = 0.0f;
        }

        void** vtbl = *reinterpret_cast<void***>(spec);
        if (!vtbl || !vtbl[24]) return false;
        if (isComplex) {
            return reinterpret_cast<FnComplexSpecExec>(vtbl[24])(spec, targetShip) != 0;
        }
        reinterpret_cast<FnSimpleSpecExec>(vtbl[24])(spec);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ShouldSuppressAiSpecial(bool hostSync, bool arenaMode, bool hasMeta, uint32_t casterNetId) {
    if (!arenaMode || !hasMeta) return false;
    if (hostSync) {
        return IsFleet2NetId(casterNetId); // suppress Host AI from auto-casting Client's Fleet 2 specials
    }
    return IsFleet1NetId(casterNetId) || IsPirateWaveNetId(casterNetId); // suppress Client AI on Fleet 1 / Pirates
}

void NotifyExecutedSpecial(bool hostSync, bool arenaMode, uint32_t casterNetId, uint32_t targetNetId,
                           uint32_t actionType, bool isComplex) {
    if (hostSync) {
        MpSession::OnHostSpecialExecuted(casterNetId, targetNetId, actionType, isComplex);
    } else if (!arenaMode || IsFleet2NetId(casterNetId)) {
        MpSession::OnLocalClientSpecial(casterNetId, targetNetId, actionType, isComplex);
    }
}

int __fastcall Hook_ComplexSpecialExecuteBase(void* ecx, void*, void* targetShip) {
    if (!g_applyingRemoteSpecial) {
        const bool hostSync   = MpSession::IsHostSyncActive();
        const bool clientSync = MpSession::IsClientSyncActive();
        if (hostSync || clientSync) {
            const bool arenaMode = MpSession::IsArenaModeActive();
            uint32_t casterNetId = 0, actionType = 0;
            const bool hasMeta = TryReadSpecialMetaSEH(ecx, arenaMode, casterNetId, actionType);
            if (ShouldSuppressAiSpecial(hostSync, arenaMode, hasMeta, casterNetId)) {
                return 0;
            }
            const int ok = g_origComplexSpecBase(ecx, targetShip);
            if (ok != 0 && hasMeta) {
                uint32_t targetNetId = 0;
                if (TryReadCarcassNetIdNoBodyCheckSEH(reinterpret_cast<uintptr_t>(targetShip), arenaMode, targetNetId) &&
                    targetNetId != 0u) {
                    NotifyExecutedSpecial(hostSync, arenaMode, casterNetId, targetNetId, actionType, true);
                }
            }
            return ok;
        }
    }
    return g_origComplexSpecBase(ecx, targetShip);
}

int __fastcall Hook_SimpleSpecialExecuteBase(void* ecx, void*) {
    if (!g_applyingRemoteSpecial) {
        const bool hostSync   = MpSession::IsHostSyncActive();
        const bool clientSync = MpSession::IsClientSyncActive();
        if (hostSync || clientSync) {
            const bool arenaMode = MpSession::IsArenaModeActive();
            uint32_t casterNetId = 0, actionType = 0;
            const bool hasMeta = TryReadSpecialMetaSEH(ecx, arenaMode, casterNetId, actionType);
            if (ShouldSuppressAiSpecial(hostSync, arenaMode, hasMeta, casterNetId)) {
                return 0;
            }
            const int ok = g_origSimpleSpecBase(ecx);
            if (ok != 0 && hasMeta) {
                NotifyExecutedSpecial(hostSync, arenaMode, casterNetId, 0u, actionType, false);
            }
            return ok;
        }
    }
    return g_origSimpleSpecBase(ecx);
}

bool TryReadModuleContainerSEH(uintptr_t ptr, LiveLootContainer& outLoot) {
    __try {
        if (!ptr) return false;
        const auto* base = reinterpret_cast<const uint8_t*>(ptr);
        const uint32_t vtbl = *reinterpret_cast<const uint32_t*>(base);
        if (vtbl != kVtblModuleContainer) return false;
        if (*reinterpret_cast<const uint32_t*>(base + 0x20) != 0u) return false;
        void* physBody = *reinterpret_cast<void* const*>(base + 0x53C);
        void* odeBody  = *reinterpret_cast<void* const*>(base + 0x4C8);
        if (!physBody || !odeBody) return false;

        outLoot = {};
        outLoot.ptr = reinterpret_cast<void*>(ptr);
        if (!TryReadShipTransformSEH(outLoot.ptr, outLoot.pos, nullptr)) {
            return false;
        }
        const uint8_t* mod = *reinterpret_cast<const uint8_t* const*>(base + 0x864);
        if (EscapePodHooks::IsRescuePodModule(mod)) return false;
        if (mod && *reinterpret_cast<const uint32_t*>(mod + 0x418) == kVtblXmlInt) {
            const int32_t costVal = *reinterpret_cast<const int32_t*>(mod + 0x448);
            if (costVal > 0 && costVal <= 2000000) {
                outLoot.nativeCost = static_cast<uint32_t>(costVal);
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* SpawnSyncedLootContainerSEH(const char* modName, const float pos[3]) {
    __try {
        if (!g_origCreateFloatMod || !modName || !modName[0] || !pos) return nullptr;
        const uintptr_t root = *reinterpret_cast<const uintptr_t*>(kAddrGlobalRoot);
        if (!root) return nullptr;
        void* modFactory = *reinterpret_cast<void* const*>(root + 0x38);
        if (!modFactory) return nullptr;

        void* container = g_origCreateFloatMod(modFactory, modName);
        if (!container && std::strcmp(modName, "Cargo_crate") != 0) {
            container = g_origCreateFloatMod(modFactory, "Cargo_crate");
        }
        if (!container) return nullptr;

        void** vtbl = *reinterpret_cast<void***>(container);
        if (vtbl) {
            auto fnSetPos = reinterpret_cast<FnSetPosition>(vtbl[17]); // +0x44
            if (fnSetPos) fnSetPos(container, pos, 1);
        }
        return container;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool RemoveLootContainerSEH(void* containerPtr) {
    __try {
        if (!containerPtr) return false;
        auto* base = reinterpret_cast<uint8_t*>(containerPtr);
        const uint32_t vtblVal = *reinterpret_cast<const uint32_t*>(base);
        if (vtblVal != kVtblModuleContainer) return false;
        if (*reinterpret_cast<const uint32_t*>(base + 0x20) != 0u) return false;

        void** vtbl = *reinterpret_cast<void***>(containerPtr);
        *reinterpret_cast<float*>(base + 0xD0) = 0.0f;
        if (vtbl) {
            auto fnDie = reinterpret_cast<FnDie>(vtbl[27]); // +0x6C
            if (fnDie) fnDie(containerPtr);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}


bool TryReadAllyShipRadarSEH(void* self, float outPos[3], float& outRadius, float& outResolution) {
    __try {
        if (!self) return false;
        void* ship = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(self) + 0x08);
        if (!ship) return false;
        const auto* bytes = reinterpret_cast<const uint8_t*>(ship);
        // Skip destroyed/deleted ships (+0x20 != 0) or ships docked inside hangar (+0x838 == 0)
        if (*reinterpret_cast<const uint32_t*>(bytes + 0x20) != 0) return false;
        if (*reinterpret_cast<const uint32_t*>(bytes + 0x838) == 0) return false;

        auto fnGetPos = reinterpret_cast<FnGetPosition>(kAddrGetPosition);
        const float* pos = fnGetPos(ship);
        if (!pos) return false;
        outPos[0] = pos[0];
        outPos[1] = pos[1];
        outPos[2] = pos[2];

        const float baseRange = *reinterpret_cast<const float*>(bytes + 0x0D24);
        const float baseRes   = *reinterpret_cast<const float*>(bytes + 0x0CEC);
        auto fnMaxRange = reinterpret_cast<FnShipGetMaxRadarRange>(kAddrShipGetMaxRadarRange);
        float maxRange = fnMaxRange(ship);
        if (!(maxRange > 1.0f) || maxRange > 5000.0f) maxRange = baseRange;
        if (!(maxRange > 1.0f) || maxRange > 5000.0f) return false;

        float effRes = (baseRes > 0.001f && baseRes < 5.0f) ? baseRes : 0.35f;
        // If a long-range RadarModule (e.g. BS_LRS1/2/3) extends range beyond hull base sensors,
        // match its sharper detection resolution so distant pirates are reliably revealed.
        if (maxRange > baseRange + 1.0f && effRes > 0.20f) {
            effRes = 0.20f;
        }

        outRadius     = maxRange;
        outResolution = effRes;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int __fastcall Hook_ShipAttachedRadarCollect(void* self, void* /*edx*/, void* outVisibleList) {
    const int res = g_origShipAttachedRadarCollect ? g_origShipAttachedRadarCollect(self, outVisibleList) : 0;
    if (g_coopRadarSharingActive.load(std::memory_order_relaxed) && outVisibleList != nullptr) {
        float pos[3] = {};
        float radius = 0.0f;
        float resolution = 0.0f;
        if (TryReadAllyShipRadarSEH(self, pos, radius, resolution)) {
            NativeMapRadar mr{ kVtableMapRadar0, kVtableMapRadar1, pos[0], pos[1], pos[2], radius, resolution };
            reinterpret_cast<FnMapRadarCollect>(kAddrMapRadarCollect)(&mr, outVisibleList);
            if (!g_coopRadarScanLogged.exchange(true, std::memory_order_relaxed)) {
                MP_LOG_INFO("[CO-OP] Shared ally radar scan active (pos=%.1f,%.1f,%.1f radius=%.1f res=%.3f)",
                            pos[0], pos[1], pos[2], radius, resolution);
            }
        }
    }
    return res;
}

bool WriteTextFileAtomic(const std::string& path, const char* content) {
    char tmpPath[MAX_PATH] = {};
    std::snprintf(tmpPath, sizeof(tmpPath), "%s.tmp.%lu", path.c_str(), static_cast<unsigned long>(GetCurrentProcessId()));
    FILE* f = nullptr;
    if (fopen_s(&f, tmpPath, "wb") != 0 || !f) {
        return false;
    }
    const size_t len = std::strlen(content);
    const size_t written = std::fwrite(content, 1, len, f);
    std::fclose(f);
    if (written != len) {
        DeleteFileA(tmpPath);
        return false;
    }
    if (!MoveFileExA(tmpPath, path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileA(tmpPath);
        return false;
    }
    return true;
}

bool EnsureEmptyArenaLevelFiles() {
    char exePath[MAX_PATH] = {};
    if (GetModuleFileNameA(nullptr, exePath, MAX_PATH) == 0) {
        return false;
    }
    std::string exeDir(exePath);
    const size_t slash = exeDir.find_last_of("\\/");
    if (slash == std::string::npos) {
        return false;
    }
    exeDir.resize(slash);

    const std::string dirData     = exeDir + "\\DATA";
    const std::string dirScripts  = dirData + "\\Scripts";
    const std::string dirArena    = dirScripts + "\\mp_arena";
    const std::string dirGui      = dirData + "\\GUI";
    const std::string dirSplash   = dirGui + "\\Splash";
    const std::string dirPreCache = dirData + "\\PreCache";
    CreateDirectoryA(dirData.c_str(), nullptr);
    CreateDirectoryA(dirScripts.c_str(), nullptr);
    CreateDirectoryA(dirArena.c_str(), nullptr);
    CreateDirectoryA(dirGui.c_str(), nullptr);
    CreateDirectoryA(dirSplash.c_str(), nullptr);
    CreateDirectoryA(dirPreCache.c_str(), nullptr);

    static constexpr const char* kSplashSpl =
        "[SystemInformation]\r\n"
        "systems_count = 0\r\n";
    static constexpr const char* kPreCacheTxt =
        "PRIORITY    FORMAT WIDTH HEIGHT MIPCNT MAXRFC ZERORFC LIFETIME SIZE Kb NAME\r\n";
    WriteTextFileAtomic(dirSplash + "\\mp_arena.spl", kSplashSpl);
    WriteTextFileAtomic(dirPreCache + "\\mp_arena.txtcache", kPreCacheTxt);

    static constexpr const char* kLevelLst =
        "sys_IncludeFileList =\r\n"
        "{\r\n"
        "\t\"arena.script\"\r\n"
        "}\r\n";

    static constexpr const char* kArenaScriptUtf8 =
        "-- StarWolvesMP Frontier Sector Arena: Sektor Korynt (auto-generated)\r\n"
        "InitMap(2400, 2400, 10, 100);\r\n"
        "InitEnvironment(\"GreenBlue.env\");\r\n\r\n"
        "-- Mgławice i obłoki kosmicznego pyłu\r\n"
        "LoadCloud(\"cl_round_l.cld\", Vector3(520, 45, 380), Vector3(0.0, -0.4, -1.0));\r\n"
        "LoadCloud(\"cl_round_l.cld\", Vector3(-480, -30, -420), Vector3(0.3, -0.2, 1.0));\r\n"
        "LoadCloud(\"cl_round_l.cld\", Vector3(40, -35, 620), Vector3(-0.2, 0.3, -1.0));\r\n"
        "LoadCloud(\"cl_round_m.cld\", Vector3(-420, 35, 340), Vector3(0.5, -0.3, -0.8));\r\n"
        "LoadCloud(\"cl_round_m.cld\", Vector3(440, -25, -360), Vector3(-0.5, 0.2, 0.8));\r\n"
        "LoadCloud(\"cl_round_m.cld\", Vector3(-580, 15, 40), Vector3(1.0, -0.2, 0.1));\r\n"
        "LoadCloud(\"cl_round_m.cld\", Vector3(560, 25, -120), Vector3(-1.0, 0.1, 0.2));\r\n"
        "LoadCloud(\"cl_round_s.cld\", Vector3(240, 50, 280), Vector3(-0.3, -0.5, -0.7));\r\n"
        "LoadCloud(\"cl_round_s.cld\", Vector3(-260, -40, 260), Vector3(0.3, 0.4, -0.7));\r\n"
        "LoadCloud(\"as_round_l.cld\", Vector3(480, -10, -60), Vector3(-0.8, 0.1, 0.4));\r\n"
        "LoadCloud(\"as_round_m.cld\", Vector3(-510, 15, 160), Vector3(0.7, -0.2, -0.5));\r\n"
        "LoadCloud(\"as_round_s.cld\", Vector3(-290, -15, 430), Vector3(0.4, 0.2, -0.9));\r\n"
        "LoadCloud(\"as_round_s.cld\", Vector3(330, -20, -410), Vector3(-0.4, 0.1, 0.9));\r\n"
        "LoadCloud(\"tech_round_s.cld\", Vector3(-310, 5, 400), Vector3(0.6, 0.1, -0.8));\r\n\r\n"
        "-- Bramy Skokowe (strefa centralna |x|<=260, |z|<=160 pozostaje wolna dla flot)\r\n"
        "mp_portal_north = CreatePortal(\"Portal\", \" \", Vector3(0, 0, 540), Vector3(0, 0, -1));\r\n"
        "mp_portal_south = CreatePortal(\"Portal\", \" \", Vector3(0, 0, -540), Vector3(0, 0, 1));\r\n\r\n"
        "-- Stacje i posterunki sektora\r\n"
        "mp_st_patrol = CreateCarcass(\"PStation_02\", Vector3(-390, -15, -340), Vector3(1, 0, 1));\r\n"
        "mp_shop_station = CreateCarcass(\"NormalMarketStation\", Vector3(-390, -15, -340), Vector3(1, 0, 1));\r\n"
        "if mp_shop_station then\r\n"
        "  mp_shop_station:SetName(\"MP_SHOP_STATION\");\r\n"
        "  local shopMods = {\r\n"
        "    {\"CG1\", 6}, {\"CG2\", 6}, {\"HC1\", 6}, {\"HC2\", 6}, {\"LC1\", 6}, {\"LC2\", 4},\r\n"
        "    {\"VC1\", 6}, {\"VC2\", 4}, {\"AC1\", 6}, {\"AC2\", 4}, {\"AC3\", 2}, {\"PC1\", 4},\r\n"
        "    {\"DF\", 12}, {\"MM\", 12}, {\"SRM1\", 12}, {\"SRM2\", 10}, {\"SRM3\", 6},\r\n"
        "    {\"LRM1\", 12}, {\"LRM2\", 10}, {\"LRM3\", 6}, {\"T1\", 6}, {\"MIRV1\", 4},\r\n"
        "    {\"Turret_BG1\", 4}, {\"Turret_BG2\", 4}, {\"Turret_BG3\", 4}, {\"Turret_BG4\", 4},\r\n"
        "    {\"Turret_BG5\", 4}, {\"Turret_BG6\", 3}, {\"Turret_BG7\", 3}, {\"Turret_BG8\", 3},\r\n"
        "    {\"Turret_BG9\", 2}, {\"Turret_BG10\", 2}, {\"Turret_BG11\", 2},\r\n"
        "    {\"ShAmp1\", 6}, {\"ShAmp2\", 4}, {\"ECM1\", 6}, {\"ECM2\", 4}, {\"ECM3\", 2},\r\n"
        "    {\"LRS1\", 6}, {\"LRS2\", 4}, {\"LRS3\", 2}, {\"EngBoost1\", 6}, {\"EngBoost2\", 4},\r\n"
        "    {\"EngAmp1\", 6}, {\"EngAmp2\", 4}, {\"RBot1\", 6}, {\"RBot2\", 4},\r\n"
        "    {\"RNBot1\", 6}, {\"RNBot2\", 4}, {\"WBoost1\", 6}, {\"WBoost2\", 4},\r\n"
        "    {\"AMS1\", 4}, {\"AMS2\", 2}, {\"Stealth1\", 4}, {\"Stealth2\", 2}, {\"CloD1\", 4}, {\"CloD2\", 2},\r\n"
        "    {\"BS_LRS1\", 2}, {\"BS_LRS2\", 2}, {\"BS_LRS3\", 1},\r\n"
        "    {\"BS_ECM1\", 2}, {\"BS_ECM2\", 2}, {\"BS_ECM3\", 1},\r\n"
        "    {\"BS_ShAmp1\", 2}, {\"BS_ShAmp2\", 2}, {\"BS_ShAmp3\", 1},\r\n"
        "    {\"BS_RBot1\", 2}, {\"BS_RBot2\", 2}, {\"BS_RBot3\", 1},\r\n"
        "  };\r\n"
        "  for _, item in shopMods do\r\n"
        "    mp_shop_station:AddModuleToInventory(item[1], item[2]);\r\n"
        "  end\r\n"
        "  local shopShips = {\r\n"
        "    \"Excalibur_pl0\", \"Naginata_pl0\", \"Hammerhead_pl0\",\r\n"
        "    \"Raptor_pl0\", \"Bident_pl0\", \"Stormcrow_pl0\", \"Trident_pl0\",\r\n"
        "  };\r\n"
        "  for _, sh in shopShips do\r\n"
        "    mp_shop_station:AddShipToInventory(sh, 2);\r\n"
        "  end\r\n"
        "end\r\n"
        "mp_prop_q1   = CreateCarcass(\"HM_Queen_uss\", Vector3(-365, -22, -315), Vector3(0.9, 0, 0.4));\r\n"
        "mp_prop_q2   = CreateCarcass(\"HM_Queen_01\", Vector3(-410, -8, -320), Vector3(0.4, 0, -0.9));\r\n"
        "mp_prop_b1   = CreateCarcass(\"buoy_1\", Vector3(-340, 0, -290), Vector3(0, 1, 0));\r\n\r\n"
        "mp_st_mining = CreateCarcass(\"Mining_station\", Vector3(470, 10, -75), Vector3(-1, 0, 0.3));\r\n"
        "mp_prop_cm1  = CreateCarcass(\"CargoModule_01\", Vector3(435, -8, -50), Vector3(-0.8, 0, 0.5));\r\n"
        "mp_prop_cm2  = CreateCarcass(\"CargoModule_01\", Vector3(455, 15, -110), Vector3(-0.9, 0, 0.2));\r\n"
        "mp_prop_b2   = CreateCarcass(\"buoy_1\", Vector3(410, 0, -75), Vector3(0, 1, 0));\r\n\r\n"
        "mp_st_obs    = CreateCarcass(\"OBSERVATORY_ASTEROID\", Vector3(-510, 20, 150), Vector3(1, 0, -0.4));\r\n"
        "mp_prop_rp   = CreateCarcass(\"radiopod\", Vector3(-465, 25, 130), Vector3(0.8, 0.2, -0.5));\r\n"
        "mp_prop_fg   = CreateCarcass(\"field_generator\", Vector3(-485, 5, 190), Vector3(0.6, -0.1, -0.8));\r\n\r\n"
        "-- Pole wraków (północny zachód)\r\n"
        "mp_wr_nw1 = CreateCarcass(\"Stone_Arrow_destroyed\", Vector3(-300, -10, 410), Vector3(0.7, 0.2, -0.6));\r\n"
        "mp_wr_nw2 = CreateCarcass(\"pirat_mothership_arba_destroyed\", Vector3(-345, 14, 375), Vector3(-0.6, -0.1, 0.8));\r\n"
        "mp_wr_nw3 = CreateCarcass(\"butcher_pirat_destroyed\", Vector3(-280, -22, 445), Vector3(0.4, 0.3, 0.8));\r\n"
        "mp_wr_nw4 = CreateCarcass(\"Broken_station\", Vector3(-370, -5, 445), Vector3(0.9, -0.2, 0.3));\r\n"
        "mp_wr_nw5 = CreateCarcass(\"Stone_Arrow_garbage\", Vector3(-320, 18, 465), Vector3(-0.5, 0.4, -0.7));\r\n"
        "mp_wr_nw6 = CreateCarcass(\"Chimera_garbage\", Vector3(-270, 8, 370), Vector3(0.8, -0.3, -0.4));\r\n\r\n"
        "-- Pole wraków (południowy wschód)\r\n"
        "mp_wr_se1 = CreateCarcass(\"Arba_destroyed\", Vector3(340, -15, -390), Vector3(-0.7, 0.1, 0.7));\r\n"
        "mp_wr_se2 = CreateCarcass(\"p_station2_destroyed\", Vector3(385, 12, -430), Vector3(0.5, -0.2, -0.8));\r\n"
        "mp_wr_se3 = CreateCarcass(\"Btransport_destroyed\", Vector3(315, -26, -355), Vector3(-0.4, 0.3, 0.9));\r\n"
        "mp_wr_se4 = CreateCarcass(\"butcher_destroyed\", Vector3(360, 22, -350), Vector3(0.9, 0.1, 0.4));\r\n"
        "mp_wr_se5 = CreateCarcass(\"MS2_destroyed\", Vector3(295, 5, -425), Vector3(-0.8, -0.2, 0.5));\r\n"
        "mp_wr_se6 = CreateCarcass(\"field_generator\", Vector3(330, -8, -445), Vector3(0.2, 0.5, -0.8));\r\n\r\n"
        "-- Pasy asteroid (Wschodni pas wydobywczy)\r\n"
        "mp_ast_e01 = CreateCarcass(\"Asteroid_05\", Vector3(455, -18, -210), Vector3(-1, 0.5, 0.3));\r\n"
        "mp_ast_e02 = CreateCarcass(\"Asteroid_06\", Vector3(515, 22, -170), Vector3(0.4, -0.8, 0.5));\r\n"
        "mp_ast_e03 = CreateCarcass(\"Asteroid_08\", Vector3(565, -28, -120), Vector3(-0.6, 0.3, -0.7));\r\n"
        "mp_ast_e04 = CreateCarcass(\"Asteroid_04\", Vector3(590, 14, -40), Vector3(0.8, 0.4, -0.3));\r\n"
        "mp_ast_e05 = CreateCarcass(\"Asteroid_01\", Vector3(625, -12, 35), Vector3(-0.5, -0.6, 0.8));\r\n"
        "mp_ast_e06 = CreateCarcass(\"Asteroid_02\", Vector3(540, 32, 70), Vector3(0.9, -0.2, 0.4));\r\n"
        "mp_ast_e07 = CreateCarcass(\"Asteroid_09\", Vector3(485, -34, 110), Vector3(-0.3, 0.9, -0.2));\r\n"
        "mp_ast_e08 = CreateCarcass(\"Asteroid_10\", Vector3(605, 8, -195), Vector3(0.6, 0.7, 0.2));\r\n"
        "mp_ast_e09 = CreateCarcass(\"Asteroid_min\", Vector3(450, 26, 20), Vector3(-0.8, 0.2, -0.5));\r\n"
        "mp_ast_e10 = CreateCarcass(\"Asteroid_12\", Vector3(635, -22, 115), Vector3(0.3, -0.5, 0.8));\r\n\r\n"
        "-- Pasy asteroid (Zachodni klaster obserwacyjny)\r\n"
        "mp_ast_w01 = CreateCarcass(\"Asteroid_radio\", Vector3(-435, 32, 65), Vector3(0.7, -0.4, 0.5));\r\n"
        "mp_ast_w02 = CreateCarcass(\"Asteroid_07\", Vector3(-480, -24, 95), Vector3(-0.9, 0.3, 0.2));\r\n"
        "mp_ast_w03 = CreateCarcass(\"Asteroid_11\", Vector3(-555, 38, 125), Vector3(0.4, 0.8, -0.4));\r\n"
        "mp_ast_w04 = CreateCarcass(\"Asteroid_05\", Vector3(-610, -18, 185), Vector3(-0.6, -0.5, 0.6));\r\n"
        "mp_ast_w05 = CreateCarcass(\"Asteroid_02\", Vector3(-575, -28, 245), Vector3(0.8, 0.2, -0.5));\r\n"
        "mp_ast_w06 = CreateCarcass(\"Asteroid_04\", Vector3(-470, 12, 265), Vector3(-0.4, 0.6, 0.7));\r\n"
        "mp_ast_w07 = CreateCarcass(\"Asteroid_06\", Vector3(-425, -16, 205), Vector3(0.5, -0.7, -0.4));\r\n"
        "mp_ast_w08 = CreateCarcass(\"Asteroid_08\", Vector3(-630, 14, 75), Vector3(-0.7, 0.5, 0.3));\r\n"
        "mp_ast_w09 = CreateCarcass(\"Asteroid_01\", Vector3(-525, -8, 45), Vector3(0.3, -0.4, 0.8));\r\n"
        "mp_ast_w10 = CreateCarcass(\"Asteroid_12\", Vector3(-620, 28, 275), Vector3(-0.2, 0.9, -0.3));\r\n\r\n"
        "-- Północno-wschodni pas graniczny\r\n"
        "mp_ast_n01 = CreateCarcass(\"Asteroid_01\", Vector3(295, -22, 305), Vector3(0.6, 0.5, -0.5));\r\n"
        "mp_ast_n02 = CreateCarcass(\"Asteroid_05\", Vector3(350, 18, 345), Vector3(-0.8, 0.3, 0.4));\r\n"
        "mp_ast_n03 = CreateCarcass(\"Asteroid_07\", Vector3(420, -28, 390), Vector3(0.4, -0.6, 0.7));\r\n"
        "mp_ast_n04 = CreateCarcass(\"Asteroid_09\", Vector3(480, 26, 430), Vector3(-0.5, 0.7, -0.4));\r\n"
        "mp_ast_n05 = CreateCarcass(\"Asteroid_02\", Vector3(315, 34, 420), Vector3(0.9, -0.2, 0.3));\r\n"
        "mp_ast_n06 = CreateCarcass(\"Asteroid_10\", Vector3(385, -14, 465), Vector3(-0.3, -0.8, 0.5));\r\n"
        "mp_ast_n07 = CreateCarcass(\"Asteroid_04\", Vector3(530, -8, 355), Vector3(0.7, 0.4, -0.6));\r\n"
        "mp_ast_n08 = CreateCarcass(\"Asteroid_11\", Vector3(455, 38, 315), Vector3(-0.6, 0.2, 0.7));\r\n\r\n"
        "-- Południowo-zachodni pas graniczny\r\n"
        "mp_ast_s01 = CreateCarcass(\"Asteroid_06\", Vector3(-290, 22, -275), Vector3(-0.7, 0.4, 0.5));\r\n"
        "mp_ast_s02 = CreateCarcass(\"Asteroid_08\", Vector3(-335, -30, -395), Vector3(0.5, -0.7, -0.4));\r\n"
        "mp_ast_s03 = CreateCarcass(\"Asteroid_01\", Vector3(-455, 16, -295), Vector3(-0.4, 0.6, -0.6));\r\n"
        "mp_ast_s04 = CreateCarcass(\"Asteroid_12\", Vector3(-490, -24, -415), Vector3(0.8, 0.3, 0.4));\r\n"
        "mp_ast_s05 = CreateCarcass(\"Asteroid_04\", Vector3(-315, -14, -460), Vector3(-0.6, -0.5, 0.6));\r\n"
        "mp_ast_s06 = CreateCarcass(\"Asteroid_09\", Vector3(-425, 28, -475), Vector3(0.3, 0.8, -0.5));\r\n"
        "mp_ast_s07 = CreateCarcass(\"Asteroid_02\", Vector3(-515, -10, -340), Vector3(-0.9, 0.2, 0.3));\r\n"
        "mp_ast_s08 = CreateCarcass(\"Asteroid_min\", Vector3(-360, 12, -265), Vector3(0.6, -0.4, 0.7));\r\n\r\n"
        "-- Punkty nawigacyjne i szlaki taktyczne\r\n"
        "mp_nav_north    = CreateNavPoint(\"Brama Północna\", Vector3(0, 0, 540), \"nav_portal.dds\", RGB(255, 120, 90), mp_portal_north);\r\n"
        "mp_nav_south    = CreateNavPoint(\"Brama Południowa\", Vector3(0, 0, -540), \"nav_portal.dds\", RGB(255, 120, 90), mp_portal_south);\r\n"
        "mp_nav_patrol   = CreateNavPoint(\"Stacja Handlowa Bastion-7\", Vector3(-390, -15, -340), \"nav_PStation_02.dds\", RGB(255, 215, 90), mp_st_patrol);\r\n"
        "mp_nav_mining   = CreateNavPoint(\"Kopalnia Korynt-Beta\", Vector3(470, 10, -75), \"nav_Mining_station.dds\", RGB(160, 220, 160), mp_st_mining);\r\n"
        "mp_nav_obs      = CreateNavPoint(\"Obserwatorium\", Vector3(-510, 20, 150), \"nav_OBSERVATORY_ASTEROID.dds\", RGB(180, 180, 255), mp_st_obs);\r\n"
        "mp_nav_wreck    = CreateNavPoint(\"Wrakowisko Północne\", Vector3(-300, -10, 410), \"nav_Broken_station.dds\", RGB(220, 180, 110), mp_wr_nw4);\r\n"
        "mp_nav_wreck_se = CreateNavPoint(\"Cmentarzysko Konwoju\", Vector3(340, -15, -390), \"nav_arba_destroy.dds\", RGB(220, 175, 100), mp_wr_se1);\r\n"
        "mp_nav_belt_e   = CreateNavPoint(\"Pas Asteroid (Wschód)\", Vector3(565, -28, -120), \"nav_Asteroid_inv.dds\", RGB(190, 200, 210), mp_ast_e03);\r\n"
        "mp_nav_buoy     = CreateNavPoint(\"Boja Nawigacyjna Alfa\", Vector3(-340, 0, -290), \"nav_buoy_station.dds\", RGB(100, 220, 240), mp_prop_b1);\r\n"
        "mp_nav_center   = CreateNavPoint(\"Strefa Obrony Baz\", Vector3(0, 0, 0), \"nav_default.dds\", RGB(90, 240, 150));\r\n"
        "CreateLine(mp_nav_north, mp_nav_south, RGB(30, 90, 210), 0.3, TRUE, 0.2, 1);\r\n"
        "CreateLine(mp_nav_patrol, mp_nav_mining, RGB(30, 120, 190), 0.25, TRUE, 0.2, 1);\r\n"
        "CreateLine(mp_nav_patrol, mp_nav_obs, RGB(30, 120, 190), 0.25, TRUE, 0.2, 1);\r\n"
        "CreateLine(mp_nav_mining, mp_nav_north, RGB(180, 140, 40), 0.2, TRUE, 0.2, 1);\r\n\r\n"
        "Player_Team = CreateTeam(PLAYER_TEAM);\r\n"
        "Player_Group = Player_Team:CreateGroup(PLAYER_GROUP);\r\n"
        "Enemy_Team = CreateTeam(\"MP_Enemy_Team\");\r\n"
        "Enemy_Group = Enemy_Team:CreateGroup(\"MP_Enemy_Group\");\r\n"
        "SetInitTeamRelation(Player_Team, Enemy_Team, RELATION_WAR);\r\n"
        "SetInitTeamRelation(Enemy_Team, Player_Team, RELATION_WAR);\r\n"
        "SetGroupRelation(Player_Group, Enemy_Group, RELATION_WAR);\r\n"
        "SetGroupRelation(Enemy_Group, Player_Group, RELATION_WAR);\r\n\r\n"
        "AddMusicToPlayList(\"Ambient_17\");\r\n"
        "AddMusicToPlayList(\"Ambient_18\");\r\n"
        "StartPlayList();\r\n"
        "AddMusicToBattlePlayList(\"Battle_5\");\r\n"
        "AddMusicToBattlePlayList(\"Battle_1\");\r\n\r\n"
        "-- Dynamiczne znaczniki bossów i okrętów bazowych na mapie taktycznej\r\n"
        "mp_boss_navs = {};\r\n"
        "mp_boss_nav_count = 0;\r\n\r\n"
        "function MP_ClearBossNavs()\r\n"
        "  for i = 1, mp_boss_nav_count do\r\n"
        "    local n = mp_boss_navs[i];\r\n"
        "    if n and n.Delete then\r\n"
        "      n:Delete();\r\n"
        "    end\r\n"
        "  end\r\n"
        "  mp_boss_navs = {};\r\n"
        "  mp_boss_nav_count = 0;\r\n"
        "end\r\n\r\n"
        "function MP_AddBossNav(label, pos, icon, shipObj)\r\n"
        "  if not CreateNavPoint then return end\r\n"
        "  local n = CreateNavPoint(label, pos, icon, RGB(255, 70, 55), shipObj);\r\n"
        "  if n then\r\n"
        "    mp_boss_nav_count = mp_boss_nav_count + 1;\r\n"
        "    mp_boss_navs[mp_boss_nav_count] = n;\r\n"
        "  end\r\n"
        "end\r\n\r\n"
        "-- Trwali piloci narratora do nieblokujących dialogów radiowych\r\n"
        "mp_dlg_hero    = CreatePilot(\"Hero\");\r\n"
        "mp_dlg_ace     = CreatePilot(\"Ace\");\r\n"
        "mp_dlg_astra   = CreatePilot(\"Astra\");\r\n"
        "mp_dlg_corsair = CreatePilot(\"Corsair\");\r\n"
        "mp_dlg_phantom = CreatePilot(\"Phantom\");\r\n"
        "mp_dlg_viper   = CreatePilot(\"Viper\");\r\n"
        "mp_dlg_base    = CreatePilot(\"BasePilot\");\r\n"
        "mp_dlg_pirate  = CreatePilot(\"PirateCaptain\");\r\n"
        "mp_dlg_admiral = CreatePilot(\"PirateAdmiral\");\r\n\r\n"
        "mp_dlg_queue = {};\r\n"
        "mp_dlg_idx = 0;\r\n\r\n"
        "function MP_DialogNext()\r\n"
        "  mp_dlg_idx = mp_dlg_idx + 1;\r\n"
        "  local item = mp_dlg_queue[mp_dlg_idx];\r\n"
        "  if item and item[1] then\r\n"
        "    item[1]:Message(item[2], item[3], \"MP_DialogNext\");\r\n"
        "  end\r\n"
        "end\r\n\r\n"
        "function MP_PlayDialog(lines)\r\n"
        "  mp_dlg_queue = lines or {};\r\n"
        "  mp_dlg_idx = 0;\r\n"
        "  MP_DialogNext();\r\n"
        "end\r\n\r\n"
        "function MP_OnDockShopYes()\r\n"
        "  if MP_NativeDockYes then MP_NativeDockYes() end\r\n"
        "end\r\n\r\n"
        "function MP_OnDockShopNo()\r\n"
        "  if MP_NativeDockNo then MP_NativeDockNo() end\r\n"
        "end\r\n\r\n"
        "function MP_OnMatchEndOK()\r\n"
        "  if MP_ReturnToLobby then MP_ReturnToLobby() else Exit() end\r\n"
        "end\r\n\r\n"
        "function Case_Eject(pilot)\r\n"
        "  local side = pilot:GetSide()\r\n"
        "  if side == \"Player\" or side == \"MP_Ally_Team\" then\r\n"
        "    if pilot:HavePerk(\"AI\") == TRUE then return 3 else return 1 end\r\n"
        "  end\r\n"
        "  if pilot:HavePerk(\"AI\") or pilot:HavePerk(\"Alien\") then return 2 end\r\n"
        "  if RANDF(100) < 30 then return 1 else return 2 end\r\n"
        "end\r\n\r\n"
        "function OnStartGame()\r\n"
        "end\r\n";

    const std::string arenaScriptCp1250 = Utf8ToCp1250(kArenaScriptUtf8);
    const bool ok1 = WriteTextFileAtomic(dirArena + "\\level.lst", kLevelLst);
    const bool ok2 = WriteTextFileAtomic(dirArena + "\\arena.script", arenaScriptCp1250.c_str());
    return ok1 && ok2;
}

bool VfsFileExistsSEH(const char* path) {
    __try {
        const uintptr_t root = *reinterpret_cast<const uintptr_t*>(kAddrGlobalRoot);
        if (!root) return false;
        void* vfs = *reinterpret_cast<void* const*>(root + 0x08);
        if (!vfs) return false;
        auto fnExists = reinterpret_cast<FnVfsExists>(kAddrVfsFileExists);
        return fnExists(vfs, path) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool StartLevelAndEnterGameSEH(void* worldMgr, const char* levelName) {
    __try {
        if (!worldMgr || !levelName || !g_origSetState) return false;
        *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(worldMgr) + 0x16C) = 1u;
        auto fnStart = reinterpret_cast<FnStartLevel>(kAddrStartLevel);
        fnStart(worldMgr, levelName, 1);
        if (g_emptyArenaMapLoaded.load(std::memory_order_acquire)) {
            *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(worldMgr) + 0x1B4) = 0u;
        }
        MpHooks::CleanupStaleLevelEffects();
        g_origSetState(reinterpret_cast<uint8_t*>(worldMgr) + 0x11C, kStateLoadLevel);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

} // namespace

bool CollectFlightMembersRawSEH(void* flight, bool arenaMode, uint32_t outIds[kMaxSyncedFlightMembers], size_t& outCount) {
    outCount = 0;
    __try {
        if (!flight) return false;
        auto* fBytes = reinterpret_cast<uint8_t*>(flight);
        auto fnGetLeaderShip = reinterpret_cast<FnFlightGetLeaderShip>(kAddrFlightGetLeaderShip);
        auto fnMemberGetShip = reinterpret_cast<FnFlightMemberGetShip>(kAddrFlightMemberGetShip);
        auto fnSeek          = reinterpret_cast<FnListSeek>(kAddrListSeek);

        void* leaderShip = fnGetLeaderShip(flight);
        if (leaderShip && !ReadIsDeadSEH(leaderShip)) {
            uint32_t leaderId = 0;
            if (TryReadCarcassNetIdNoBodyCheckSEH(reinterpret_cast<uintptr_t>(leaderShip), arenaMode, leaderId) &&
                leaderId != 0u) {
                outIds[outCount++] = leaderId;
            }
        }

        void* membersList = fBytes + 0xFC;
        const int32_t count = std::clamp(*reinterpret_cast<const int32_t*>(fBytes + 0x104), 0, 16);
        for (int32_t i = 0; i < count && outCount < kMaxSyncedFlightMembers; ++i) {
            fnSeek(membersList, i);
            void* node   = *reinterpret_cast<void**>(fBytes + 0xFC + 0x0C);
            void* member = node ? *reinterpret_cast<void**>(node) : nullptr;
            void* ship   = member ? fnMemberGetShip(member) : nullptr;
            if (!ship || ReadIsDeadSEH(ship)) continue;
            uint32_t netId = 0;
            if (!TryReadCarcassNetIdNoBodyCheckSEH(reinterpret_cast<uintptr_t>(ship), arenaMode, netId) || netId == 0u) {
                continue;
            }
            bool dup = false;
            for (size_t j = 0; j < outCount; ++j) {
                if (outIds[j] == netId) {
                    dup = true;
                    break;
                }
            }
            if (!dup) {
                outIds[outCount++] = netId;
            }
        }
        return outCount > 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        outCount = 0;
        return false;
    }
}

bool CollectFlightMembersFromPtrSEH(void* flight, bool arenaMode, std::vector<uint32_t>& outMemberNetIds) {
    outMemberNetIds.clear();
    uint32_t ids[kMaxSyncedFlightMembers] = {};
    size_t count = 0;
    if (!CollectFlightMembersRawSEH(flight, arenaMode, ids, count)) {
        return false;
    }
    outMemberNetIds.assign(ids, ids + count);
    return !outMemberNetIds.empty();
}

bool TryResolvePilotShipNetIdSEH(void* pilot, bool arenaMode, uint32_t& outNetId) {
    outNetId = 0;
    __try {
        if (!pilot) return false;
        auto fnPilotGetShip = reinterpret_cast<FnPilotGetShip>(kAddrPilotGetShip);
        void* ship = fnPilotGetShip(pilot);
        if (!ship) return false;
        return TryReadCarcassNetIdNoBodyCheckSEH(reinterpret_cast<uintptr_t>(ship), arenaMode, outNetId) && outNetId != 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        outNetId = 0;
        return false;
    }
}

void* GetShipFlightSEH(void* ship) {
    __try {
        if (!ship) return nullptr;
        auto fnGetFlight = reinterpret_cast<FnShipGetFlight>(kAddrShipGetFlight);
        return fnGetFlight(ship);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void NotifyLocalFlightChangedIfOwned(void* flight, void* pilot) {
    if (g_applyingRemoteFlight || !flight || !pilot || !MpSession::IsArenaModeActive()) {
        return;
    }
    const bool hostSync   = MpSession::IsHostSyncActive();
    const bool clientSync = MpSession::IsClientSyncActive();
    if (!hostSync && !clientSync) {
        return;
    }
    uint32_t shipNetId = 0;
    if (!TryResolvePilotShipNetIdSEH(pilot, true, shipNetId) || IsBaseMothershipNetId(shipNetId)) {
        return;
    }
    const bool isLocalOwned = (hostSync && IsFleet1NetId(shipNetId)) ||
                              (clientSync && IsFleet2NetId(shipNetId));
    if (!isLocalOwned) {
        return;
    }
    std::vector<uint32_t> members;
    if (CollectFlightMembersFromPtrSEH(flight, true, members)) {
        MpSession::OnLocalFlightChanged(members);
    }
}

int __fastcall Hook_FlightAddPilot(void* ecx, void*, void* pilot) {
    const int ret = g_origFlightAddPilot(ecx, pilot);
    if (ret != 0) {
        NotifyLocalFlightChangedIfOwned(ecx, pilot);
    }
    return ret;
}

void __fastcall Hook_FlightSetLeaderPilot(void* ecx, void*, void* pilot) {
    g_origFlightSetLeaderPilot(ecx, pilot);
    if (pilot) {
        NotifyLocalFlightChangedIfOwned(ecx, pilot);
    }
}

bool IsFlightFullyDockedSEH(void* flight) {
    __try {
        if (!flight) return false;
        auto* fBytes = reinterpret_cast<uint8_t*>(flight);
        auto fnMemberGetShip = reinterpret_cast<FnFlightMemberGetShip>(kAddrFlightMemberGetShip);
        auto fnSeek          = reinterpret_cast<FnListSeek>(kAddrListSeek);

        void* membersList = fBytes + 0xFC;
        const int32_t count = std::clamp(*reinterpret_cast<const int32_t*>(fBytes + 0x104), 0, 16);
        int aliveCount = 0;
        int undockedAliveCount = 0;
        for (int32_t i = 0; i < count; ++i) {
            fnSeek(membersList, i);
            void* node   = *reinterpret_cast<void**>(fBytes + 0xFC + 0x0C);
            void* member = node ? *reinterpret_cast<void**>(node) : nullptr;
            void* ship   = member ? fnMemberGetShip(member) : nullptr;
            if (!ship || ReadIsDeadSEH(ship)) continue;
            ++aliveCount;
            if (!IsShipDockedSEH(ship)) {
                ++undockedAliveCount;
            }
        }
        return (aliveCount > 0 && undockedAliveCount == 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int __fastcall Hook_FlightIsVisible(void* ecx, void*) {
    const int vis = g_origFlightIsVisible(ecx);
    if (vis == 0) {
        return 0;
    }
    if (MpSession::IsArenaModeActive() &&
        (MpSession::IsHostSyncActive() || MpSession::IsClientSyncActive()) &&
        IsFlightFullyDockedSEH(ecx)) {
        return 0;
    }
    return vis;
}

int CheckAndRefreshContactBadgeSEH(void* badge) {
    __try {
        if (!badge) return 1;
        auto* bBytes = reinterpret_cast<const uint8_t*>(badge);
        void* flight = *reinterpret_cast<void* const*>(bBytes + 0x24);
        if (!flight) return 1;
        if (*reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(flight) + 0x20) != 0u) {
            return 1;
        }
        if (IsFlightFullyDockedSEH(flight)) {
            return 0;
        }
        const int32_t cachedCount = *reinterpret_cast<const int32_t*>(bBytes + 0x14);
        const int32_t flightCount = reinterpret_cast<FnFlightGetCount>(kAddrFlightGetCount)(flight);
        if (flightCount > 0 && cachedCount != flightCount) {
            reinterpret_cast<FnContactBadgeRebuildShips>(kAddrContactBadgeRebuildShips)(badge);
        }
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 1;
    }
}

void MarkContactsPanelDirtySEH(void* panel) {
    __try {
        if (panel) {
            *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(panel) + 0x2C) |= 1u;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

int __fastcall Hook_ContactBadgeUpdate(void* ecx, void*, float dt) {
    if (MpSession::IsArenaModeActive() &&
        (MpSession::IsHostSyncActive() || MpSession::IsClientSyncActive()) &&
        CheckAndRefreshContactBadgeSEH(ecx) == 0) {
        return 0;
    }
    return g_origContactBadgeUpdate(ecx, dt);
}

void* __fastcall Hook_ContactsPanelAddBadge(void* ecx, void*, void* flight) {
    if (MpSession::IsArenaModeActive() &&
        (MpSession::IsHostSyncActive() || MpSession::IsClientSyncActive()) &&
        flight && IsFlightFullyDockedSEH(flight)) {
        return nullptr;
    }
    return g_origContactsPanelAddBadge(ecx, flight);
}

void __fastcall Hook_ContactsPanelTick(void* ecx, void*, float dt) {
    if (MpSession::IsArenaModeActive() &&
        (MpSession::IsHostSyncActive() || MpSession::IsClientSyncActive())) {
        const ULONGLONG now = GetTickCount64();
        if (now - g_lastContactsPanelSyncMs >= 500u) {
            g_lastContactsPanelSyncMs = now;
            MarkContactsPanelDirtySEH(ecx);
        }
    }
    g_origContactsPanelTick(ecx, dt);
}

bool ApplyRemoteFlightGroupSEH(const uint32_t* memberNetIds, size_t memberCount) {
    __try {
        if (!memberNetIds || memberCount == 0 || !g_origFlightAddPilot || !g_origFlightSetLeaderPilot) {
            return false;
        }
        auto fnGetFlight      = reinterpret_cast<FnShipGetFlight>(kAddrShipGetFlight);
        auto fnGetGroup       = reinterpret_cast<FnFlightGetGroup>(kAddrFlightGetGroup);
        auto fnGetLeaderPilot = reinterpret_cast<FnFlightGetLeaderPilot>(kAddrFlightGetLeaderPilot);
        auto fnGetLeaderShip  = reinterpret_cast<FnFlightGetLeaderShip>(kAddrFlightGetLeaderShip);
        auto fnRemovePilot    = reinterpret_cast<FnFlightRemovePilot>(kAddrFlightRemovePilot);
        auto fnAutoPickLeader = reinterpret_cast<FnFlightAutoPickLeader>(kAddrFlightAutoPickLeader);
        auto fnCreateFlight   = reinterpret_cast<FnGroupCreateFlight>(kAddrGroupCreateFlight);
        auto fnShipGetPilot   = reinterpret_cast<FnShipGetPilot>(kAddrShipGetPilot);

        void*    ships[kMaxSyncedFlightMembers]  = {};
        void*    pilots[kMaxSyncedFlightMembers] = {};
        uint32_t ids[kMaxSyncedFlightMembers]    = {};
        size_t   n = 0;

        const size_t limit = (memberCount < kMaxSyncedFlightMembers) ? memberCount : kMaxSyncedFlightMembers;
        for (size_t i = 0; i < limit; ++i) {
            const uint32_t netId = memberNetIds[i];
            if (netId == 0u || IsBaseMothershipNetId(netId)) continue;
            void* ship = FindCarcassByNetIdNoBodyCheckSEH(netId);
            if (!ship || ReadIsDeadSEH(ship)) continue;
            void* pilot = fnShipGetPilot(ship);
            if (!pilot) continue;
            ships[n]  = ship;
            pilots[n] = pilot;
            ids[n]    = netId;
            ++n;
        }
        if (n == 0) return false;

        void* leaderOldFlight = fnGetFlight(ships[0]);
        uint32_t curIds[kMaxSyncedFlightMembers] = {};
        size_t curCount = 0;
        if (leaderOldFlight) {
            CollectFlightMembersRawSEH(leaderOldFlight, true, curIds, curCount);
        }

        if (curCount == n && std::memcmp(curIds, ids, n * sizeof(uint32_t)) == 0) {
            return true;
        }

        bool canReuse = (leaderOldFlight != nullptr && curCount > 0);
        if (canReuse) {
            for (size_t ci = 0; ci < curCount; ++ci) {
                bool found = false;
                for (size_t ni = 0; ni < n; ++ni) {
                    if (curIds[ci] == ids[ni]) {
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    canReuse = false;
                    break;
                }
            }
        }

        void* targetFlight = nullptr;
        if (canReuse) {
            targetFlight = leaderOldFlight;
        } else {
            void* group = leaderOldFlight ? fnGetGroup(leaderOldFlight) : nullptr;
            if (!group) {
                for (size_t i = 1; i < n && !group; ++i) {
                    void* f = fnGetFlight(ships[i]);
                    if (f) group = fnGetGroup(f);
                }
            }
            if (!group) {
                const uint32_t baseStart = IsFleet1NetId(ids[0]) ? 1001u : 2001u;
                for (uint32_t probeId = baseStart; probeId <= baseStart + 6u && !group; ++probeId) {
                    void* s = FindCarcassByNetIdNoBodyCheckSEH(probeId);
                    if (!s || ReadIsDeadSEH(s)) continue;
                    void* f = fnGetFlight(s);
                    if (f) group = fnGetGroup(f);
                }
            }
            if (!group) return false;

            char fltName[48] = {};
            std::snprintf(fltName, sizeof(fltName), "MP_SYNC_FLT_%u", ++g_remoteFlightSeq);
            targetFlight = fnCreateFlight(group, fltName);
            if (!targetFlight) return false;
        }

        for (size_t i = 0; i < n; ++i) {
            void* curFlight = fnGetFlight(ships[i]);
            if (curFlight == targetFlight) {
                continue;
            }
            if (curFlight && curFlight != targetFlight) {
                fnRemovePilot(curFlight, pilots[i]);
                if (!fnGetLeaderPilot(curFlight)) {
                    fnAutoPickLeader(curFlight);
                }
            }
            g_origFlightAddPilot(targetFlight, pilots[i]);
            void** shipVtbl = *reinterpret_cast<void***>(ships[i]);
            if (shipVtbl && shipVtbl[0x50 / sizeof(void*)]) {
                auto fnOnFltChanged = reinterpret_cast<FnShipOnFlightChanged>(shipVtbl[0x50 / sizeof(void*)]);
                fnOnFltChanged(ships[i]);
            }
        }

        if (fnGetLeaderShip(targetFlight) != ships[0]) {
            g_origFlightSetLeaderPilot(targetFlight, pilots[0]);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool MpHooks::Install() {
    if (g_installed) return true;
    if (!VerifyStarWolves1PE()) return false;

    char autoBootBuf[16] = {};
    if (GetEnvironmentVariableA("SW_MP_AUTOBOOT", autoBootBuf, sizeof(autoBootBuf)) > 0 &&
        std::strcmp(autoBootBuf, "0") == 0) {
        g_autoBootEnabled = false;
    } else {
        g_autoBootEnabled = true;
    }

    if (g_autoBootEnabled) {
        EnsureEmptyArenaLevelFiles();
    }

    const MH_STATUS initSt = MH_Initialize();
    if (initSt != MH_OK && initSt != MH_ERROR_ALREADY_INITIALIZED) {
        MP_LOG_ERROR("MH_Initialize failed (%d)", static_cast<int>(initSt));
        return false;
    }

    auto hookFn = [](uintptr_t addr, void* detour, void** orig, const char* name) -> bool {
        const MH_STATUS s1 = MH_CreateHook(reinterpret_cast<void*>(addr), detour, orig);
        if (s1 != MH_OK) {
            MP_LOG_ERROR("MH_CreateHook(%s @ 0x%08X) failed (%d)", name, static_cast<uint32_t>(addr), static_cast<int>(s1));
            return false;
        }
        MP_LOG_INFO("Prepared hook %s @ 0x%08X", name, static_cast<uint32_t>(addr));
        return true;
    };

    bool ok = true;
    ok &= hookFn(kAddrSetPause,        reinterpret_cast<void*>(&Hook_SetPause),           reinterpret_cast<void**>(&g_origSetPause),        "WorldManager::SetPause");
    ok &= hookFn(kAddrPushScreen,      reinterpret_cast<void*>(&Hook_PushScreen),         reinterpret_cast<void**>(&g_origPushScreen),      "UIScreenStack::PushScreen");
    ok &= hookFn(kAddrSetState,        reinterpret_cast<void*>(&Hook_SetState),           reinterpret_cast<void**>(&g_origSetState),        "GameStateMachine::SetState");
    ok &= lobby::CreateHooks();
    ok &= hookFn(kAddrMainTick,        reinterpret_cast<void*>(&Hook_MainTick),           reinterpret_cast<void**>(&g_origMainTick),        "GameApp::MainTick");
    ok &= hookFn(kAddrCarcassApplyDmg, reinterpret_cast<void*>(&Hook_CarcassApplyDamage), reinterpret_cast<void**>(&g_origCarcassApplyDmg), "Carcass::ApplyDamage");
    ok &= hookFn(kAddrShipApplyDmg,    reinterpret_cast<void*>(&Hook_ShipApplyDamage),    reinterpret_cast<void**>(&g_origShipApplyDmg),    "Ship::ApplyDamage");
    ok &= hookFn(kAddrShipPushCmd,     reinterpret_cast<void*>(&Hook_ShipPushCommand),    reinterpret_cast<void**>(&g_origShipPushCmd),     "Ship::PushCommand");
    ok &= hookFn(kAddrSpawnShot,       reinterpret_cast<void*>(&Hook_SpawnShot),           reinterpret_cast<void**>(&g_origSpawnShot),       "ProjectileManager::SpawnShot");
    ok &= hookFn(kAddrMissileLaunch,       reinterpret_cast<void*>(&Hook_MissileLaunch),           reinterpret_cast<void**>(&g_origMissileLaunch),   "MissileLaunch");
    ok &= hookFn(kAddrCreateFloatMod,      reinterpret_cast<void*>(&Hook_CreateFloatingModule),      reinterpret_cast<void**>(&g_origCreateFloatMod),  "ModuleFactory::CreateFloatingModule");
    ok &= hookFn(kAddrComplexSpecExecBase, reinterpret_cast<void*>(&Hook_ComplexSpecialExecuteBase), reinterpret_cast<void**>(&g_origComplexSpecBase), "ComplexSpecialAction::ExecuteBase");
    ok &= hookFn(kAddrSimpleSpecExecBase,  reinterpret_cast<void*>(&Hook_SimpleSpecialExecuteBase),  reinterpret_cast<void**>(&g_origSimpleSpecBase),  "SimpleSpecialAction::ExecuteBase");
    ok &= hookFn(kAddrShipAttachedRadarCollect, reinterpret_cast<void*>(&Hook_ShipAttachedRadarCollect), reinterpret_cast<void**>(&g_origShipAttachedRadarCollect), "ShipAttachedRadar::CollectVisible");
    ok &= hookFn(kAddrPopScreen,                reinterpret_cast<void*>(&Hook_PopScreen),                reinterpret_cast<void**>(&g_origPopScreen),                "UIScreenStack::PopScreen");
    ok &= hookFn(kAddrBaseWindow2Init,          reinterpret_cast<void*>(&Hook_BaseWindow2Init),          reinterpret_cast<void**>(&g_origBaseWindow2Init),          "BaseWindow2::Init");
    ok &= hookFn(kAddrSetCurrentTradeStation,   reinterpret_cast<void*>(&Hook_SetCurrentTradeStation),   reinterpret_cast<void**>(&g_origSetCurrentTradeStation),   "PlayerTeam::SetCurrentTradeStation");
    ok &= hookFn(kAddrGetCurrentState,          reinterpret_cast<void*>(&Hook_GetCurrentState),          reinterpret_cast<void**>(&g_origGetCurrentState),          "GameStateMachine::GetCurrentState");
    ok &= hookFn(kAddrHangarLaunchShip,         reinterpret_cast<void*>(&Hook_HangarLaunchShip),         reinterpret_cast<void**>(&g_origHangarLaunchShip),         "BigShipHangar::LaunchShip");
    ok &= hookFn(kAddrHangarPlaceShip,          reinterpret_cast<void*>(&Hook_HangarPlaceShip),          reinterpret_cast<void**>(&g_origHangarPlaceShip),          "BigShipHangar::PlaceShipToHangar");
    ok &= hookFn(kAddrResolveVoicePath,         reinterpret_cast<void*>(&Hook_ResolveVoicePath),         reinterpret_cast<void**>(&g_origResolveVoicePath),         "Sound::ResolveVoicePath");
    ok &= hookFn(kAddrFlightAddPilot,            reinterpret_cast<void*>(&Hook_FlightAddPilot),            reinterpret_cast<void**>(&g_origFlightAddPilot),            "Flight::AddPilot");
    ok &= hookFn(kAddrFlightSetLeaderPilot,      reinterpret_cast<void*>(&Hook_FlightSetLeaderPilot),      reinterpret_cast<void**>(&g_origFlightSetLeaderPilot),      "Flight::SetLeaderPilot");
    ok &= hookFn(kAddrFlightIsVisible,           reinterpret_cast<void*>(&Hook_FlightIsVisible),           reinterpret_cast<void**>(&g_origFlightIsVisible),           "Flight::IsVisible");
    ok &= hookFn(kAddrContactBadgeUpdate,        reinterpret_cast<void*>(&Hook_ContactBadgeUpdate),        reinterpret_cast<void**>(&g_origContactBadgeUpdate),        "ContactFlightBadge::Update");
    ok &= hookFn(kAddrContactsPanelAddBadge,     reinterpret_cast<void*>(&Hook_ContactsPanelAddBadge),     reinterpret_cast<void**>(&g_origContactsPanelAddBadge),     "ContactsPanel::AddFlightBadge");
    ok &= hookFn(kAddrContactsPanelTick,         reinterpret_cast<void*>(&Hook_ContactsPanelTick),         reinterpret_cast<void**>(&g_origContactsPanelTick),         "ContactsPanel::Tick");
    ok &= hookFn(kAddrFlightMemberSetRole,       reinterpret_cast<void*>(&Hook_FlightMemberSetRole),       reinterpret_cast<void**>(&g_origFlightMemberSetRole),       "FlightMember::SetRole");
    ok &= hookFn(kAddrWeaponEnable,              reinterpret_cast<void*>(&Hook_WeaponEnable),              reinterpret_cast<void**>(&g_origWeaponEnable),              "WeaponModule::Enable");
    ok &= hookFn(kAddrWeaponDisable,             reinterpret_cast<void*>(&Hook_WeaponDisable),             reinterpret_cast<void**>(&g_origWeaponDisable),             "WeaponModule::Disable");

    const MH_STATUS enAll = MH_EnableHook(MH_ALL_HOOKS);
    if (enAll != MH_OK) {
        MP_LOG_ERROR("MH_EnableHook(MH_ALL_HOOKS) failed (%d)", static_cast<int>(enAll));
        ok = false;
    } else {
        MP_LOG_INFO("All engine hooks enabled cleanly (batched)");
    }
    ok &= EscapePodHooks::Install();
    ok &= CampaignHooks::Install();

    static constexpr uint8_t kExpectedPeek[9] = { 0xA1, 0x68, 0x45, 0x6D, 0x00, 0x85, 0xC0, 0x74, 0x11 };
    static constexpr uint8_t kExpectedTick[9] = { 0xA1, 0x68, 0x45, 0x6D, 0x00, 0x85, 0xC0, 0x74, 0x40 };
    g_bgPatchedPeek = ApplyNop2Patch(kAddrPeekMsgBranch,  kExpectedPeek, kAddrPeekMsgBranch + 7);
    g_bgPatchedTick = ApplyNop2Patch(kAddrMainTickBranch, kExpectedTick, kAddrMainTickBranch + 7);
    if (g_bgPatchedPeek && g_bgPatchedTick) {
        MP_LOG_INFO("Enabled background simulation patch (0x00492817 & 0x0049285E)");
    }

    g_mouseCoopPatched = ApplyMouseCoopNonExclusivePatch();
    if (g_mouseCoopPatched) {
        MP_LOG_INFO("Patched mouse DirectInput coop constant (0x006455C8: DISCL_EXCLUSIVE -> DISCL_NONEXCLUSIVE)");
    }

    g_installed = ok;
    return ok;
}

void MpHooks::Uninstall() {
    if (!g_installed) return;
    if (g_mouseCoopPatched) {
        RestoreMouseCoopPatch();
        g_mouseCoopPatched = false;
    }
    if (g_bgPatchedPeek) {
        RestoreJz2Patch(kAddrPeekMsgBranch + 7, 0x11);
        g_bgPatchedPeek = false;
    }
    if (g_bgPatchedTick) {
        RestoreJz2Patch(kAddrMainTickBranch + 7, 0x40);
        g_bgPatchedTick = false;
    }
    g_coopRadarSharingActive.store(false);
    g_coopRadarScanLogged.store(false);
    MpHooks::ResetDockingStationState();
    g_registeredLuaState = nullptr;
    g_lobbyMenuLocPatched = false;
    MH_DisableHook(reinterpret_cast<void*>(kAddrWeaponDisable));
    MH_DisableHook(reinterpret_cast<void*>(kAddrWeaponEnable));
    MH_DisableHook(reinterpret_cast<void*>(kAddrFlightMemberSetRole));
    MH_DisableHook(reinterpret_cast<void*>(kAddrHangarPlaceShip));
    MH_DisableHook(reinterpret_cast<void*>(kAddrHangarLaunchShip));
    MH_DisableHook(reinterpret_cast<void*>(kAddrGetCurrentState));
    MH_DisableHook(reinterpret_cast<void*>(kAddrSetCurrentTradeStation));
    MH_DisableHook(reinterpret_cast<void*>(kAddrBaseWindow2Init));
    MH_DisableHook(reinterpret_cast<void*>(kAddrPopScreen));
    MH_DisableHook(reinterpret_cast<void*>(kAddrShipAttachedRadarCollect));
    MH_DisableHook(reinterpret_cast<void*>(kAddrSimpleSpecExecBase));
    MH_DisableHook(reinterpret_cast<void*>(kAddrComplexSpecExecBase));
    MH_DisableHook(reinterpret_cast<void*>(kAddrCreateFloatMod));
    MH_DisableHook(reinterpret_cast<void*>(kAddrMissileLaunch));
    MH_DisableHook(reinterpret_cast<void*>(kAddrSpawnShot));
    MH_DisableHook(reinterpret_cast<void*>(kAddrShipPushCmd));
    MH_DisableHook(reinterpret_cast<void*>(kAddrShipApplyDmg));
    MH_DisableHook(reinterpret_cast<void*>(kAddrCarcassApplyDmg));
    lobby::RemoveHooks();
    MH_DisableHook(reinterpret_cast<void*>(kAddrSetState));
    MH_DisableHook(reinterpret_cast<void*>(kAddrPushScreen));
    MH_DisableHook(reinterpret_cast<void*>(kAddrSetPause));
    MH_DisableHook(reinterpret_cast<void*>(kAddrMainTick));
    g_lastContactsPanelSyncMs = 0;
    MH_DisableHook(reinterpret_cast<void*>(kAddrContactsPanelTick));
    MH_DisableHook(reinterpret_cast<void*>(kAddrContactsPanelAddBadge));
    MH_DisableHook(reinterpret_cast<void*>(kAddrContactBadgeUpdate));
    MH_DisableHook(reinterpret_cast<void*>(kAddrFlightIsVisible));
    MH_DisableHook(reinterpret_cast<void*>(kAddrFlightSetLeaderPilot));
    MH_DisableHook(reinterpret_cast<void*>(kAddrFlightAddPilot));
    g_installed = false;
    CampaignHooks::Shutdown();
    EscapePodHooks::Shutdown();
    MH_Uninitialize();
    g_worldMgr = nullptr;
    g_projMgr = nullptr;
    g_hostLocalIdToNetId.clear();
    g_lootNameByPtr.clear();
}

bool MpHooks::IsInstalled() {
    return g_installed;
}

bool MpHooks::ApplyRemotePause(int32_t mode, const char* actorName) {
    if (!g_installed || !g_origSetPause || mode < 0 || mode > 3) {
        return false;
    }
    void* wm = ResolveWorldManager();
    if (!wm) {
        MP_LOG_ERROR("ApplyRemotePause(%d): WorldManager not initialized yet", mode);
        return false;
    }

    if (actorName && actorName[0]) {
        UpdatePauseHudAttribution(actorName);
    }
    g_applyingRemotePause = true;
    g_currentPauseMode.store(mode, std::memory_order_release);
    g_origSetPause(wm, mode);
    g_applyingRemotePause = false;
    return true;
}

static void OutputToScreenLogSEH(const char* cp1250, float durationSec) {
    if (!cp1250 || !cp1250[0]) return;
    __try {
        void* root = *reinterpret_cast<void* const*>(kAddrGlobalRoot);
        if (!root) return;
        void* iface = *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(root) + 4);
        if (!iface) return;
        using FnOutputToScreenLog = void(__thiscall*)(void*, const char*, float);
        reinterpret_cast<FnOutputToScreenLog>(kAddrOutputToScreenLog)(iface, cp1250, durationSec);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void MpHooks::ShowInGameMessage(const std::string& utf8Text, float durationSec) {
    if (utf8Text.empty()) return;
    std::string clean = utf8Text;
    std::replace(clean.begin(), clean.end(), '|', '/');
    const size_t first = clean.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return;
    const size_t last = clean.find_last_not_of(" \t\r\n");
    clean = clean.substr(first, last - first + 1);
    if (clean.empty()) return;
    const std::string cp1250 = Utf8ToCp1250(clean);
    if (!cp1250.empty()) {
        OutputToScreenLogSEH(cp1250.c_str(), durationSec);
    }
}

static uint32_t CleanupLivePortalGlowsSEH() {
    uint32_t marked = 0;
    __try {
        void* root = *reinterpret_cast<void* const*>(kAddrGlobalRoot);
        if (!root) return 0;
        void* sceneMgr = *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(root) + 0x18);
        if (!sceneMgr) return 0;
        void* bucket = *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(sceneMgr) + kPortalGlowBucketOffset);
        if (!bucket) return 0;
        void* node = *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(bucket) + 0x08);
        for (uint32_t guard = 0; node && guard < 1024u; ++guard) {
            void* entity = *reinterpret_cast<void* const*>(node);
            if (entity && *reinterpret_cast<const uint32_t*>(entity) == kVtblPortalGlow) {
                *reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(entity) + 0x10) = 1u;
                ++marked;
            }
            node = *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(node) + 0x08);
        }
        if (marked > 0u) {
            using FnBucketDeleteMarked = void(__thiscall*)(void*);
            reinterpret_cast<FnBucketDeleteMarked>(kAddrBucketDeleteMarked)(bucket);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
    return marked;
}

uint32_t MpHooks::CleanupStaleLevelEffects() {
    const uint32_t count = CleanupLivePortalGlowsSEH();
    if (count > 0u) {
        MP_LOG_INFO("[CLEANUP] Destroyed %u active PortalGlow effect(s) before level transition", count);
    }
    return count;
}

void MpHooks::RestorePauseHudLabels() {
    if (!g_pauseLocAttributed || !g_origPauseLocCached) return;
    for (size_t i = 0; i < 3; ++i) {
        if (!g_origPauseLoc[i].empty()) {
            PatchLocMapEntrySEH(kPauseLocKeys[i], g_origPauseLoc[i].c_str());
        }
    }
    g_pauseLocAttributed = false;
}

int32_t MpHooks::GetCurrentPauseMode() {
    return g_currentPauseMode.load(std::memory_order_acquire);
}

uint32_t MpHooks::CountLiveCarcasses() {
    uintptr_t node = GetCarcassListHeadSEH();
    uint32_t alive = 0;
    uint32_t guard = 0;
    while (node && guard < 4096u) {
        uintptr_t carcass = 0, nextNode = 0;
        if (!TryStepCarcassNodeSEH(node, carcass, nextNode)) break;
        LiveShipState st{};
        if (TryReadShipStateSEH(carcass, false, st) && !st.bDead) {
            ++alive;
        }
        node = nextNode;
        ++guard;
    }
    return alive;
}

void MpHooks::CollectShipStates(std::vector<LiveShipState>& outStates, bool arenaOnly) {
    outStates.clear();
    g_hostLocalIdToNetId.clear();
    uintptr_t node = GetCarcassListHeadSEH();
    uint32_t guard = 0;
    while (node && guard < 4096u) {
        uintptr_t carcass = 0, nextNode = 0;
        if (!TryStepCarcassNodeSEH(node, carcass, nextNode)) break;
        LiveShipState st{};
        if (TryReadShipStateSEH(carcass, arenaOnly, st)) {
            outStates.push_back(st);
            const uint32_t localId = ReadLocalEntityIdSEH(carcass);
            if (localId != 0u) {
                g_hostLocalIdToNetId[localId] = st.entityId;
            }
        }
        node = nextNode;
        ++guard;
    }
}

void MpHooks::BuildEntityMap(std::unordered_map<uint32_t, void*>& outMap, bool arenaOnly) {
    outMap.clear();
    uintptr_t node = GetCarcassListHeadSEH();
    uint32_t guard = 0;
    while (node && guard < 4096u) {
        uintptr_t carcass = 0, nextNode = 0;
        if (!TryStepCarcassNodeSEH(node, carcass, nextNode)) break;
        uint32_t id = 0;
        if (TryReadCarcassNetIdSEH(carcass, arenaOnly, id) ||
            (IsShipCarcassSEH(carcass) && IsShipDockedSEH(reinterpret_cast<void*>(carcass)) &&
             TryReadCarcassNetIdNoBodyCheckSEH(carcass, arenaOnly, id))) {
            outMap[id] = reinterpret_cast<void*>(carcass);
        }
        node = nextNode;
        ++guard;
    }
}

bool MpHooks::ReadShipTransform(void* carcass, float outPos[3], float outQuat[4]) {
    return TryReadShipTransformSEH(carcass, outPos, outQuat);
}

void MpHooks::ApplyShipTransformAndHp(void* carcass, const float pos[3], const float quat[4],
                                      float curHP, float curShield, bool hasShield, bool remoteDead) {
    ApplyShipTransformAndHpSEH(carcass, pos, quat, curHP, curShield, hasShield, remoteDead);
}

bool MpHooks::KillShipNative(void* carcass) {
    g_applyingRemoteDeath = true;
    const bool killed = KillShipNativeSEH(carcass);
    g_applyingRemoteDeath = false;
    return killed;
}

bool MpHooks::IsShipDocked(void* carcass) {
    return IsShipDockedSEH(carcass);
}

namespace {
void DeselectShipSEH(void* ship) {
    __try {
        if (!ship) return;
        uint8_t* root = *reinterpret_cast<uint8_t* const*>(kAddrGlobalRoot);
        void* selMgr = root ? *reinterpret_cast<void* const*>(root + 0x04) : nullptr;
        if (!selMgr) return;
        reinterpret_cast<FnDeselectShip>(kAddrDeselectShip)(selMgr, ship);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void EmitFlightDockEventSEH(void* ship) {
    __try {
        if (!ship) return;
        void* flight = reinterpret_cast<FnShipGetFlight>(kAddrShipGetFlight)(ship);
        if (!flight) return;
        const uint32_t shipEntityId = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(ship) + 0x94);
        void* eventBus = reinterpret_cast<uint8_t*>(flight) + 0xA0;
        void** vtbl = *reinterpret_cast<void***>(eventBus);
        if (!vtbl || !vtbl[3]) return;
        const uint32_t ev[4] = { 5u, 0u, shipEntityId, 1u };
        reinterpret_cast<FnEventBusEmit>(vtbl[3])(eventBus, ev);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}
} // namespace

bool MpHooks::ForceDockShipNative(uint32_t shipNetId, void* ship, bool silent) {
    if (!ship || !g_origHangarPlaceShip || IsShipDockedSEH(ship)) {
        return false;
    }
    const uint32_t baseNetId = IsFleet1NetId(shipNetId) ? 1001u
                             : (IsFleet2NetId(shipNetId) ? 2001u : 0u);
    if (baseNetId == 0u) return false;
    void* baseShip = FindCarcassByNetIdNoBodyCheckSEH(baseNetId);
    void* hangar = ReadBigShipHangarSEH(baseShip);
    if (!hangar) return false;

    DeselectShipSEH(ship);
    g_applyingRemoteDock = true;
    const int32_t res = g_origHangarPlaceShip(hangar, ship, silent ? 1 : 0);
    g_applyingRemoteDock = false;
    ResetLaunchControllerBayLockSEH(hangar, false);
    if (res != 0) {
        EmitFlightDockEventSEH(ship);
    }
    return res != 0;
}

bool MpHooks::ForceUndockShipNative(uint32_t shipNetId, void* ship) {
    if (!ship || !g_origHangarLaunchShip) {
        return false;
    }
    const uint32_t baseNetId = IsFleet1NetId(shipNetId) ? 1001u
                             : (IsFleet2NetId(shipNetId) ? 2001u : 0u);
    if (baseNetId == 0u) return false;
    void* baseShip = FindCarcassByNetIdNoBodyCheckSEH(baseNetId);
    void* hangar = ReadBigShipHangarSEH(baseShip);
    if (!hangar) return false;

    const int32_t slotIdx = HangarFindShipSlotSEH(hangar, ship);
    if (slotIdx < 0) return false;

    ResetLaunchControllerBayLockSEH(hangar, true);
    g_applyingRemoteDock = true;
    const int32_t res = g_origHangarLaunchShip(hangar, slotIdx);
    g_applyingRemoteDock = false;
    return res != 0;
}

void MpHooks::UpdateDockedShipVitals(void* carcass, float curHP, float curShield, bool hasShield) {
    UpdateDockedShipVitalsSEH(carcass, curHP, curShield, hasShield);
}

bool MpHooks::ExecuteRemoteOrder(void* ship, OrderType orderType, void* targetShip, const float destPos[3], uint32_t moveFlags) {
    g_applyingRemoteOrder = true;
    const bool ok = ExecuteRemoteOrderSEH(ship, orderType, targetShip, destPos, moveFlags);
    g_applyingRemoteOrder = false;
    return ok;
}

bool MpHooks::ExecuteRemoteRoundPatrol(void* ship, const MsgRoundPatrolOrder& msg) {
    g_applyingRemoteOrder = true;
    const bool ok = ExecuteRemoteRoundPatrolSEH(ship, msg);
    g_applyingRemoteOrder = false;
    return ok;
}

bool MpHooks::ApplyRemoteWingRole(void* ship, int32_t role) {
    g_applyingRemoteStance = true;
    const bool ok = ApplyRemoteWingRoleSEH(ship, role);
    g_applyingRemoteStance = false;
    return ok;
}

bool MpHooks::ApplyRemoteWeaponToggle(void* ship, uint8_t slotIndex, bool enabled) {
    g_applyingRemoteStance = true;
    const bool ok = ApplyRemoteWeaponToggleSEH(ship, slotIndex, enabled);
    g_applyingRemoteStance = false;
    return ok;
}

bool MpHooks::CollectShipCombatHudState(void* ship, uint32_t shipId, MsgShipCombatHudSync& outMsg) {
    return CollectShipCombatHudStateSEH(ship, shipId, outMsg);
}

bool MpHooks::ApplyRemoteShipCombatHudState(void* ship, const MsgShipCombatHudSync& msg) {
    return ApplyRemoteShipCombatHudStateSEH(ship, msg);
}

bool MpHooks::ReplayWeaponShot(const MsgWeaponShot& msg, void* localShooterShip) {
    void* projMgr = ResolveProjectileManager();
    if (!projMgr || !g_origSpawnShot) {
        return false;
    }
    EngineRefPoint refPt{};
    refPt.lastSoundTime = -9999.0f;
    refPt.parentNode = nullptr;
    refPt.pos[0] = msg.pos[0]; refPt.pos[1] = msg.pos[1]; refPt.pos[2] = msg.pos[2];
    refPt.quat[0] = msg.quat[0]; refPt.quat[1] = msg.quat[1]; refPt.quat[2] = msg.quat[2]; refPt.quat[3] = msg.quat[3];
    const uint32_t localShooterId = localShooterShip ? ReadLocalEntityIdSEH(reinterpret_cast<uintptr_t>(localShooterShip)) : 0u;
    g_applyingRemoteShot = true;
    const bool ok = ReplayWeaponShotSEH(projMgr, &refPt, msg, localShooterId);
    g_applyingRemoteShot = false;
    return ok;
}

bool MpHooks::ReplayMissileLaunch(const MsgMissileLaunch& msg, void* localOwnerShip, void* localTargetShip) {
    if (!g_origMissileLaunch || !localOwnerShip ||
        !msg.rocketName[0] || !msg.guidanceName[0] || !msg.warheadName[0]) {
        return false;
    }
    g_applyingRemoteShot = true;
    const bool ok = ReplayMissileLaunchSEH(msg, localOwnerShip, localTargetShip);
    g_applyingRemoteShot = false;
    return ok;
}

bool MpHooks::ExecuteRemoteSpecial(void* casterShip, void* targetShip, uint32_t actionType, bool isComplex, bool isClientReplay) {
    if (!casterShip || !g_origComplexSpecBase || !g_origSimpleSpecBase) {
        return false;
    }
    g_applyingRemoteSpecial = true;
    const bool ok = ExecuteRemoteSpecialSEH(casterShip, targetShip, actionType, isComplex, isClientReplay);
    g_applyingRemoteSpecial = false;
    return ok;
}

bool MpHooks::RunLuaString(const char* luaCode) {
    const int rc = RunLuaStringSEH(luaCode);
    if (rc != 0) {
        MP_LOG_ERROR("RunLuaString failed (rc=%d)", rc);
        return false;
    }
    return true;
}

bool MpHooks::SpawnSkirmishArena(uint32_t arenaSeq, ArenaPreset preset, bool isHost, const float center[3]) {
    g_lootNameByPtr.clear();
    struct ArenaShipSpec {
        const char* hull;
        const char* pilot;
        float       xDist;
        float       zOff;
        bool        ownFlight;
    };

    static constexpr ArenaShipSpec kFighters4v4[] = {
        { "Excalibur_pl1", "PirateCaptain", 140.0f, -27.0f, false },
        { "Naginata_pl1",  "PirateTough",   140.0f,  -9.0f, false },
        { "Naginata_pl1",  "PirateTough",   140.0f,   9.0f, false },
        { "Yari_pl1",      "PirateTough",   140.0f,  27.0f, false },
    };
    static constexpr ArenaShipSpec kMothershipEscort[] = {
        { "Mothership",     "PirateAdmiral", 185.0f,   0.0f, true  },
        { "Excalibur_pl2",  "NAVYAce",       135.0f, -30.0f, false },
        { "Naginata_pl2",   "NAVYOfficer",   135.0f, -10.0f, false },
        { "Raptor_pl1",     "NAVYOfficer",   135.0f,  10.0f, false },
        { "Hammerhead_pl1", "NAVYPilot",     135.0f,  30.0f, false },
    };
    static constexpr ArenaShipSpec kMissileHeavy4v4[] = {
        { "Gunslinger_pl2", "NAVYAce",     175.0f, -33.0f, false },
        { "Tiger_pl1",      "NAVYAce",     175.0f, -11.0f, false },
        { "Bident_pl1",     "NAVYOfficer", 175.0f,  11.0f, false },
        { "Hrimturs_nav3",  "NAVYOfficer", 175.0f,  33.0f, false },
    };
    static constexpr ArenaShipSpec kCorvetteClash4v4[] = {
        { "Butcher_pl1",    "PirateAdmiral", 205.0f, -24.0f, true  },
        { "Cavalier_pat1",  "NAVYAce",       205.0f,  24.0f, true  },
        { "Trident_uss1",   "NAVYAce",       160.0f, -18.0f, false },
        { "Gunslinger_pl2", "NAVYOfficer",   160.0f,  18.0f, false },
    };

    const ArenaShipSpec* specs = kFighters4v4;
    size_t count = sizeof(kFighters4v4) / sizeof(kFighters4v4[0]);
    const ArenaPreset safePreset = ClampArenaPreset(static_cast<uint8_t>(preset));
    if (safePreset == ArenaPreset::CoopPirateWaves) {
        static constexpr ArenaShipSpec kCoopFleet[] = {
            { "Mothership",     "PirateAdmiral", 0.0f,  0.0f, true  },
            { "Excalibur_pl2",  "NAVYAce",       0.0f, 45.0f, false },
            { "Naginata_pl2",   "NAVYOfficer",   0.0f, 45.0f, false },
            { "Raptor_pl1",     "NAVYOfficer",   0.0f, 45.0f, false },
            { "Hammerhead_pl1", "NAVYPilot",     0.0f, 45.0f, false },
        };
        const size_t n = sizeof(kCoopFleet) / sizeof(kCoopFleet[0]);
        FleetTransfer::ClearRuntimeHullTemplates();
        std::string lua;
        lua.reserve(4096);
        char hdrBuf[2048] = {};
        std::snprintf(
            hdrBuf, sizeof(hdrBuf),
            "local cx, cy, cz = %.1f, %.1f, %.1f\n"
            "if mp_ships and mp_ship_count then\n"
            "  for i = 1, mp_ship_count do\n"
            "    if mp_ships[i] and mp_ships[i]:IsAlive() then mp_ships[i]:SetHP(0) end\n"
            "  end\n"
            "end\n"
            "mp_ships = {}\n"
            "mp_ship_count = %zu\n"
            "mp_base1 = nil\n"
            "mp_base2 = nil\n"
            "local pTeam = CreateTeam(PLAYER_TEAM)\n"
            "local pGrp  = pTeam:CreateGroup(PLAYER_GROUP)\n"
            "if mp_ally_radars and mp_ally_radar_count then\n"
            "  for i = 1, mp_ally_radar_count do\n"
            "    if mp_ally_radars[i] then pGrp:DeleteRadar(mp_ally_radars[i]) end\n"
            "  end\n"
            "end\n"
            "mp_ally_radars = {}\n"
            "mp_ally_radar_count = 0\n"
            "local aTeam = CreateTeam(\"MP_Ally_Team\")\n"
            "local aGrp  = aTeam:CreateGroup(\"MP_Ally_Group\")\n"
            "local eTeam = CreateTeam(\"MP_Enemy_Team\")\n"
            "local eGrp  = eTeam:CreateGroup(\"MP_Enemy_Group\")\n"
            "mp_enemy_grp = eGrp\n"
            "SetInitTeamRelation(pTeam, aTeam, RELATION_FRIEND)\n"
            "SetInitTeamRelation(aTeam, pTeam, RELATION_FRIEND)\n"
            "SetGroupRelation(pGrp, aGrp, RELATION_FRIEND)\n"
            "SetGroupRelation(aGrp, pGrp, RELATION_FRIEND)\n"
            "SetInitTeamRelation(pTeam, eTeam, RELATION_WAR)\n"
            "SetInitTeamRelation(eTeam, pTeam, RELATION_WAR)\n"
            "SetGroupRelation(pGrp, eGrp, RELATION_WAR)\n"
            "SetGroupRelation(eGrp, pGrp, RELATION_WAR)\n"
            "SetInitTeamRelation(aTeam, eTeam, RELATION_WAR)\n"
            "SetInitTeamRelation(eTeam, aTeam, RELATION_WAR)\n"
            "SetGroupRelation(aGrp, eGrp, RELATION_WAR)\n"
            "SetGroupRelation(eGrp, aGrp, RELATION_WAR)\n"
            "local isHost = %d\n"
            "local grp1, grp2\n"
            "if isHost == 1 then grp1 = pGrp; grp2 = aGrp else grp1 = aGrp; grp2 = pGrp end\n"
            "mp_grp1 = grp1; mp_grp2 = grp2; mp_pilots1 = {}; mp_pilots2 = {}\n"
            "local flt1 = nil\n"
            "local flt2 = nil\n"
            "local focusShip = nil\n",
            center[0], center[1], center[2],
            n * 2u,
            isHost ? 1 : 0);
        lua += hdrBuf;

        for (size_t i = 0; i < n; ++i) {
            const ArenaShipSpec& sp = kCoopFleet[i];
            const size_t idx1 = i + 1u;
            const size_t idx2 = n + i + 1u;
            const float x1 = (i == 0) ? -65.0f : (-110.0f + static_cast<float>(i) * 18.0f);
            const float x2 = (i == 0) ?  65.0f : (  20.0f + static_cast<float>(i) * 18.0f);
            char fltLine1[192] = {};
            char fltLine2[192] = {};
            if (sp.ownFlight) {
                std::snprintf(fltLine1, sizeof(fltLine1),
                              "  local bname1 = (isHost == 1) and PLAYER_MOTHERSHIP or \"MP_P1_BASE_%u\"\n"
                              "  local cf1 = grp1:CreateFlight(bname1); cf1:AddShip(s1_%zu)\n"
                              "  mp_base1 = s1_%zu\n",
                              arenaSeq, idx1, idx1);
                std::snprintf(fltLine2, sizeof(fltLine2),
                              "  local bname2 = (isHost == 0) and PLAYER_MOTHERSHIP or \"MP_P2_BASE_%u\"\n"
                              "  local cf2 = grp2:CreateFlight(bname2); cf2:AddShip(s2_%zu)\n"
                              "  mp_base2 = s2_%zu\n",
                              arenaSeq, idx2, idx2);
            } else {
                std::snprintf(fltLine1, sizeof(fltLine1),
                              "  if not flt1 then flt1 = grp1:CreateFlight(\"MP_P1_%u\") end\n  flt1:AddShip(s1_%zu)\n",
                              arenaSeq, idx1);
                std::snprintf(fltLine2, sizeof(fltLine2),
                              "  if not flt2 then flt2 = grp2:CreateFlight(\"MP_P2_%u\") end\n  flt2:AddShip(s2_%zu)\n",
                              arenaSeq, idx2);
            }

            char tagBuf[32] = {};
            std::snprintf(tagBuf, sizeof(tagBuf), "MP_%u", static_cast<unsigned>(1001u + i));
            FleetTransfer::RegisterRuntimeHullTemplate(tagBuf, sp.hull);
            std::snprintf(tagBuf, sizeof(tagBuf), "MP_%u", static_cast<unsigned>(2001u + i));
            FleetTransfer::RegisterRuntimeHullTemplate(tagBuf, sp.hull);

            char lineBuf[1024] = {};
            std::snprintf(
                lineBuf, sizeof(lineBuf),
                "local s1_%zu = CreateCarcass(\"%s\", Vector3(cx + (%.1f), cy, cz + (%.1f)), Vector3(0, 0, 1))\n"
                "if s1_%zu then\n"
                "  s1_%zu:SetName(\"MP_%u\")\n"
                "  local pl1 = CreatePilot(\"%s\")\n"
                "  if pl1 then mp_pilots1[\"%s\"] = pl1; s1_%zu:AssignPilot(pl1) end\n"
                "%s"
                "  mp_ships[%zu] = s1_%zu\n"
                "  if isHost == 0 then local r = pGrp:CreateShipAttachedRadar(s1_%zu); if r then mp_ally_radar_count = mp_ally_radar_count + 1; mp_ally_radars[mp_ally_radar_count] = r end end\n"
                "  if isHost == 1 and not focusShip then focusShip = s1_%zu end\n"
                "end\n",
                idx1, sp.hull, x1, sp.zOff,
                idx1, idx1, static_cast<unsigned>(1001u + i),
                sp.pilot, sp.pilot, idx1,
                fltLine1,
                idx1, idx1, idx1, idx1);
            lua += lineBuf;

            std::snprintf(
                lineBuf, sizeof(lineBuf),
                "local s2_%zu = CreateCarcass(\"%s\", Vector3(cx + (%.1f), cy, cz + (%.1f)), Vector3(0, 0, 1))\n"
                "if s2_%zu then\n"
                "  s2_%zu:SetName(\"MP_%u\")\n"
                "  local pl2 = CreatePilot(\"%s\")\n"
                "  if pl2 then mp_pilots2[\"%s\"] = pl2; s2_%zu:AssignPilot(pl2) end\n"
                "%s"
                "  mp_ships[%zu] = s2_%zu\n"
                "  if isHost == 1 then local r = pGrp:CreateShipAttachedRadar(s2_%zu); if r then mp_ally_radar_count = mp_ally_radar_count + 1; mp_ally_radars[mp_ally_radar_count] = r end end\n"
                "  if isHost == 0 and not focusShip then focusShip = s2_%zu end\n"
                "end\n",
                idx2, sp.hull, x2, sp.zOff,
                idx2, idx2, static_cast<unsigned>(2001u + i),
                sp.pilot, sp.pilot, idx2,
                fltLine2,
                idx2, idx2, idx2, idx2);
            lua += lineBuf;
        }

        lua += "if flt1 then flt1:SetFormation(\"shipFormation\") end\n";
        lua += "if flt2 then flt2:SetFormation(\"shipFormation\") end\n";
        lua += "if focusShip then FocusOn(focusShip, Vector3(0, 0.4, -1)) end\n";

        g_coopRadarSharingActive.store(true);
        g_coopRadarScanLogged.store(false);
        g_applyingRemoteDeath = true;
        g_applyingRemoteFlight = true;
        const bool ok = RunLuaString(lua.c_str());
        g_applyingRemoteFlight = false;
        g_applyingRemoteDeath = false;
        if (ok) {
            MP_LOG_INFO("[CO-OP] Spawned Allied Bases #%u (%s side = Player, shared ally radar attached)",
                        arenaSeq, isHost ? "Host Base1" : "Client Base2");
        }
        return ok;
    }

    switch (safePreset) {
    case ArenaPreset::MothershipEscort:
        specs = kMothershipEscort;
        count = sizeof(kMothershipEscort) / sizeof(kMothershipEscort[0]);
        break;
    case ArenaPreset::MissileHeavy4v4:
        specs = kMissileHeavy4v4;
        count = sizeof(kMissileHeavy4v4) / sizeof(kMissileHeavy4v4[0]);
        break;
    case ArenaPreset::CorvetteClash4v4:
        specs = kCorvetteClash4v4;
        count = sizeof(kCorvetteClash4v4) / sizeof(kCorvetteClash4v4[0]);
        break;
    default:
        break;
    }

    std::string lua;
    lua.reserve(4096);
    char hdrBuf[1536] = {};
    std::snprintf(
        hdrBuf, sizeof(hdrBuf),
        "local cx, cy, cz = %.1f, %.1f, %.1f\n"
        "if mp_ships and mp_ship_count then\n"
        "  for i = 1, mp_ship_count do\n"
        "    if mp_ships[i] and mp_ships[i]:IsAlive() then mp_ships[i]:SetHP(0) end\n"
        "  end\n"
        "end\n"
        "mp_ships = {}\n"
        "mp_ship_count = %zu\n"
        "local pTeam = CreateTeam(PLAYER_TEAM)\n"
        "local pGrp  = pTeam:CreateGroup(PLAYER_GROUP)\n"
        "if mp_ally_radars and mp_ally_radar_count then\n"
        "  for i = 1, mp_ally_radar_count do\n"
        "    if mp_ally_radars[i] then pGrp:DeleteRadar(mp_ally_radars[i]) end\n"
        "  end\n"
        "end\n"
        "mp_ally_radars = {}\n"
        "mp_ally_radar_count = 0\n"
        "local eTeam = CreateTeam(\"MP_Enemy_Team\")\n"
        "local eGrp  = eTeam:CreateGroup(\"MP_Enemy_Group\")\n"
        "SetInitTeamRelation(pTeam, eTeam, RELATION_WAR)\n"
        "SetInitTeamRelation(eTeam, pTeam, RELATION_WAR)\n"
        "SetGroupRelation(pGrp, eGrp, RELATION_WAR)\n"
        "SetGroupRelation(eGrp, pGrp, RELATION_WAR)\n"
        "local isHost = %d\n"
        "local grp1, grp2\n"
        "if isHost == 1 then grp1 = pGrp; grp2 = eGrp else grp1 = eGrp; grp2 = pGrp end\n"
        "local flt1 = nil\n"
        "local flt2 = nil\n"
        "local focusShip = nil\n",
        center[0], center[1], center[2],
        count * 2u,
        isHost ? 1 : 0);
    lua += hdrBuf;

    for (size_t i = 0; i < count; ++i) {
        const ArenaShipSpec& sp = specs[i];
        const size_t idx1 = i + 1u;
        const size_t idx2 = count + i + 1u;
        char tagBuf[32] = {};
        std::snprintf(tagBuf, sizeof(tagBuf), "MP_%u", static_cast<unsigned>(1001u + i));
        FleetTransfer::RegisterRuntimeHullTemplate(tagBuf, sp.hull);
        std::snprintf(tagBuf, sizeof(tagBuf), "MP_%u", static_cast<unsigned>(2001u + i));
        FleetTransfer::RegisterRuntimeHullTemplate(tagBuf, sp.hull);
        char flight1Line[192] = {};
        char flight2Line[192] = {};
        if (sp.ownFlight) {
            if (safePreset == ArenaPreset::MothershipEscort && i == 0) {
                std::snprintf(flight1Line, sizeof(flight1Line),
                              "  local cf1 = grp1:CreateFlight((isHost == 1) and PLAYER_MOTHERSHIP or \"MP_P1_C%zu_%u\"); cf1:AddShip(s1_%zu)\n",
                              idx1, arenaSeq, idx1);
                std::snprintf(flight2Line, sizeof(flight2Line),
                              "  local cf2 = grp2:CreateFlight((isHost == 0) and PLAYER_MOTHERSHIP or \"MP_P2_C%zu_%u\"); cf2:AddShip(s2_%zu)\n",
                              idx1, arenaSeq, idx2);
            } else {
                std::snprintf(flight1Line, sizeof(flight1Line),
                              "  local cf1 = grp1:CreateFlight(\"MP_P1_C%zu_%u\"); cf1:AddShip(s1_%zu)\n",
                              idx1, arenaSeq, idx1);
                std::snprintf(flight2Line, sizeof(flight2Line),
                              "  local cf2 = grp2:CreateFlight(\"MP_P2_C%zu_%u\"); cf2:AddShip(s2_%zu)\n",
                              idx1, arenaSeq, idx2);
            }
        } else {
            std::snprintf(flight1Line, sizeof(flight1Line),
                          "  if not flt1 then flt1 = grp1:CreateFlight(\"MP_P1_%u\") end\n  flt1:AddShip(s1_%zu)\n",
                          arenaSeq, idx1);
            std::snprintf(flight2Line, sizeof(flight2Line),
                          "  if not flt2 then flt2 = grp2:CreateFlight(\"MP_P2_%u\") end\n  flt2:AddShip(s2_%zu)\n",
                          arenaSeq, idx2);
        }

        char lineBuf[1024] = {};

        // Fleet 1 (left side, facing +X)
        std::snprintf(
            lineBuf, sizeof(lineBuf),
            "local s1_%zu = CreateCarcass(\"%s\", Vector3(cx - %.1f, cy, cz + (%.1f)), Vector3(1, 0, 0))\n"
            "if s1_%zu then\n"
            "  s1_%zu:SetName(\"MP_%u\")\n"
            "  local pl1 = CreatePilot(\"%s\")\n"
            "  if pl1 then s1_%zu:AssignPilot(pl1) end\n"
            "%s"
            "  mp_ships[%zu] = s1_%zu\n"
            "  if isHost == 1 and not focusShip then focusShip = s1_%zu end\n"
            "end\n",
            idx1, sp.hull, sp.xDist, sp.zOff,
            idx1, idx1, static_cast<unsigned>(1001u + i),
            sp.pilot, idx1,
            flight1Line,
            idx1, idx1, idx1);
        lua += lineBuf;

        // Fleet 2 (right side, facing -X)
        std::snprintf(
            lineBuf, sizeof(lineBuf),
            "local s2_%zu = CreateCarcass(\"%s\", Vector3(cx + %.1f, cy, cz + (%.1f)), Vector3(-1, 0, 0))\n"
            "if s2_%zu then\n"
            "  s2_%zu:SetName(\"MP_%u\")\n"
            "  local pl2 = CreatePilot(\"%s\")\n"
            "  if pl2 then s2_%zu:AssignPilot(pl2) end\n"
            "%s"
            "  mp_ships[%zu] = s2_%zu\n"
            "  if isHost == 0 and not focusShip then focusShip = s2_%zu end\n"
            "end\n",
            idx2, sp.hull, sp.xDist, sp.zOff,
            idx2, idx2, static_cast<unsigned>(2001u + i),
            sp.pilot, idx2,
            flight2Line,
            idx2, idx2, idx2);
        lua += lineBuf;
    }

    lua += "if flt1 then flt1:SetFormation(\"shipFormation\") end\n";
    lua += "if flt2 then flt2:SetFormation(\"shipFormation\") end\n";
    lua += "if focusShip then FocusOn(focusShip, Vector3(0, 0.35, -1)) end\n";

    g_coopRadarSharingActive.store(false);
    g_applyingRemoteDeath = true;
    g_applyingRemoteFlight = true;
    const bool ok = RunLuaString(lua.c_str());
    g_applyingRemoteFlight = false;
    g_applyingRemoteDeath = false;
    if (ok) {
        MP_LOG_INFO("[ARENA] Spawned 1v1 #%u [%s] (%s side = Player)",
                    arenaSeq, ArenaPresetLabel(safePreset), isHost ? "Host Fleet1" : "Client Fleet2");
    }
    return ok;
}

bool MpHooks::SpawnCustomMatch(uint32_t arenaSeq, ArenaPreset preset, bool isHost, const float center[3],
                               const PlayerFleetConfig& p1In, const PlayerFleetConfig& p2In) {
    PlayerFleetConfig p1 = p1In;
    PlayerFleetConfig p2 = p2In;
    SanitizeFleetConfig(p1);
    SanitizeFleetConfig(p2);

    const bool isCoop = IsCoopPreset(preset);

    FleetTransfer::ClearRuntimeHullTemplates();
    std::string lua;
    lua.reserve(16384);
    g_lootNameByPtr.clear();
    char hdrBuf[2048] = {};
    if (isCoop) {
        std::snprintf(
            hdrBuf, sizeof(hdrBuf),
            "local cx, cy, cz = %.1f, %.1f, %.1f\n"
            "if mp_ships and mp_ship_count then\n"
            "  for i = 1, mp_ship_count do\n"
            "    if mp_ships[i] and mp_ships[i]:IsAlive() then mp_ships[i]:SetHP(0) end\n"
            "  end\n"
            "end\n"
            "mp_ships = {}\n"
            "mp_ship_count = 0\n"
            "mp_base1 = nil\n"
            "mp_base2 = nil\n"
            "local pTeam = CreateTeam(PLAYER_TEAM)\n"
            "local pGrp  = pTeam:CreateGroup(PLAYER_GROUP)\n"
            "if mp_ally_radars and mp_ally_radar_count then\n"
            "  for i = 1, mp_ally_radar_count do\n"
            "    if mp_ally_radars[i] then pGrp:DeleteRadar(mp_ally_radars[i]) end\n"
            "  end\n"
            "end\n"
            "mp_ally_radars = {}\n"
            "mp_ally_radar_count = 0\n"
            "local aTeam = CreateTeam(\"MP_Ally_Team\")\n"
            "local aGrp  = aTeam:CreateGroup(\"MP_Ally_Group\")\n"
            "local eTeam = CreateTeam(\"MP_Enemy_Team\")\n"
            "local eGrp  = eTeam:CreateGroup(\"MP_Enemy_Group\")\n"
            "mp_enemy_grp = eGrp\n"
            "SetInitTeamRelation(pTeam, aTeam, RELATION_FRIEND)\n"
            "SetInitTeamRelation(aTeam, pTeam, RELATION_FRIEND)\n"
            "SetGroupRelation(pGrp, aGrp, RELATION_FRIEND)\n"
            "SetGroupRelation(aGrp, pGrp, RELATION_FRIEND)\n"
            "SetInitTeamRelation(pTeam, eTeam, RELATION_WAR)\n"
            "SetInitTeamRelation(eTeam, pTeam, RELATION_WAR)\n"
            "SetGroupRelation(pGrp, eGrp, RELATION_WAR)\n"
            "SetGroupRelation(eGrp, pGrp, RELATION_WAR)\n"
            "SetInitTeamRelation(aTeam, eTeam, RELATION_WAR)\n"
            "SetInitTeamRelation(eTeam, aTeam, RELATION_WAR)\n"
            "SetGroupRelation(aGrp, eGrp, RELATION_WAR)\n"
            "SetGroupRelation(eGrp, aGrp, RELATION_WAR)\n"
            "local isHost = %d\n"
            "local grp1, grp2\n"
            "if isHost == 1 then grp1 = pGrp; grp2 = aGrp else grp1 = aGrp; grp2 = pGrp end\n"
            "mp_grp1 = grp1; mp_grp2 = grp2; mp_pilots1 = {}; mp_pilots2 = {}\n"
            "local flt1 = nil\n"
            "local flt2 = nil\n"
            "local focusShip = nil\n",
            center[0], center[1], center[2],
            isHost ? 1 : 0);
    } else {
        std::snprintf(
            hdrBuf, sizeof(hdrBuf),
            "local cx, cy, cz = %.1f, %.1f, %.1f\n"
            "if mp_ships and mp_ship_count then\n"
            "  for i = 1, mp_ship_count do\n"
            "    if mp_ships[i] and mp_ships[i]:IsAlive() then mp_ships[i]:SetHP(0) end\n"
            "  end\n"
            "end\n"
            "mp_ships = {}\n"
            "mp_ship_count = 0\n"
            "mp_base1 = nil\n"
            "mp_base2 = nil\n"
            "local pTeam = CreateTeam(PLAYER_TEAM)\n"
            "local pGrp  = pTeam:CreateGroup(PLAYER_GROUP)\n"
            "if mp_ally_radars and mp_ally_radar_count then\n"
            "  for i = 1, mp_ally_radar_count do\n"
            "    if mp_ally_radars[i] then pGrp:DeleteRadar(mp_ally_radars[i]) end\n"
            "  end\n"
            "end\n"
            "mp_ally_radars = {}\n"
            "mp_ally_radar_count = 0\n"
            "local eTeam = CreateTeam(\"MP_Enemy_Team\")\n"
            "local eGrp  = eTeam:CreateGroup(\"MP_Enemy_Group\")\n"
            "SetInitTeamRelation(pTeam, eTeam, RELATION_WAR)\n"
            "SetInitTeamRelation(eTeam, pTeam, RELATION_WAR)\n"
            "SetGroupRelation(pGrp, eGrp, RELATION_WAR)\n"
            "SetGroupRelation(eGrp, pGrp, RELATION_WAR)\n"
            "local isHost = %d\n"
            "local grp1, grp2\n"
            "if isHost == 1 then grp1 = pGrp; grp2 = eGrp else grp1 = eGrp; grp2 = pGrp end\n"
            "mp_grp1 = grp1; mp_grp2 = grp2; mp_pilots1 = {}; mp_pilots2 = {}\n"
            "local flt1 = nil\n"
            "local flt2 = nil\n"
            "local focusShip = nil\n",
            center[0], center[1], center[2],
            isHost ? 1 : 0);
    }
    lua += hdrBuf;

    auto appendModuleLine = [&lua](const char* modXml) {
        if (!modXml || !modXml[0]) return;
        char modBuf[128] = {};
        std::snprintf(modBuf, sizeof(modBuf), "    s:AddModule(\"%s\")\n", modXml);
        lua += modBuf;
    };

    auto emitPlayerFleet = [&](int playerNum, const PlayerFleetConfig& cfg) {
        const unsigned baseNetId = (playerNum == 1) ? 1001u : 2001u;
        const char* grpVar = (playerNum == 1) ? "grp1" : "grp2";
        const char* fltVar = (playerNum == 1) ? "flt1" : "flt2";
        const char* baseVar = (playerNum == 1) ? "mp_base1" : "mp_base2";
        const char* pilotsVar = (playerNum == 1) ? "mp_pilots1" : "mp_pilots2";
        const int localHostFlag = (playerNum == 1) ? 1 : 0;

        float bx = 0.0f, bz = 0.0f, dirX = 0.0f, dirZ = 1.0f;
        if (isCoop) {
            bx = (playerNum == 1) ? -75.0f : 75.0f;
            bz = 0.0f;
            dirX = 0.0f;
            dirZ = 1.0f;
        } else {
            bx = (playerNum == 1) ? -215.0f : 215.0f;
            bz = 0.0f;
            dirX = (playerNum == 1) ? 1.0f : -1.0f;
            dirZ = 0.0f;
        }

        const BaseVariantSpec& baseHull = GetBaseVariantSpecSafe(cfg.base.hullVariant);
        const PilotSpec& basePilot = GetBasePilotSpecSafe(cfg.base.pilotIdx);
        const char* basePilotXml = ResolvePilotVariantXmlName(basePilot.xmlName, cfg.base.pilotVariant);
        if (std::strcmp(basePilotXml, "BasePilot") == 0 && baseHull.basePilotXml && baseHull.basePilotXml[0]) {
            basePilotXml = baseHull.basePilotXml;
        }
        char baseTagBuf[32] = {};
        std::snprintf(baseTagBuf, sizeof(baseTagBuf), "MP_%u", baseNetId);
        FleetTransfer::RegisterRuntimeHullTemplate(baseTagBuf, baseHull.xmlName);
        char block[1024] = {};
        std::snprintf(
            block, sizeof(block),
            "do\n"
            "  local s = CreateCarcass(\"%s\", Vector3(cx + (%.1f), cy, cz + (%.1f)), Vector3(%.1f, 0, %.1f))\n"
            "  if s then\n"
            "    s:SetName(\"MP_%u\")\n"
            "    local pl = CreatePilot(\"%s\")\n"
            "    if pl then %s[\"%s\"] = pl; s:AssignPilot(pl) end\n",
            baseHull.xmlName,
            bx, bz, dirX, dirZ,
            baseNetId,
            basePilotXml, pilotsVar, basePilotXml);
        lua += block;

        for (size_t t = 0; t < kMaxBaseTurrets; ++t) {
            appendModuleLine(GetTurretSpecSafe(cfg.base.turrets[t]).xmlName);
        }
        for (size_t s = 0; s < kMaxBaseSystems; ++s) {
            appendModuleLine(GetBaseSystemSpecSafe(cfg.base.systems[s]).xmlName);
        }

        const bool isLocalPlayer = (isHost && playerNum == 1) || (!isHost && playerNum == 2);
        if (isLocalPlayer) {
            std::snprintf(
                block, sizeof(block),
                "    local bf = %s:CreateFlight(PLAYER_MOTHERSHIP)\n"
                "    bf:AddShip(s)\n"
                "    %s = s\n"
                "    mp_ship_count = mp_ship_count + 1\n"
                "    mp_ships[mp_ship_count] = s\n"
                "    if isHost == %d and not focusShip then focusShip = s end\n"
                "  end\n"
                "end\n",
                grpVar,
                baseVar,
                localHostFlag);
        } else {
            std::snprintf(
                block, sizeof(block),
                "    local bf = %s:CreateFlight(\"MP_P%d_BASE_%u\")\n"
                "    bf:AddShip(s)\n"
                "    %s = s\n"
                "    mp_ship_count = mp_ship_count + 1\n"
                "    mp_ships[mp_ship_count] = s\n"
                "%s"
                "    if isHost == %d and not focusShip then focusShip = s end\n"
                "  end\n"
                "end\n",
                grpVar, playerNum, arenaSeq,
                baseVar,
                isCoop ? "    local r = pGrp:CreateShipAttachedRadar(s)\n"
                         "    if r then mp_ally_radar_count = mp_ally_radar_count + 1; mp_ally_radars[mp_ally_radar_count] = r end\n"
                       : "",
                localHostFlag);
        }
        lua += block;

        // Create fighter flights AFTER Mothership/Base so PLAYER_MOTHERSHIP gets hotkey '`' (index 0)
        // and fighter flights get hotkeys '1'/'2' (max 3 per flight to stay within FlightAIControl's 4-slot limit).
        const size_t activePilotCount = CountActivePilots(cfg);
        if (activePilotCount > 0) {
            std::snprintf(
                block, sizeof(block),
                "%s = %s:CreateFlight(\"MP_P%d_%u\")\n",
                fltVar, grpVar, playerNum, arenaSeq);
            lua += block;
        }
        if (activePilotCount > 3) {
            std::snprintf(
                block, sizeof(block),
                "%sB = %s:CreateFlight(\"MP_P%dB_%u\")\n",
                fltVar, grpVar, playerNum, arenaSeq);
            lua += block;
        }

        // Spawn configured pilots (up to 6)
        size_t activeIndex = 0;
        for (size_t i = 0; i < kMaxPilotSlots; ++i) {
            const PilotSlotLoadout& ps = cfg.pilots[i];
            if (!ps.active) continue;

            const HullSpec& hull = GetHullSpecSafe(ps.hullIdx);
            const char* hullSkinXml = ResolveHullSkinXmlName(ps.hullIdx, ps.skinIdx);
            const PilotSpec& pilot = GetFighterPilotSpecSafe(ps.pilotIdx);
            const char* pilotXml = ResolvePilotVariantXmlName(pilot.xmlName, ps.pilotVariant);
            const unsigned netId = baseNetId + 1u + static_cast<unsigned>(i);

            float fx = 0.0f, fz = 0.0f;
            if (isCoop) {
                const int row = static_cast<int>(activeIndex / 3u);
                const int col = static_cast<int>(activeIndex % 3u) - 1;
                fx = bx + static_cast<float>(col) * 24.0f;
                fz = 45.0f + static_cast<float>(row) * 24.0f;
            } else {
                const int col = static_cast<int>(activeIndex / 3u);
                const int row = static_cast<int>(activeIndex % 3u) - 1;
                const float xDist = 160.0f - static_cast<float>(col) * 26.0f;
                fx = (playerNum == 1) ? -xDist : xDist;
                fz = static_cast<float>(row) * 28.0f;
            }
            const bool secondFlight = (activeIndex >= 3u);
            ++activeIndex;

            char fighterTagBuf[32] = {};
            std::snprintf(fighterTagBuf, sizeof(fighterTagBuf), "MP_%u", netId);
            FleetTransfer::RegisterRuntimeHullTemplate(fighterTagBuf, hullSkinXml);
            std::snprintf(
                block, sizeof(block),
                "do\n"
                "  local s = CreateCarcass(\"%s\", Vector3(cx + (%.1f), cy, cz + (%.1f)), Vector3(%.1f, 0, %.1f))\n"
                "  if s then\n"
                "    s:SetName(\"MP_%u\")\n"
                "    local pl = CreatePilot(\"%s\")\n"
                "    if pl then %s[\"%s\"] = pl; s:AssignPilot(pl) end\n",
                hullSkinXml, fx, fz, dirX, dirZ,
                netId,
                pilotXml, pilotsVar, pilotXml);
            lua += block;

            for (uint8_t k = 0; k < hull.bigGuns && k < kMaxFighterSlots; ++k) {
                appendModuleLine(GetBigGunSpecSafe(ps.bigGuns[k]).xmlName);
            }
            for (uint8_t k = 0; k < hull.smallGuns && k < kMaxFighterSlots; ++k) {
                appendModuleLine(GetSmallGunSpecSafe(ps.smallGuns[k]).xmlName);
            }
            for (uint8_t k = 0; k < hull.rockets && k < kMaxFighterSlots; ++k) {
                appendModuleLine(GetRocketSpecSafe(ps.rockets[k]).xmlName);
            }
            for (uint8_t k = 0; k < hull.systems && k < kMaxFighterSlots; ++k) {
                appendModuleLine(GetFighterSystemSpecSafe(ps.systems[k]).xmlName);
            }

            const std::string targetFltVar = secondFlight ? (std::string(fltVar) + "B") : std::string(fltVar);
            std::snprintf(
                block, sizeof(block),
                "    %s:AddShip(s)\n"
                "    mp_ship_count = mp_ship_count + 1\n"
                "    mp_ships[mp_ship_count] = s\n"
                "%s"
                "    if isHost == %d and not focusShip then focusShip = s end\n"
                "  end\n"
                "end\n",
                targetFltVar.c_str(),
                (isCoop && !isLocalPlayer)
                    ? "    local r = pGrp:CreateShipAttachedRadar(s)\n"
                      "    if r then mp_ally_radar_count = mp_ally_radar_count + 1; mp_ally_radars[mp_ally_radar_count] = r end\n"
                    : "",
                localHostFlag);
            lua += block;
        }
    };

    emitPlayerFleet(1, p1);
    emitPlayerFleet(2, p2);

    lua += "if flt1  then flt1:SetFormation(\"shipFormation\") end\n";
    lua += "if flt1B then flt1B:SetFormation(\"shipFormation\") end\n";
    lua += "if flt2  then flt2:SetFormation(\"shipFormation\") end\n";
    lua += "if flt2B then flt2B:SetFormation(\"shipFormation\") end\n";
    lua += isCoop
        ? "if focusShip then FocusOn(focusShip, Vector3(0, 0.4, -1)) end\n"
        : "if focusShip then FocusOn(focusShip, Vector3(0, 0.35, -1)) end\n";

    g_coopRadarSharingActive.store(isCoop);
    if (isCoop) {
        g_coopRadarScanLogged.store(false);
    }
    g_applyingRemoteDeath = true;
    g_applyingRemoteFlight = true;
    const bool ok = RunLuaString(lua.c_str());
    g_applyingRemoteFlight = false;
    g_applyingRemoteDeath = false;
    if (ok) {
        MP_LOG_INFO("[HANGAR] Spawned %s #%u (P1: %u pilots, P2: %u pilots%s)",
                    isCoop ? "CO-OP Custom Match" : "1v1 Custom Match",
                    arenaSeq,
                    static_cast<unsigned>(CountActivePilots(p1)),
                    static_cast<unsigned>(CountActivePilots(p2)),
                    isCoop ? ", shared ally radars attached" : "");
    }
    return ok;
}

bool MpHooks::SpawnCoopPirateWave(uint32_t arenaSeq, uint32_t waveNum, bool isHost, const float center[3]) {
    struct PirateSpec {
        const char* hull;
        const char* pilot;
        float       xOff;
        float       zOff;
        float       dirX;
        float       dirZ;
        uint8_t     flank;     // 0 = A (attacks Base1), 1 = B (attacks Base2)
        bool        ownFlight;
        const char* mod0;
        const char* mod1;
        const char* mod2;
        const char* mod3;
        const char* mapLabel;
        const char* mapIcon;
    };

    // Fala 1 (NetID 3101..3108): Zwiad i Awangarda z Bramy Północnej
    static constexpr PirateSpec kWave1[] = {
        { "Excalibur_pir1",  "PirateCaptain", -95.0f,  465.0f,  0.2f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Naginata_pir1",   "PirateTough",   -70.0f,  480.0f,  0.2f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Naginata_pir2",   "PirateTough",   -45.0f,  495.0f,  0.2f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Hammerhead_pir2", "PirateTough",  -120.0f,  485.0f,  0.2f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Excalibur_pir1",  "PirateCaptain",  95.0f,  465.0f, -0.2f, -1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Stormcrow_pir1",  "PirateTough",    70.0f,  480.0f, -0.2f, -1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Hammerhead_pir2", "PirateTough",    45.0f,  495.0f, -0.2f, -1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Yari_pir2",       "PirateTough",   120.0f,  485.0f, -0.2f, -1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
    };

    // Fala 2 (NetID 3201..3210): Korwety Uderzeniowe z obu bram (atak kleszczowy)
    static constexpr PirateSpec kWave2[] = {
        { "Butcher_pir1",  "PirateCaptain",  -80.0f,  465.0f,  0.15f, -1.0f, 0, true,  nullptr, nullptr, nullptr, nullptr, "Korweta Butcher",  "nav_target.dds" },
        { "Tiger_pir1",    "PirateCaptain", -115.0f,  485.0f,  0.20f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Cleaner_pir1",  "PirateTough",    -50.0f,  495.0f,  0.15f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Bident_pir2",   "PirateTough",   -140.0f,  500.0f,  0.25f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Raptor_pir1",   "PirateTough",    -85.0f,  515.0f,  0.15f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Cavalier_pat1", "PirateCaptain",   80.0f, -465.0f, -0.15f,  1.0f, 1, true,  nullptr, nullptr, nullptr, nullptr, "Korweta Cavalier", "nav_target.dds" },
        { "Tiger_pir1",    "PirateCaptain",  115.0f, -485.0f, -0.20f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Cleaner_pir1",  "PirateTough",     50.0f, -495.0f, -0.15f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Bident_pir2",   "PirateTough",    140.0f, -500.0f, -0.25f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "EvilEye_pir1",  "PirateTough",     85.0f, -515.0f, -0.15f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
    };

    // Fala 3 (NetID 3301..3312): Dwa pirackie Statki-Bazy + ciężka eskorta
    static constexpr PirateSpec kWave3[] = {
        { "Mothership_pirate_old", "PirateAdmiral",  -65.0f,  455.0f,  0.1f, -1.0f, 0, true, "Turret_BG4", "Turret_BG4", "Turret_BG5", "Turret_BG5", "Piracki Statek-Baza",      "nav_arba_pir.dds" },
        { "Gunslinger_pir1",       "PirateCaptain", -120.0f,  475.0f,  0.2f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Hrimturs_pir1",         "PirateTough",    -20.0f,  485.0f,  0.1f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Tiger_pir1",            "PirateTough",   -150.0f,  495.0f,  0.2f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Bident_pir3",           "PirateTough",    -90.0f,  505.0f,  0.1f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "EvilEye_pir1",          "PirateTough",    -50.0f,  515.0f,  0.1f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Mothership_pirate",     "PirateCaptain",   65.0f, -455.0f, -0.1f,  1.0f, 1, true,  nullptr, nullptr, nullptr, nullptr, "Piracki Statek-Baza Arba", "nav_arba_pir.dds" },
        { "Gunslinger_pir1",       "PirateCaptain",  120.0f, -475.0f, -0.2f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Hrimturs_pir1",         "PirateTough",     20.0f, -485.0f, -0.1f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Cleaner_pir1",          "PirateTough",    150.0f, -495.0f, -0.2f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Bident_pir2",           "PirateTough",     90.0f, -505.0f, -0.1f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Raptor_pir1",           "PirateTough",     50.0f, -515.0f, -0.1f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
    };

    // Fala 4 (NetID 3401..3412): Krążownik Stone Arrow + Statek-Baza + 2 korwety + elita
    static constexpr PirateSpec kWave4[] = {
        { "StoneArrow1",           "PirateAdmiral",  -60.0f,  450.0f,  0.1f, -1.0f, 0, true,  nullptr, nullptr, nullptr, nullptr, "Krążownik Stone Arrow", "nav_stone_arr.dds" },
        { "Butcher_pir1",          "PirateCaptain", -125.0f,  465.0f,  0.2f, -1.0f, 0, true,  nullptr, nullptr, nullptr, nullptr, "Korweta Butcher",       "nav_target.dds" },
        { "Gunslinger_pir1",       "PirateCaptain",  -20.0f,  485.0f,  0.1f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Hrimturs_pir1",         "PirateTough",    -95.0f,  500.0f,  0.2f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Bident_pir3",           "PirateTough",   -155.0f,  495.0f,  0.2f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Tiger_pir1",            "PirateTough",    -55.0f,  515.0f,  0.1f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Mothership_pirate_old", "PirateCaptain",   60.0f, -450.0f, -0.1f,  1.0f, 1, true, "Turret_BG4", "Turret_BG5", "Turret_BG8", "Turret_BG8", "Piracki Statek-Baza", "nav_arba_pir.dds" },
        { "Butcher_pir1",          "PirateCaptain",  125.0f, -465.0f, -0.2f,  1.0f, 1, true,  nullptr, nullptr, nullptr, nullptr, "Korweta Butcher",       "nav_target.dds" },
        { "Gunslinger_pir1",       "PirateCaptain",   20.0f, -485.0f, -0.1f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Hrimturs_pir1",         "PirateTough",     95.0f, -500.0f, -0.2f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Bident_pir3",           "PirateTough",    155.0f, -495.0f, -0.2f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "EvilEye_pir1",          "PirateTough",     55.0f, -515.0f, -0.1f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
    };

    // Fala 5 (NetID 3501..3515): FINAŁ — Wielka Armada Krwawego Syndykatu
    static constexpr PirateSpec kWave5[] = {
        { "Super_Chimera1",        "PirateAdmiral",  -45.0f,  445.0f,  0.1f, -1.0f, 0, true,  nullptr, nullptr, nullptr, nullptr, "FLAGOWIEC: Super Chimera", "nav_chimera_pir.dds" },
        { "Mothership_pirate_old", "PirateCaptain", -125.0f,  465.0f,  0.2f, -1.0f, 0, true, "Turret_BG8", "Turret_BG8", "Turret_BG8", "Turret_BG8", "Piracki Statek-Baza", "nav_arba_pir.dds" },
        { "Butcher_viper1",        "PirateCaptain",   25.0f,  470.0f,  0.0f, -1.0f, 0, true,  nullptr, nullptr, nullptr, nullptr, "Elitarna Korweta Gwardii", "nav_target.dds" },
        { "Gunslinger_pir1",       "PirateCaptain",  -90.0f,  495.0f,  0.2f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Gunslinger_pir1",       "PirateTough",   -160.0f,  495.0f,  0.2f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Hrimturs_pir1",         "PirateTough",    -45.0f,  510.0f,  0.1f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Hrimturs_pir1",         "PirateTough",     45.0f,  510.0f, -0.1f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Bident_pir3",           "PirateTough",   -115.0f,  520.0f,  0.2f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Mothership_pirate_old", "PirateAdmiral",   55.0f, -450.0f, -0.1f,  1.0f, 1, true, "Turret_BG4", "Turret_BG8", "Turret_BG8", "Turret_BG10", "Piracki Statek-Baza", "nav_arba_pir.dds" },
        { "Butcher_pir1",          "PirateCaptain",  130.0f, -465.0f, -0.2f,  1.0f, 1, true,  nullptr, nullptr, nullptr, nullptr, "Korweta Butcher", "nav_target.dds" },
        { "Gunslinger_pir1",       "PirateCaptain",   20.0f, -490.0f, -0.1f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Gunslinger_pir1",       "PirateTough",     95.0f, -495.0f, -0.2f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Hrimturs_pir1",         "PirateTough",    160.0f, -495.0f, -0.2f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Tiger_pir1",            "PirateTough",     50.0f, -515.0f, -0.1f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Bident_pir3",           "PirateTough",    115.0f, -520.0f, -0.2f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
    };

    const PirateSpec* specs = kWave1;
    size_t count = sizeof(kWave1) / sizeof(kWave1[0]);
    uint32_t netBase = 3101u;
    if (waveNum == 2u) {
        specs = kWave2;
        count = sizeof(kWave2) / sizeof(kWave2[0]);
        netBase = 3201u;
    } else if (waveNum == 3u) {
        specs = kWave3;
        count = sizeof(kWave3) / sizeof(kWave3[0]);
        netBase = 3301u;
    } else if (waveNum == 4u) {
        specs = kWave4;
        count = sizeof(kWave4) / sizeof(kWave4[0]);
        netBase = 3401u;
    } else if (waveNum >= 5u) {
        specs = kWave5;
        count = sizeof(kWave5) / sizeof(kWave5[0]);
        netBase = 3501u;
    }

    std::string lua;
    lua.reserve(8192);
    char hdrBuf[768] = {};
    std::snprintf(
        hdrBuf, sizeof(hdrBuf),
        "local cx, cy, cz = %.1f, %.1f, %.1f\n"
        "local eGrp = mp_enemy_grp\n"
        "if not eGrp then\n"
        "  local eTeam = CreateTeam(\"MP_Enemy_Team\")\n"
        "  eGrp = eTeam:CreateGroup(\"MP_Enemy_Group\")\n"
        "  mp_enemy_grp = eGrp\n"
        "end\n"
        "if not mp_ships then mp_ships = {}; mp_ship_count = 0 end\n"
        "if MP_ClearBossNavs then MP_ClearBossNavs() end\n"
        "if CreatePortalGlow then\n"
        "  CreatePortalGlow(Vector3(cx, cy, cz + 540.0), Vector3(0, 0, -1), 6)\n"
        "%s"
        "end\n"
        "local fltA = eGrp:CreateFlight(\"MP_PIR_W%uA_%u\")\n"
        "local fltB = eGrp:CreateFlight(\"MP_PIR_W%uB_%u\")\n",
        center[0], center[1], center[2],
        (waveNum >= 2u)
            ? "  CreatePortalGlow(Vector3(cx, cy, cz - 540.0), Vector3(0, 0, 1), 6)\n"
            : "",
        waveNum, arenaSeq,
        waveNum, arenaSeq);
    lua += hdrBuf;

    for (size_t i = 0; i < count; ++i) {
        const PirateSpec& sp = specs[i];
        const unsigned netId = static_cast<unsigned>(netBase + i);

        std::string modLines;
        const char* mods[4] = { sp.mod0, sp.mod1, sp.mod2, sp.mod3 };
        for (const char* m : mods) {
            if (m && m[0]) {
                char mBuf[96] = {};
                std::snprintf(mBuf, sizeof(mBuf), "    p:AddModule(\"%s\")\n", m);
                modLines += mBuf;
            }
        }

        char navLine[256] = {};
        if (sp.mapLabel && sp.mapIcon) {
            std::snprintf(
                navLine, sizeof(navLine),
                "    if MP_AddBossNav then MP_AddBossNav(\"%s\", Vector3(cx + (%.1f), cy, cz + (%.1f)), \"%s\", p) end\n",
                sp.mapLabel, sp.xOff, sp.zOff, sp.mapIcon);
        }

        char fltLine[256] = {};
        if (sp.ownFlight) {
            std::snprintf(
                fltLine, sizeof(fltLine),
                "  local bFlt = eGrp:CreateFlight(\"MP_PIR_BOSS_%u_%u\")\n"
                "  bFlt:AddShip(p)\n"
                "%s",
                waveNum, netId,
                isHost
                    ? (sp.flank == 0
                        ? "  if mp_base1 and mp_base1:IsAlive() then bFlt:Attack(mp_base1) elseif mp_base2 and mp_base2:IsAlive() then bFlt:Attack(mp_base2) end\n"
                        : "  if mp_base2 and mp_base2:IsAlive() then bFlt:Attack(mp_base2) elseif mp_base1 and mp_base1:IsAlive() then bFlt:Attack(mp_base1) end\n")
                    : "");
        } else {
            std::snprintf(fltLine, sizeof(fltLine),
                          sp.flank == 0 ? "  fltA:AddShip(p)\n" : "  fltB:AddShip(p)\n");
        }

        char lineBuf[1280] = {};
        std::snprintf(
            lineBuf, sizeof(lineBuf),
            "do\n"
            "  local p = CreateCarcass(\"%s\", Vector3(cx + (%.1f), cy, cz + (%.1f)), Vector3(%.2f, 0, %.2f))\n"
            "  if p then\n"
            "    p:SetName(\"MP_%u\")\n"
            "    local pl = CreatePilot(\"%s\")\n"
            "    if pl then p:AssignPilot(pl) end\n"
            "%s"
            "%s"
            "    if p.PlayFX then p:PlayFX(\"Portal Out.shfx\") end\n"
            "%s"
            "    mp_ship_count = mp_ship_count + 1\n"
            "    mp_ships[mp_ship_count] = p\n"
            "  end\n"
            "end\n",
            sp.hull, sp.xOff, sp.zOff, sp.dirX, sp.dirZ,
            netId,
            sp.pilot,
            modLines.c_str(),
            navLine,
            fltLine);
        lua += lineBuf;
    }

    lua += "fltA:SetFormation(\"shipFormation\")\n";
    lua += "fltB:SetFormation(\"shipFormation\")\n";
    if (isHost) {
        lua += "if mp_base1 and mp_base1:IsAlive() then fltA:Attack(mp_base1) elseif mp_base2 and mp_base2:IsAlive() then fltA:Attack(mp_base2) end\n";
        lua += "if mp_base2 and mp_base2:IsAlive() then fltB:Attack(mp_base2) elseif mp_base1 and mp_base1:IsAlive() then fltB:Attack(mp_base1) end\n";
    }

    const std::string luaCp1250 = Utf8ToCp1250(lua);
    g_applyingRemoteFlight = true;
    const bool ok = RunLuaString(luaCp1250.c_str());
    g_applyingRemoteFlight = false;
    if (ok) {
        MP_LOG_INFO("[CO-OP] Spawned Pirate Wave %u/5 (%zu ships)", waveNum, count);
    }
    return ok;
}

bool MpHooks::TriggerCoopScenarioEvent(CoopScenarioEvent evt, uint32_t waveNum, uint8_t lostBaseMask) {
    std::string luaUtf8;
    luaUtf8.reserve(2048);

    auto appendQuest = [&luaUtf8](const char* qId, const char* title, const char* desc, const char* state) {
        char buf[512] = {};
        std::snprintf(buf, sizeof(buf),
                      "if AddQuest then AddQuest(\"%s\", \"%s\", \"%s\", %s) end\n",
                      qId, title, desc, state);
        luaUtf8 += buf;
    };
    auto setQuest = [&luaUtf8](const char* qId, const char* state) {
        char buf[160] = {};
        std::snprintf(buf, sizeof(buf),
                      "if SetQuestState then SetQuestState(\"%s\", %s) end\n",
                      qId, state);
        luaUtf8 += buf;
    };

    switch (evt) {
    case CoopScenarioEvent::IntroBriefing:
        appendQuest("mp_q_main",
                    "Obrona Sektora Korynt",
                    "Utrzymaj oba Statki-Bazy i rozbij nadciągającą Armadę Krwawego Syndykatu.",
                    "QUEST_PROCESS");
        luaUtf8 +=
            "if MP_PlayDialog then\n"
            "  MP_PlayDialog({\n"
            "    { mp_dlg_base,  \": Wyjście z nadprzestrzeni udane. Oba Statki-Bazy na pozycji w Sektorze Korynt.\", 6 },\n"
            "    { mp_dlg_hero,  \": Bramy Północna i Południowa właśnie się rozjarzyły. Krwawy Syndykat szykuje tu pełną inwazję.\", 6 },\n"
            "    { mp_dlg_astra, \": Formować skrzydła przy bazach! Jeśli stracimy choć jeden Statek-Bazę, cały sektor padnie.\", 6 },\n"
            "    { mp_dlg_base,  \": Stacja Handlowa Bastion-7 na południowym zachodzie przyjmuje dokowanie Statków-Baz na dozbrojenie i zakupy.\", 7 },\n"
            "  })\n"
            "end\n";
        break;

    case CoopScenarioEvent::Wave1Start:
        appendQuest("mp_q_w1",
                    "Fala 1/5: Awangarda Piratów",
                    "Zniszcz zwiad i pierwszą falę myśliwców wychodzących z Bramy Północnej.",
                    "QUEST_PROCESS");
        luaUtf8 +=
            "if MP_PlayDialog then\n"
            "  MP_PlayDialog({\n"
            "    { mp_dlg_pirate, \": Patrzcie na te dwa wypasione frachtowce! Rozszarpać ich eskortę i brać łupy!\", 6 },\n"
            "    { mp_dlg_ace,    \": Zaledwie rozgrzewka, wilki! Pierwsza eskadra myśliwców idzie od północy - zdjąć ich!\", 6 },\n"
            "  })\n"
            "end\n";
        break;

    case CoopScenarioEvent::Wave2Start:
        setQuest("mp_q_w1", "QUEST_DONE");
        appendQuest("mp_q_w2",
                    "Fala 2/5: Korwety Syndykatu",
                    "Odeprzyj atak kleszczowy z obu bram i zniszcz wrogie korwety.",
                    "QUEST_PROCESS");
        luaUtf8 +=
            "if MP_PlayDialog then\n"
            "  MP_PlayDialog({\n"
            "    { mp_dlg_corsair, \": Uwaga na skanery! Piraci otworzyli obie bramy naraz - wychodzą ciężkie korwety Butcher i Cavalier!\", 6 },\n"
            "    { mp_dlg_viper,   \": Chcą nas wziąć w kleszcze między Posterunkiem a Kopalnią. Rozbić ich osłonę!\", 6 },\n"
            "    { mp_dlg_hero,    \": Skupić ogień rakietowy na korwetach i pilnować skrzydeł baz!\", 6 },\n"
            "  })\n"
            "end\n";
        break;

    case CoopScenarioEvent::Wave3Start:
        setQuest("mp_q_w2", "QUEST_DONE");
        appendQuest("mp_q_w3",
                    "Fala 3/5: Statki-Bazy Łupieżców",
                    "Zniszcz dwa pirackie Statki-Bazy oraz ich ciężką eskortę.",
                    "QUEST_PROCESS");
        luaUtf8 +=
            "if MP_PlayDialog then\n"
            "  MP_PlayDialog({\n"
            "    { mp_dlg_admiral, \": Tu Flagowy Krwawego Syndykatu! Dwa nasze Statki-Bazy już w sektorze - poddajcie się albo płońcie!\", 7 },\n"
            "    { mp_dlg_phantom, \": Masywne sygnatury po obu stronach mapy... Idą pełne bazy piratów z ciężką osłoną!\", 6 },\n"
            "    { mp_dlg_ace,     \": Świetnie, im większy cel, tym trudniej spudłować. Rozbroić ich wieżyczki i przebić kadłuby!\", 6 },\n"
            "  })\n"
            "end\n";
        break;

    case CoopScenarioEvent::Wave4Start:
        setQuest("mp_q_w3", "QUEST_DONE");
        appendQuest("mp_q_w4",
                    "Fala 4/5: Krążownik i Flota Szturmowa",
                    "Zlikwiduj uprowadzony krążownik Stone Arrow, Statek-Bazę i korwety.",
                    "QUEST_PROCESS");
        luaUtf8 +=
            "if MP_PlayDialog then\n"
            "  MP_PlayDialog({\n"
            "    { mp_dlg_astra,   \": Odczyt klasy ciężkiego krążownika! Zdobyczny Stone Arrow wspierany przez bazę i dwie korwety!\", 7 },\n"
            "    { mp_dlg_corsair, \": Pancerz 4000 jednostek i ciężka artyleria! Uważajcie na krzyżowy ogień wieżyczek!\", 6 },\n"
            "    { mp_dlg_hero,    \": Przełamujemy jedną flankę naraz - utrzymajcie naprawy i osłony na bazach!\", 6 },\n"
            "  })\n"
            "end\n";
        break;

    case CoopScenarioEvent::Wave5Start:
        setQuest("mp_q_w4", "QUEST_DONE");
        appendQuest("mp_q_w5",
                    "Fala 5/5: Wielka Armada Syndykatu",
                    "Zniszcz flagową Super Chimerę, oba pirackie Statki-Bazy i gwardię Admirała!",
                    "QUEST_PROCESS");
        luaUtf8 +=
            "if MP_PlayDialog then\n"
            "  MP_PlayDialog({\n"
            "    { mp_dlg_admiral, \": Dość tej farsy! Cała Wielka Armada wchodzi do boju - Super Chimera i dwie Bazy Uderzeniowe!\", 7 },\n"
            "    { mp_dlg_viper,   \": Niebo aż kipi od sygnałów! Super Chimera, dwa pirackie Statki-Bazy i elitarna gwardia!\", 6 },\n"
            "    { mp_dlg_base,    \": Wszystkie systemy obronne na maksimum. Cała moc do wieżyczek i hangarów!\", 6 },\n"
            "    { mp_dlg_hero,    \": Ostatnie natarcie, Wilki! Dla Sektora Korynt - rozbić Armadę do ostatniego statku!\", 6 },\n"
            "  })\n"
            "end\n";
        break;

    case CoopScenarioEvent::WaveCleared: {
        luaUtf8 += "if MP_ClearBossNavs then MP_ClearBossNavs() end\n";
        if (waveNum >= 1u && waveNum <= 5u) {
            char qName[32] = {};
            std::snprintf(qName, sizeof(qName), "mp_q_w%u", waveNum);
            setQuest(qName, "QUEST_DONE");
        }
        char msgBuf[512] = {};
        std::snprintf(
            msgBuf, sizeof(msgBuf),
            "if MP_PlayDialog then\n"
            "  MP_PlayDialog({\n"
            "    { mp_dlg_astra, \": Fala %u/5 odparta! (+25 000 Kr budżetu). Macie 10 sekund na zebranie kontenerów i regenerację osłon!\", 7 },\n"
            "  })\n"
            "end\n",
            waveNum);
        luaUtf8 += msgBuf;
        break;
    }

    case CoopScenarioEvent::Victory:
        luaUtf8 += "if MP_ClearBossNavs then MP_ClearBossNavs() end\n";
        setQuest("mp_q_w5", "QUEST_DONE");
        setQuest("mp_q_main", "QUEST_DONE");
        luaUtf8 +=
            "if MP_PlayDialog then\n"
            "  MP_PlayDialog({\n"
            "    { mp_dlg_astra, \": Super Chimera i ostatnie Statki-Bazy Syndykatu zniszczone! Czyste niebo w całym sektorze!\", 7 },\n"
            "    { mp_dlg_ace,   \": Niezły wynik jak na dwa zespoły najemników. Tego długo nie zapomną na Rubieżach!\", 6 },\n"
            "    { mp_dlg_hero,  \": Świetna robota, partnerze. Sektor Korynt bezpieczny (+75 000 Kr premii). Wracamy do hangaru!\", 7 },\n"
            "  })\n"
            "end\n";
        break;

    case CoopScenarioEvent::Defeat: {
        luaUtf8 += "if MP_ClearBossNavs then MP_ClearBossNavs() end\n";
        setQuest("mp_q_main", "QUEST_FAILED");
        if (lostBaseMask == 1u) {
            luaUtf8 += "if FocusOn and mp_base1 then FocusOn(mp_base1) end\n";
        } else if (lostBaseMask == 2u) {
            luaUtf8 += "if FocusOn and mp_base2 then FocusOn(mp_base2) end\n";
        } else {
            luaUtf8 += "if FocusOn then if mp_base1 then FocusOn(mp_base1) elseif mp_base2 then FocusOn(mp_base2) end end\n";
        }
        const char* alarmMsg =
            (lostBaseMask == 3u)
                ? ": ALARM: Oba Statki-Bazy zniszczone! Floty straciły bazy operacyjne..."
                : (lostBaseMask == 1u
                    ? ": ALARM: Statek-Baza Gracza 1 został zniszczony! Misja obrony załamana..."
                    : ": ALARM: Statek-Baza Gracza 2 został zniszczony! Misja obrony załamana...");
        char defeatBuf[768] = {};
        std::snprintf(
            defeatBuf, sizeof(defeatBuf),
            "if MP_PlayDialog then\n"
            "  MP_PlayDialog({\n"
            "    { mp_dlg_base,    \"%s\", 5 },\n"
            "    { mp_dlg_admiral, \": Sektor Korynt należy teraz do Krwawego Syndykatu! Zbierajcie resztki ich flot!\", 6 },\n"
            "  })\n"
            "end\n",
            alarmMsg);
        luaUtf8 += defeatBuf;
        break;
    }
    }

    if (luaUtf8.empty()) return true;
    const std::string luaCp1250 = Utf8ToCp1250(luaUtf8);
    const bool ok = RunLuaString(luaCp1250.c_str());
    if (ok) {
        MP_LOG_INFO("[SCENARIO] Triggered event %u (wave %u, lostMask=%u)",
                    static_cast<unsigned>(evt), waveNum, static_cast<unsigned>(lostBaseMask));
    }
    return ok;
}

bool MpHooks::ShowMatchEndDialog(uint8_t outcome, uint8_t lostBaseMask, uint32_t waveNum, uint32_t maxWaves,
                                 int32_t creditsEarned, bool isCoop, bool isDraw) {
    g_matchEndDialogShown.store(true, std::memory_order_release);

    char titleBuf[128] = {};
    char bodyBuf[512] = {};
    if (isCoop) {
        if (outcome == 2u) {
            std::snprintf(titleBuf, sizeof(titleBuf), "PORAŻKA - MISJA NIEUDANA");
            const char* who =
                (lostBaseMask == 3u)
                    ? "Oba Statki-Bazy zostały zniszczone"
                    : (lostBaseMask == 1u
                        ? "Statek-Baza Gracza 1 został zniszczony"
                        : "Statek-Baza Gracza 2 został zniszczony");
            std::snprintf(
                bodyBuf, sizeof(bodyBuf),
                "%s na Fali %u/%u!|"
                "Obrona Sektora Korynt załamała się - misja zakończona niepowodzeniem.|"
                "Kliknij OK, aby zakończyć misję i wrócić do lobby.",
                who, waveNum, maxWaves);
        } else {
            std::snprintf(titleBuf, sizeof(titleBuf), "ZWYCIĘSTWO - SEKTOR KORYNT OBRONIONY!");
            std::snprintf(
                bodyBuf, sizeof(bodyBuf),
                "Wszystkie %u fal Armady Krwawego Syndykatu zostało rozbitych!|"
                "Zdobyte kredyty w tej misji: +%d Kr.|"
                "Kliknij OK, aby zakończyć misję i wrócić do lobby.",
                maxWaves, creditsEarned);
        }
    } else {
        if (isDraw) {
            std::snprintf(titleBuf, sizeof(titleBuf), "REMIS - KONIEC STARCIA 1v1");
        } else if (outcome == 1u) {
            std::snprintf(titleBuf, sizeof(titleBuf), "ZWYCIĘSTWO - STARCIE 1v1");
        } else {
            std::snprintf(titleBuf, sizeof(titleBuf), "PORAŻKA - STARCIE 1v1");
        }
        std::snprintf(
            bodyBuf, sizeof(bodyBuf),
            "Starcie 1v1 zakończone! Zdobyte kredyty: +%d Kr.|"
            "Kliknij OK, aby zakończyć misję i wrócić do lobby.",
            creditsEarned);
    }

    char luaBuf[768] = {};
    std::snprintf(
        luaBuf, sizeof(luaBuf),
        "if ShowMsgBox then\n"
        "  ShowMsgBox(\"%s\", \"%s\", MP_OnMatchEndOK)\n"
        "elseif Exit then\n"
        "  Exit()\n"
        "end\n",
        titleBuf, bodyBuf);

    const std::string luaCp1250 = Utf8ToCp1250(luaBuf);
    const bool ok = RunLuaString(luaCp1250.c_str());
    MP_LOG_INFO("[MATCH] ShowMatchEndDialog outcome=%u lostMask=%u wave=%u/%u credits=%d -> ok=%d",
                static_cast<unsigned>(outcome), static_cast<unsigned>(lostBaseMask),
                waveNum, maxWaves, creditsEarned, ok ? 1 : 0);
    return ok;
}

void MpHooks::ResetMatchEndDialogFlag() {
    g_matchEndDialogShown.store(false, std::memory_order_release);
}

bool MpHooks::LoadEmptyArenaLevel() {
    EnsureEmptyArenaLevelFiles();
    void* wm = ResolveWorldManager();
    if (!wm || !g_origSetState) {
        MP_LOG_ERROR("[BOOT] LoadEmptyArenaLevel: WorldManager not ready");
        return false;
    }

    const char* levelName = "mp_arena";
    if (VfsFileExistsSEH("DATA\\Scripts\\mp_arena\\level.lst")) {
        g_emptyArenaMapLoaded.store(true, std::memory_order_release);
    } else {
        MP_LOG_ERROR("[BOOT] DATA\\Scripts\\mp_arena\\level.lst not visible in VFS; falling back to level_0_01");
        levelName = "level_0_01";
        g_emptyArenaMapLoaded.store(false, std::memory_order_release);
    }

    if (!StartLevelAndEnterGameSEH(wm, levelName)) {
        MP_LOG_ERROR("[BOOT] StartLevelAndEnterGameSEH('%s') failed", levelName);
        return false;
    }

    g_arenaLoadStartedMs.store(GetTickCount64(), std::memory_order_release);
    MP_LOG_INFO("[BOOT] Loaded arena map '%s' (skipped intro & menu)", levelName);
    return true;
}

bool MpHooks::IsEmptyArenaMapLoaded() {
    return g_emptyArenaMapLoaded.load(std::memory_order_acquire);
}

bool MpHooks::ArenaMapExpected() {
    return g_emptyArenaMapLoaded.load(std::memory_order_acquire) || !g_autoBootEnabled;
}

bool MpHooks::MenuLaunchSpawnGate() {
    if (g_autoBootEnabled) return true; // launcher flow: arena already loaded at boot
    if (!g_emptyArenaMapLoaded.load(std::memory_order_acquire)) {
        if (!g_pendingAutoLoadArena) {
            MP_LOG_INFO("[BOOT] Menu launch: loading mp_arena before spawn");
            g_pendingAutoLoadArena = true;
            g_autoLoadWaitTicks = 0;
        }
        return false;
    }
    return IsArenaReadyForSpawn();
}

namespace {
bool IsLuaStateAliveSEH() {
    __try {
        return *reinterpret_cast<void* const*>(kAddrLuaState) != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
} // namespace

bool MpHooks::IsArenaReadyForSpawn() {
    if (!g_emptyArenaMapLoaded.load(std::memory_order_acquire)) return false;
    if (GetCurrentPauseMode() < 0) return false;
    if (!IsLuaStateAliveSEH()) return false;
    const ULONGLONG loadedAt = g_arenaLoadStartedMs.load(std::memory_order_acquire);
    return (loadedAt != 0) && ((GetTickCount64() - loadedAt) >= 1200u);
}

void MpHooks::CollectLiveLootContainers(std::vector<LiveLootContainer>& outLoot) {
    outLoot.clear();
    uintptr_t node = GetCarcassListHeadSEH();
    uint32_t guard = 0;
    while (node && guard < 4096u) {
        uintptr_t carcass = 0, nextNode = 0;
        if (!TryStepCarcassNodeSEH(node, carcass, nextNode)) break;
        LiveLootContainer item{};
        if (TryReadModuleContainerSEH(carcass, item)) {
            auto it = g_lootNameByPtr.find(item.ptr);
            const char* srcName = (it != g_lootNameByPtr.end() && !it->second.empty())
                ? it->second.c_str()
                : "Cargo_crate";
            std::strncpy(item.moduleName, srcName, sizeof(item.moduleName) - 1);
            item.moduleName[sizeof(item.moduleName) - 1] = '\0';
            outLoot.push_back(item);
        }
        node = nextNode;
        ++guard;
    }
}

void* MpHooks::SpawnSyncedLootContainer(const char* moduleName, const float pos[3]) {
    g_applyingRemoteLoot = true;
    void* container = SpawnSyncedLootContainerSEH(moduleName, pos);
    g_applyingRemoteLoot = false;
    if (container && moduleName && moduleName[0]) {
        g_lootNameByPtr[container] = moduleName;
    }
    return container;
}

bool MpHooks::RemoveLootContainer(void* containerPtr) {
    g_applyingRemoteDeath = true;
    const bool ok = RemoveLootContainerSEH(containerPtr);
    g_applyingRemoteDeath = false;
    if (containerPtr) {
        g_lootNameByPtr.erase(containerPtr);
    }
    return ok;
}

void MpHooks::SetPlayerCreditsNative(uint32_t credits) {
    char lua[96] = {};
    std::snprintf(lua, sizeof(lua), "if SetPlayerCredits then SetPlayerCredits(%u) end\n", credits);
    RunLuaString(lua);
}

void MpHooks::AddPlayerCreditsNative(int32_t delta) {
    if (delta == 0) return;
    char lua[96] = {};
    if (delta > 0) {
        std::snprintf(lua, sizeof(lua), "if AddPlayerCredits then AddPlayerCredits(%d) end\n", delta);
    } else {
        std::snprintf(lua, sizeof(lua), "if SubPlayerCredits then SubPlayerCredits(%d) end\n", -delta);
    }
    RunLuaString(lua);
}

void MpHooks::ResetDockingStationState() {
    g_baseHangarOpen.store(false, std::memory_order_release);
    g_dockedAtShopStation.store(false, std::memory_order_release);
    g_dockPromptActive.store(false, std::memory_order_release);
    g_dockPromptSuppressedUntilExit.store(false, std::memory_order_release);
    g_pendingDockAction.store(0, std::memory_order_release);
    g_activeBaseWindow2 = nullptr;
    g_localPilotToNetId.clear();
    g_preTradeStationStock.clear();
}

namespace {

bool CollectShipModulesSEH(void* ship, std::vector<std::string>& outModules) {
    __try {
        if (!ship) return false;
        auto* bytes = reinterpret_cast<uint8_t*>(ship);
        auto fnSeek = reinterpret_cast<FnListSeek>(kAddrListSeek);
        auto fnSlotGetMod = reinterpret_cast<FnModuleSlotGetModule>(kAddrModuleSlotGetModule);
        auto fnCstr = reinterpret_cast<FnStrCstr>(kAddrStrCstr);

        void* holdersList = bytes + 0xDE8;
        const int32_t holderCount = std::clamp(*reinterpret_cast<const int32_t*>(bytes + 0xDF0), 0, 32);
        for (int32_t hi = 0; hi < holderCount; ++hi) {
            fnSeek(holdersList, hi);
            void* hNode = *reinterpret_cast<void**>(bytes + 0xDE8 + 0x0C);
            void* holder = hNode ? *reinterpret_cast<void**>(hNode) : nullptr;
            if (!holder) continue;

            auto* hBytes = reinterpret_cast<uint8_t*>(holder);
            void* slotsList = hBytes + 0x3C;
            const int32_t slotCount = std::clamp(*reinterpret_cast<const int32_t*>(hBytes + 0x44), 0, 32);
            for (int32_t si = 0; si < slotCount; ++si) {
                fnSeek(slotsList, si);
                void* sNode = *reinterpret_cast<void**>(hBytes + 0x3C + 0x0C);
                void* slot = sNode ? *reinterpret_cast<void**>(sNode) : nullptr;
                if (!slot) continue;

                void* mod = fnSlotGetMod(slot);
                if (!mod) continue;
                const char* xmlName = fnCstr(reinterpret_cast<const uint8_t*>(mod) + 0x9C);
                if (xmlName && xmlName[0] && std::strlen(xmlName) < 32u) {
                    outModules.emplace_back(xmlName);
                    if (outModules.size() >= kMaxSyncedModulesPerShip) {
                        return true;
                    }
                }
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ApplyRemoteShipModulesSEH(void* ship, const std::vector<std::string>& modules) {
    __try {
        if (!ship) return false;
        auto* bytes = reinterpret_cast<uint8_t*>(ship);
        auto fnSeek = reinterpret_cast<FnListSeek>(kAddrListSeek);
        auto fnSlotGetMod = reinterpret_cast<FnModuleSlotGetModule>(kAddrModuleSlotGetModule);
        auto fnUnmount = reinterpret_cast<FnShipUnmountModule>(kAddrShipUnmountModule);
        auto fnGetFactory = reinterpret_cast<FnGetModuleFactory>(kAddrGetModuleFactory);
        auto fnCreateMod = reinterpret_cast<FnCreateModule>(kAddrCreateModule);
        auto fnMount = reinterpret_cast<FnShipMountModule>(kAddrShipMountModule);

        void* mountedPtrs[kMaxSyncedModulesPerShip * 2] = {};
        size_t mountedCount = 0;

        void* holdersList = bytes + 0xDE8;
        const int32_t holderCount = std::clamp(*reinterpret_cast<const int32_t*>(bytes + 0xDF0), 0, 32);
        for (int32_t hi = 0; hi < holderCount; ++hi) {
            fnSeek(holdersList, hi);
            void* hNode = *reinterpret_cast<void**>(bytes + 0xDE8 + 0x0C);
            void* holder = hNode ? *reinterpret_cast<void**>(hNode) : nullptr;
            if (!holder) continue;

            auto* hBytes = reinterpret_cast<uint8_t*>(holder);
            void* slotsList = hBytes + 0x3C;
            const int32_t slotCount = std::clamp(*reinterpret_cast<const int32_t*>(hBytes + 0x44), 0, 32);
            for (int32_t si = 0; si < slotCount; ++si) {
                fnSeek(slotsList, si);
                void* sNode = *reinterpret_cast<void**>(hBytes + 0x3C + 0x0C);
                void* slot = sNode ? *reinterpret_cast<void**>(sNode) : nullptr;
                if (!slot) continue;

                void* mod = fnSlotGetMod(slot);
                if (mod && mountedCount < (sizeof(mountedPtrs) / sizeof(mountedPtrs[0]))) {
                    mountedPtrs[mountedCount++] = mod;
                }
            }
        }

        for (size_t i = 0; i < mountedCount; ++i) {
            fnUnmount(ship, mountedPtrs[i]);
        }

        void* factory = fnGetFactory();
        if (!factory) return false;
        for (const auto& name : modules) {
            if (name.empty()) continue;
            void* mod = fnCreateMod(factory, name.c_str());
            if (mod) {
                fnMount(ship, mod, 0, 1);
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

} // namespace

bool MpHooks::CollectShipModules(uint32_t shipNetId, std::vector<std::string>& outModules) {
    outModules.clear();
    void* ship = FindCarcassByNetIdNoBodyCheckSEH(shipNetId);
    if (!ship || ReadIsDeadSEH(ship) || !IsShipCarcassSEH(reinterpret_cast<uintptr_t>(ship))) {
        return false;
    }
    return CollectShipModulesSEH(ship, outModules);
}

bool MpHooks::ApplyRemoteShipModules(uint32_t shipNetId, const std::vector<std::string>& modules) {
    std::vector<std::string> current;
    if (!CollectShipModules(shipNetId, current)) {
        return false;
    }
    std::vector<std::string> sortedCur = current;
    std::vector<std::string> sortedNew = modules;
    std::sort(sortedCur.begin(), sortedCur.end());
    std::sort(sortedNew.begin(), sortedNew.end());
    if (sortedCur == sortedNew) {
        return true;
    }

    void* ship = FindCarcassByNetIdNoBodyCheckSEH(shipNetId);
    if (!ship) return false;
    const bool ok = ApplyRemoteShipModulesSEH(ship, modules);
    if (ok) {
        MP_LOG_INFO("[LOADOUT] Synced %zu modules onto Ship #%u", modules.size(), shipNetId);
    }
    return ok;
}

namespace {

std::string EscapeLuaStr(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char ch : s) {
        if (ch == '\\' || ch == '"') {
            out.push_back('\\');
        }
        out.push_back(ch);
    }
    return out;
}

bool SetCarcassNameSEH(void* carcass, const char* name) {
    if (!carcass || !name || !name[0]) return false;
    __try {
        void** vtbl = *reinterpret_cast<void***>(carcass);
        if (!vtbl || !vtbl[8]) return false;
        reinterpret_cast<FnCarcassSetName>(vtbl[8])(carcass, name);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void AssignPilotSEH(void* ship, void* pilot) {
    if (!ship) return;
    __try {
        reinterpret_cast<FnShipAssignPilot>(kAddrShipAssignPilot)(ship, pilot);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void ClearHangarSlotForShipSEH(void* baseShip, void* fighterShip) {
    if (!baseShip || !fighterShip) return;
    __try {
        void* hangar = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(baseShip) + 0xF5C);
        if (!hangar) return;
        const int32_t slotIdx = HangarFindShipSlotSEH(hangar, fighterShip);
        if (slotIdx < 0) return;
        const int32_t cap = *reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(hangar) + 0x70);
        void** slots = *reinterpret_cast<void***>(reinterpret_cast<uint8_t*>(hangar) + 0x7C);
        if (!slots || slotIdx >= cap) return;
        void* oldRef = slots[slotIdx];
        if (oldRef) {
            reinterpret_cast<FnRefCountRelease>(kAddrRefCountRelease)(reinterpret_cast<uint8_t*>(oldRef) + 0x1C);
            slots[slotIdx] = nullptr;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool IsPilotSidePlayerSEH(void* pilot) {
    if (!pilot) return false;
    __try {
        const void* sideStr = reinterpret_cast<FnPilotGetSideName>(kAddrPilotGetSideName)(pilot);
        if (!sideStr) return false;
        const char* cstr = reinterpret_cast<FnStrCstr>(kAddrStrCstr)(sideStr);
        return cstr && _stricmp(cstr, "Player") == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool CheckXmlObjIsTypeSEH(void* obj, uint32_t typeId) {
    if (!obj) return false;
    __try {
        void* iface = reinterpret_cast<uint8_t*>(obj) + 0x04;
        using FnIsType = int(__thiscall*)(void*, uint32_t);
        void** vtbl = *reinterpret_cast<void***>(iface);
        if (!vtbl || !vtbl[1]) return false;
        return reinterpret_cast<FnIsType>(vtbl[1])(iface, typeId) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* FindLivePilotByIdSEH(const char* targetPilotId, bool fleet1) {
    if (!targetPilotId || !targetPilotId[0]) return nullptr;
    uintptr_t node = GetCarcassListHeadSEH();
    uint32_t guard = 0;
    while (node && guard < 4096u) {
        uintptr_t carcass = 0, nextNode = 0;
        if (!TryStepCarcassNodeSEH(node, carcass, nextNode)) break;
        __try {
            if (carcass && !ReadIsDeadSEH(reinterpret_cast<void*>(carcass)) && IsShipCarcassSEH(carcass)) {
                uint32_t netId = 0u;
                const bool hasId = TryReadCarcassNetIdNoBodyCheckSEH(carcass, true, netId);
                const bool matchesFleet = hasId && (fleet1 ? IsFleet1NetId(netId) : IsFleet2NetId(netId));
                if (matchesFleet) {
                    void* pilot = reinterpret_cast<FnShipGetPilot>(kAddrShipGetPilot)(reinterpret_cast<void*>(carcass));
                    if (pilot) {
                        const char* pid = reinterpret_cast<FnStrCstr>(kAddrStrCstr)(reinterpret_cast<const uint8_t*>(pilot) + 0x9C);
                        if (pid && _stricmp(pid, targetPilotId) == 0) {
                            return pilot;
                        }
                    }
                }
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
        node = nextNode;
        ++guard;
    }
    return nullptr;
}

struct RawStockSlot {
    char    name[64];
    int32_t unitCount;
    bool    isShip;
};

int CollectStationStockRawSEH(void* station, RawStockSlot* outSlots, int maxSlots) {
    if (!station || !outSlots || maxSlots <= 0) return 0;
    int total = 0;
    __try {
        void* inv = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(station) + 0xEE0);
        if (!inv) return 0;
        auto* invBytes = reinterpret_cast<uint8_t*>(inv);
        void* slotsList = invBytes + 0x3C;
        const int32_t slotCount = std::clamp(*reinterpret_cast<const int32_t*>(invBytes + 0x44), 0, 512);
        auto fnSeek = reinterpret_cast<FnListSeek>(kAddrListSeek);
        auto fnCstr = reinterpret_cast<FnStrCstr>(kAddrStrCstr);

        for (int32_t i = 0; i < slotCount && total < maxSlots; ++i) {
            fnSeek(slotsList, i);
            void* node = *reinterpret_cast<void**>(invBytes + 0x48);
            void* slot = node ? *reinterpret_cast<void**>(node) : nullptr;
            if (!slot) continue;

            void* itemObj = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(slot) + 0x3C);
            if (!itemObj) continue;
            if (*reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(itemObj) + 0x20) != 0) {
                continue;
            }
            const int32_t rawCount = *reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(slot) + 0x70);
            if (rawCount <= 0) continue;

            const bool isShip = IsShipCarcassSEH(reinterpret_cast<uintptr_t>(itemObj)) || CheckXmlObjIsTypeSEH(itemObj, 2u);
            const char* name = fnCstr(reinterpret_cast<const uint8_t*>(itemObj) + 0x9C);
            if (!name || !name[0]) continue;

            int32_t unitCount = rawCount;
            if (!isShip && CheckXmlObjIsTypeSEH(itemObj, 0x15u)) {
                const int32_t ps = *reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(itemObj) + 0x7A0);
                if (ps > 1 && ps <= 1000) {
                    unitCount = (std::max)(1, rawCount / ps);
                }
            }
            std::strncpy(outSlots[total].name, name, sizeof(outSlots[total].name) - 1);
            outSlots[total].name[sizeof(outSlots[total].name) - 1] = '\0';
            outSlots[total].unitCount = unitCount;
            outSlots[total].isShip = isShip;
            ++total;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return total;
}

bool ApplyStationStockDeltaEntrySEH(void* station, const char* name, int32_t countDelta, bool isShip) {
    if (!station || !name || !name[0] || countDelta == 0) return false;
    __try {
        void* inv = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(station) + 0xEE0);
        if (!inv) return false;
        if (countDelta > 0) {
            auto fnAdd = reinterpret_cast<FnInventoryAdd>(isShip ? kAddrInventoryAddShip : kAddrInventoryAddModule);
            return fnAdd(inv, name, countDelta) != 0;
        }
        auto* invBytes = reinterpret_cast<uint8_t*>(inv);
        void* slotsList = invBytes + 0x3C;
        const int32_t slotCount = std::clamp(*reinterpret_cast<const int32_t*>(invBytes + 0x44), 0, 512);
        auto fnSeek = reinterpret_cast<FnListSeek>(kAddrListSeek);
        auto fnCstr = reinterpret_cast<FnStrCstr>(kAddrStrCstr);

        int32_t remainingUnits = -countDelta;
        for (int32_t i = slotCount - 1; i >= 0 && remainingUnits > 0; --i) {
            fnSeek(slotsList, i);
            void* node = *reinterpret_cast<void**>(invBytes + 0x48);
            void* slot = node ? *reinterpret_cast<void**>(node) : nullptr;
            if (!slot) continue;
            void* itemObj = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(slot) + 0x3C);
            if (!itemObj) continue;
            if (*reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(itemObj) + 0x20) != 0) {
                continue;
            }
            const bool slotIsShip = IsShipCarcassSEH(reinterpret_cast<uintptr_t>(itemObj)) || CheckXmlObjIsTypeSEH(itemObj, 2u);
            if (slotIsShip != isShip) continue;
            const char* slotName = fnCstr(reinterpret_cast<const uint8_t*>(itemObj) + 0x9C);
            if (!slotName || _stricmp(slotName, name) != 0) continue;

            int32_t packSize = 1;
            if (!slotIsShip && CheckXmlObjIsTypeSEH(itemObj, 0x15u)) {
                const int32_t ps = *reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(itemObj) + 0x7A0);
                if (ps > 1 && ps <= 1000) packSize = ps;
            }
            int32_t* curRawPtr = reinterpret_cast<int32_t*>(reinterpret_cast<uint8_t*>(slot) + 0x70);
            const int32_t curRaw = *curRawPtr;
            const int32_t removeRaw = remainingUnits * packSize;
            if (curRaw <= removeRaw) {
                const int32_t removedUnits = (packSize > 1) ? (std::max)(1, curRaw / packSize) : curRaw;
                remainingUnits -= removedUnits;
                reinterpret_cast<FnInventoryListEraseSlot>(kAddrInventoryListEraseSlot)(slotsList, slot);
                *reinterpret_cast<int32_t*>(invBytes + 0x54) = -1;
            } else {
                *curRawPtr = curRaw - removeRaw;
                remainingUnits = 0;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

std::vector<StationStockItem> CollectStationStockInternal() {
    std::vector<StationStockItem> out;
    void* station = FindCarcassByExactNameSEH("MP_SHOP_STATION");
    if (!station) return out;
    RawStockSlot raw[256] = {};
    const int n = CollectStationStockRawSEH(station, raw, 256);
    out.reserve(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        out.push_back({ raw[i].name, raw[i].unitCount, raw[i].isShip });
    }
    return out;
}

}

void* TryReadShipPilotPtrSEH(void* ship) {
    if (!ship) return nullptr;
    __try {
        return reinterpret_cast<FnShipGetPilot>(kAddrShipGetPilot)(ship);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void MpHooks::ReconcileLocalHangarShips(bool isHost) {
    const uint32_t baseNetId = isHost ? 1001u : 2001u;
    void* myBase = FindCarcassByNetIdNoBodyCheckSEH(baseNetId);
    std::vector<HangarShipRecord> records;
    std::unordered_set<void*> seen;

    auto addCandidate = [&](void* ship, bool isDocked) {
        if (!ship || ship == myBase || ReadIsDeadSEH(ship) || !IsShipCarcassSEH(reinterpret_cast<uintptr_t>(ship))) {
            return;
        }
        if (!seen.insert(ship).second) return;
        std::string hull;
        std::string pilotId;
        if (!FleetTransfer::ReadShipHullAndPilot(ship, hull, pilotId)) return;
        uint32_t existingNetId = 0u;
        TryReadCarcassNetIdNoBodyCheckSEH(reinterpret_cast<uintptr_t>(ship), true, existingNetId);
        records.push_back({ ship, existingNetId, std::move(hull), std::move(pilotId), isDocked });
    };

    if (myBase) {
        void* hangar = ReadBigShipHangarSEH(myBase);
        if (hangar) {
            for (int32_t slot = 0; slot < 16; ++slot) {
                addCandidate(HangarGetShipSEH(hangar, slot), true);
            }
        }
    }

    uintptr_t node = GetCarcassListHeadSEH();
    uint32_t guard = 0;
    while (node && guard < 4096u) {
        uintptr_t carcass = 0, nextNode = 0;
        if (!TryStepCarcassNodeSEH(node, carcass, nextNode)) break;
        if (carcass && reinterpret_cast<void*>(carcass) != myBase &&
            !ReadIsDeadSEH(reinterpret_cast<void*>(carcass)) && IsShipCarcassSEH(carcass)) {
            void* pilot = TryReadShipPilotPtrSEH(reinterpret_cast<void*>(carcass));
            if (IsPilotSidePlayerSEH(pilot)) {
                addCandidate(reinterpret_cast<void*>(carcass), IsShipDockedSEH(reinterpret_cast<void*>(carcass)));
            }
        }
        node = nextNode;
        ++guard;
    }

    const auto actions = ReconcileHangarNetIds(baseNetId, records, g_localPilotToNetId);
    for (const auto& act : actions) {
        if (act.clearStaleTag) {
            char emptyName[32] = {};
            std::snprintf(emptyName, sizeof(emptyName), "MP_EMPTY_%u", act.assignedNetId);
            SetCarcassNameSEH(act.ship, emptyName);
        } else if (act.renameToNetId && act.assignedNetId != 0u) {
            char newName[32] = {};
            std::snprintf(newName, sizeof(newName), "MP_%u", act.assignedNetId);
            if (SetCarcassNameSEH(act.ship, newName)) {
                if (!act.hullTemplate.empty()) {
                    FleetTransfer::RegisterRuntimeHullTemplate(newName, act.hullTemplate.c_str());
                }
                MP_LOG_INFO("[HANGAR] Adopted fighter hull '%s' (pilot='%s') -> %s",
                            act.hullTemplate.c_str(), act.pilotId.c_str(), newName);
            }
        }
    }
}

bool MpHooks::CollectShipLoadout(uint32_t shipNetId, std::string& outHull, std::string& outPilotId,
                                 bool& outDocked, std::vector<std::string>& outModules) {
    outHull.clear();
    outPilotId.clear();
    outDocked = false;
    outModules.clear();
    void* ship = FindCarcassByNetIdNoBodyCheckSEH(shipNetId);
    if (!ship || ReadIsDeadSEH(ship) || !IsShipCarcassSEH(reinterpret_cast<uintptr_t>(ship))) {
        return false;
    }
    if (!FleetTransfer::ReadShipHullAndPilot(ship, outHull, outPilotId)) {
        return false;
    }
    outDocked = IsShipDockedSEH(ship);
    return CollectShipModulesSEH(ship, outModules);
}

bool MpHooks::ApplyRemoteShipLoadout(uint32_t shipNetId, const std::string& hullTemplate,
                                     const std::string& pilotId, bool isDocked, bool removed,
                                     const std::vector<std::string>& modules) {
    if (IsBaseMothershipNetId(shipNetId)) {
        return ApplyRemoteShipModules(shipNetId, modules);
    }

    const uint32_t partnerBaseId = IsFleet1NetId(shipNetId) ? 1001u : 2001u;
    void* partnerBase = FindCarcassByNetIdNoBodyCheckSEH(partnerBaseId);
    void* existing = FindCarcassByNetIdNoBodyCheckSEH(shipNetId);

    if (removed) {
        if (existing && !ReadIsDeadSEH(existing)) {
            AssignPilotSEH(existing, nullptr);
            if (partnerBase) {
                ClearHangarSlotForShipSEH(partnerBase, existing);
            }
            char removedName[32] = {};
            std::snprintf(removedName, sizeof(removedName), "MP_REMOVED_%u", shipNetId);
            SetCarcassNameSEH(existing, removedName);
            g_applyingRemoteDeath = true;
            KillShipNative(existing);
            g_applyingRemoteDeath = false;
            MP_LOG_INFO("[LOADOUT] Removed remote Ship #%u", shipNetId);
        }
        return true;
    }

    std::string curHull;
    std::string curPilot;
    if (existing && !ReadIsDeadSEH(existing)) {
        FleetTransfer::ReadShipHullAndPilot(existing, curHull, curPilot);
    }

    const bool isFleet1 = IsFleet1NetId(shipNetId);
    const bool sameHull = existing && !ReadIsDeadSEH(existing) &&
                          (hullTemplate.empty() || (!curHull.empty() && _stricmp(curHull.c_str(), hullTemplate.c_str()) == 0));
    if (sameHull) {
        if (!pilotId.empty() && _stricmp(curPilot.c_str(), pilotId.c_str()) != 0) {
            void* pilotPtr = FindLivePilotByIdSEH(pilotId.c_str(), isFleet1);
            if (pilotPtr) {
                AssignPilotSEH(existing, pilotPtr);
            }
        }
        return ApplyRemoteShipModules(shipNetId, modules);
    }

    if (hullTemplate.empty()) {
        return false;
    }

    void* savedPilotPtr = !pilotId.empty() ? FindLivePilotByIdSEH(pilotId.c_str(), isFleet1) : nullptr;
    if (existing && !ReadIsDeadSEH(existing)) {
        AssignPilotSEH(existing, nullptr);
        if (partnerBase) {
            ClearHangarSlotForShipSEH(partnerBase, existing);
        }
        char replacedName[32] = {};
        std::snprintf(replacedName, sizeof(replacedName), "MP_REPLACED_%u", shipNetId);
        SetCarcassNameSEH(existing, replacedName);
        g_applyingRemoteDeath = true;
        KillShipNative(existing);
        g_applyingRemoteDeath = false;
    }

    const char* pilotsVar = isFleet1 ? "mp_pilots1" : "mp_pilots2";
    const std::string hullEsc = EscapeLuaStr(hullTemplate);
    const std::string pilotEsc = EscapeLuaStr(pilotId);
    char lua[2048] = {};
    std::snprintf(
        lua, sizeof(lua),
        "do\n"
        "  mp_sync_ship = nil\n"
        "  local grp = %s\n"
        "  local ms = %s\n"
        "  if grp and ms then\n"
        "    local pos = ms:GetPosition()\n"
        "    local s = CreateCarcass(\"%s\", pos + Vector3(0, 0, 28), Vector3(0, 0, 1))\n"
        "    if s then\n"
        "      s:SetName(\"MP_%u\")\n"
        "      mp_sync_ship = s\n"
        "      local flt = grp:CreateFlight(\"MP_SYNC_%u\")\n"
        "      if flt then flt:AddShip(s) end\n"
        "      local pl = %s and %s[\"%s\"] or nil\n"
        "      if pl then s:AssignPilot(pl) end\n"
        "      if mp_ships and mp_ship_count then mp_ship_count = mp_ship_count + 1; mp_ships[mp_ship_count] = s end\n"
        "    end\n"
        "  end\n"
        "end\n",
        isFleet1 ? "mp_grp1" : "mp_grp2",
        isFleet1 ? "mp_base1" : "mp_base2",
        hullEsc.c_str(),
        shipNetId,
        shipNetId,
        pilotsVar, pilotsVar,
        pilotEsc.c_str());

    g_applyingRemoteDeath = true;
    g_applyingRemoteFlight = true;
    g_applyingRemoteDock = true;
    RunLuaString(lua);
    g_applyingRemoteDock = false;
    g_applyingRemoteFlight = false;
    g_applyingRemoteDeath = false;

    void* newShip = FindCarcassByNetIdNoBodyCheckSEH(shipNetId);
    if (!newShip) {
        RunLuaString("mp_sync_ship = nil\n");
        MP_LOG_ERROR("[LOADOUT] Failed to spawn remote hull '%s' for Ship #%u", hullTemplate.c_str(), shipNetId);
        return false;
    }

    char tagBuf[32] = {};
    std::snprintf(tagBuf, sizeof(tagBuf), "MP_%u", shipNetId);
    FleetTransfer::RegisterRuntimeHullTemplate(tagBuf, hullTemplate.c_str());

    if (!pilotId.empty()) {
        std::string assignedHull, assignedPilot;
        FleetTransfer::ReadShipHullAndPilot(newShip, assignedHull, assignedPilot);
        if (assignedPilot.empty()) {
            if (savedPilotPtr) {
                AssignPilotSEH(newShip, savedPilotPtr);
            } else {
                char pLua[512] = {};
                std::snprintf(
                    pLua, sizeof(pLua),
                    "do local pl = CreatePilot(\"%s\"); if mp_sync_ship and pl then if %s then %s[\"%s\"] = pl end; mp_sync_ship:AssignPilot(pl) end end\n",
                    pilotEsc.c_str(), pilotsVar, pilotsVar, pilotEsc.c_str());
                RunLuaString(pLua);
            }
        }
    }
    RunLuaString("mp_sync_ship = nil\n");

    ApplyRemoteShipModulesSEH(newShip, modules);
    if (isDocked && !IsShipDockedSEH(newShip)) {
        MpHooks::ForceDockShipNative(shipNetId, newShip, true);
    }
    MP_LOG_INFO("[LOADOUT] Replaced/spawned Ship #%u hull='%s' pilot='%s' docked=%d mods=%zu",
                shipNetId, hullTemplate.c_str(), pilotId.c_str(), isDocked ? 1 : 0, modules.size());
    return true;
}

void MpHooks::SnapshotStationStock() {
    g_preTradeStationStock = CollectStationStockInternal();
}

std::vector<StationStockDelta> MpHooks::ConsumeLocalShopStockDeltas() {
    if (g_preTradeStationStock.empty()) {
        return {};
    }
    const auto after = CollectStationStockInternal();
    const auto deltas = ComputeStationStockDelta(g_preTradeStationStock, after);
    g_preTradeStationStock.clear();
    return deltas;
}

bool MpHooks::ApplyRemoteStationStockDelta(const std::vector<StationStockDelta>& deltas) {
    if (deltas.empty()) return true;
    void* station = FindCarcassByExactNameSEH("MP_SHOP_STATION");
    if (!station) return false;
    const bool rebaseSnapshot = !g_preTradeStationStock.empty();
    const std::vector<StationStockItem> before = rebaseSnapshot ? CollectStationStockInternal() : std::vector<StationStockItem>{};
    bool ok = true;
    for (const auto& d : deltas) {
        ok &= ApplyStationStockDeltaEntrySEH(station, d.name.c_str(), d.countDelta, d.isShip);
    }
    if (rebaseSnapshot) {
        const auto after = CollectStationStockInternal();
        const auto applied = ComputeStationStockDelta(before, after);
        ApplyDeltaToStockSnapshot(g_preTradeStationStock, applied);
    }
    if (ok) {
        MP_LOG_INFO("[SHOP] Applied %zu station stock delta(s) from partner", deltas.size());
    }
    return ok;
}

bool MpHooks::IsFlightLeader(void* ship) {
    return IsFlightLeaderSEH(ship);
}

bool MpHooks::CollectFlightMembers(uint32_t anyMemberNetId, std::vector<uint32_t>& outMemberNetIds) {
    outMemberNetIds.clear();
    void* ship = FindCarcassByNetIdNoBodyCheckSEH(anyMemberNetId);
    if (!ship || ReadIsDeadSEH(ship)) return false;
    void* flight = GetShipFlightSEH(ship);
    return CollectFlightMembersFromPtrSEH(flight, true, outMemberNetIds);
}

bool MpHooks::ApplyRemoteFlightGroup(const std::vector<uint32_t>& memberNetIds) {
    if (memberNetIds.empty()) return false;
    g_applyingRemoteFlight = true;
    const bool ok = ApplyRemoteFlightGroupSEH(memberNetIds.data(), memberNetIds.size());
    g_applyingRemoteFlight = false;
    if (ok) {
        MP_LOG_INFO("[FLIGHT] Synced remote flight (%zu ships, leader=#%u)",
                    memberNetIds.size(), memberNetIds[0]);
    }
    return ok;
}
} // namespace swmp
