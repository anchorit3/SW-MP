#pragma once

#include "MpHooks.h"

#include <windows.h>
#include <atomic>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace swmp::hooks_detail {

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


constexpr uintptr_t kAddrPeekMsgBranch       = 0x00492810; // jz 0x11 at +7 (0x00492817)
constexpr uintptr_t kAddrMainTickBranch      = 0x00492857; // jz 0x40 at +7 (0x0049285E)
constexpr uintptr_t kAddrMouseCoopLoadInstr  = 0x00426C35; // 8B 3D C8 55 64 00: mov edi, [006455C8h]
constexpr uintptr_t kAddrDisclExclusiveConst = 0x006455C8; // DWORD 0x00000001 (DISCL_EXCLUSIVE)

inline constexpr const char* kPauseLocKeys[3] = {
    "#UI_HINTGAMEPAUSED",
    "#UI_HINTGAME2X",
    "#UI_HINTGAME4X",
};

extern FnFlightAddPilot        g_origFlightAddPilot;
extern FnFlightSetLeaderPilot  g_origFlightSetLeaderPilot;
extern FnFlightIsVisible       g_origFlightIsVisible;
extern FnContactBadgeUpdate    g_origContactBadgeUpdate;
extern FnContactsPanelAddBadge g_origContactsPanelAddBadge;
extern FnContactsPanelTick     g_origContactsPanelTick;
extern FnFlightMemberSetRole   g_origFlightMemberSetRole;
extern FnWeaponToggle          g_origWeaponEnable;
extern FnWeaponToggle          g_origWeaponDisable;
extern ULONGLONG               g_lastContactsPanelSyncMs;
extern thread_local bool g_applyingRemoteFlight;
extern thread_local bool g_applyingRemoteStance;
extern uint32_t g_remoteFlightSeq;
extern FnSetPause        g_origSetPause;
extern FnPushScreen      g_origPushScreen;
extern FnSetState        g_origSetState;
extern FnMainTick        g_origMainTick;
extern FnApplyDamage     g_origCarcassApplyDmg;
extern FnApplyDamage     g_origShipApplyDmg;
extern FnPushCommand     g_origShipPushCmd;
extern FnSpawnShot       g_origSpawnShot;
extern FnMissileLaunch   g_origMissileLaunch;
extern FnCreateFloatMod  g_origCreateFloatMod;
extern FnComplexSpecBase g_origComplexSpecBase;
extern FnSimpleSpecBase  g_origSimpleSpecBase;
extern FnShipAttachedRadarCollect g_origShipAttachedRadarCollect;
extern FnPopScreen                g_origPopScreen;
extern FnResolveVoicePath         g_origResolveVoicePath;
extern FnBaseWindow2Init          g_origBaseWindow2Init;
extern FnSetCurrentTradeStation   g_origSetCurrentTradeStation;
extern FnGetCurrentState          g_origGetCurrentState;
extern FnHangarLaunchShip         g_origHangarLaunchShip;
extern FnHangarPlaceShip          g_origHangarPlaceShip;
extern bool g_installed;
extern void* g_worldMgr;
extern void* g_projMgr;
extern void* g_uiScreenStack;
extern void* g_activeBaseWindow2;
extern void* g_registeredLuaState;
extern std::unordered_map<uint32_t, uint32_t> g_hostLocalIdToNetId;
extern std::unordered_map<void*, std::string> g_lootNameByPtr;
extern std::unordered_map<std::string, uint32_t> g_localPilotToNetId;
extern std::vector<StationStockItem> g_preTradeStationStock;
extern std::atomic<int32_t> g_currentPauseMode;
extern std::atomic<bool> g_emptyArenaMapLoaded;
extern std::atomic<bool> g_matchEndDialogShown;
extern std::atomic<bool> g_returnToLobbyRequested;
extern std::atomic<ULONGLONG> g_arenaLoadStartedMs;
extern std::atomic<bool> g_coopRadarSharingActive;
extern std::atomic<bool> g_coopRadarScanLogged;
extern std::atomic<bool> g_baseHangarOpen;
extern std::atomic<bool> g_dockedAtShopStation;
extern std::atomic<bool> g_dockPromptActive;
extern std::atomic<bool> g_dockPromptSuppressedUntilExit;
extern std::atomic<int>  g_pendingDockAction;
extern ULONGLONG g_lastDockCheckMs;
extern bool g_lobbyMenuLocPatched;
extern bool g_origPauseLocCached;
extern bool g_pauseLocAttributed;
extern std::string g_origPauseLoc[3];
extern bool g_autoBootEnabled;
extern bool g_introSkipped;
extern bool g_pendingAutoLoadArena;
extern bool g_autoArenaTriggered;
extern int  g_autoLoadWaitTicks;
extern thread_local bool g_applyingRemotePause;
extern thread_local bool g_applyingRemoteOrder;
extern thread_local bool g_applyingRemoteDeath;
extern thread_local bool g_applyingRemoteShot;
extern thread_local bool g_applyingRemoteDock;
extern thread_local bool g_applyingRemoteLoot;
extern thread_local bool g_applyingRemoteSpecial;
extern bool g_bgPatchedPeek;
extern bool g_bgPatchedTick;
extern bool g_mouseCoopPatched;

void* ResolveWorldManager();
int RunLuaStringSEH(const char* luaCode);
int32_t __fastcall Hook_GetCurrentState(void* ecx, void*);
int __fastcall Hook_SetState(void* ecx, void*, int32_t state);
int __fastcall Hook_MainTick(void* ecx, void*);
uintptr_t GetCarcassListHeadSEH();
bool TryStepCarcassNodeSEH(uintptr_t node, uintptr_t& outCarcass, uintptr_t& outNextNode);
bool TryReadCarcassNetIdNoBodyCheckSEH(uintptr_t carcassPtr, bool arenaOnly, uint32_t& outId);
bool TryReadCarcassNetIdSEH(uintptr_t carcassPtr, bool arenaOnly, uint32_t& outId);
bool IsShipCarcassSEH(uintptr_t carcassPtr);
uint32_t ReadLocalEntityIdSEH(uintptr_t carcassPtr);
bool IsShipDockedSEH(void* carcass);
void UpdateDockedShipVitalsSEH(void* carcass, float curHP, float curShield, bool hasShield);
bool TryReadShipStateSEH(uintptr_t carcassPtr, bool arenaOnly, LiveShipState& outState);
bool TryReadShipTransformSEH(void* carcass, float outPos[3], float outQuat[4]);
bool ReadIsDeadSEH(void* carcass);
bool KillShipNativeSEH(void* carcass);
void ApplyShipTransformAndHpSEH(void* carcass, const float pos[3], const float quat[4], float curHP, float curShield, bool hasShield, bool remoteDead);
bool TryReadCarcassPosSEH(uintptr_t carcassPtr, float outPos[3]);
float ReadCurHpSEH(void* carcass);
void* FindCarcassByExactNameSEH(const char* targetName);
void* FindCarcassByNetIdNoBodyCheckSEH(uint32_t targetNetId);
void* __stdcall Hook_ResolveVoicePath(const char* relVoicePath);
bool TryReadModuleContainerSEH(uintptr_t ptr, LiveLootContainer& outLoot);
void* SpawnSyncedLootContainerSEH(const char* modName, const float pos[3]);
bool RemoveLootContainerSEH(void* containerPtr);
int __fastcall Hook_ShipAttachedRadarCollect(void* self, void* edx, void* outVisibleList);
bool ExecuteRemoteOrderSEH(void* ship, OrderType orderType, void* targetShip, const float destPos[3], uint32_t moveFlags);
bool ExecuteRemoteRoundPatrolSEH(void* ship, const MsgRoundPatrolOrder& msg);
bool IsFlightLeaderSEH(void* ship);
bool ApplyRemoteWingRoleSEH(void* ship, int32_t role);
void __fastcall Hook_FlightMemberSetRole(void* ecx, void*, int32_t role);
int __fastcall Hook_ShipPushCommand(void* ecx, void*, const void* cmd);
bool CollectFlightMembersFromPtrSEH(void* flight, bool arenaMode, std::vector<uint32_t>& outMemberNetIds);
void* GetShipFlightSEH(void* ship);
int __fastcall Hook_FlightAddPilot(void* ecx, void*, void* pilot);
void __fastcall Hook_FlightSetLeaderPilot(void* ecx, void*, void* pilot);
int __fastcall Hook_FlightIsVisible(void* ecx, void*);
int __fastcall Hook_ContactBadgeUpdate(void* ecx, void*, float dt);
void* __fastcall Hook_ContactsPanelAddBadge(void* ecx, void*, void* flight);
void __fastcall Hook_ContactsPanelTick(void* ecx, void*, float dt);
bool ApplyRemoteFlightGroupSEH(const uint32_t* memberNetIds, size_t memberCount);
bool ApplyRemoteWeaponToggleSEH(void* ship, uint8_t slotIndex, bool enabled);
void __fastcall Hook_WeaponEnable(void* ecx, void*);
void __fastcall Hook_WeaponDisable(void* ecx, void*);
float __fastcall Hook_CarcassApplyDamage(void* ecx, void*, float dmg, uint32_t a, uint32_t b, uint32_t c, uint32_t d);
float __fastcall Hook_ShipApplyDamage(void* ecx, void*, float dmg, uint32_t a, uint32_t b, uint32_t c, uint32_t d);
void* ResolveProjectileManager();
bool ReplayWeaponShotSEH(void* projMgr, EngineRefPoint* refPt, const MsgWeaponShot& msg, uint32_t localShooterEntId);
bool ReplayMissileLaunchSEH(const MsgMissileLaunch& msg, void* localOwnerShip, void* localTargetShip);
int __fastcall Hook_SpawnShot(void* ecx, void*, void* refPt, const float* dirVec3, uint32_t arg2, uint32_t arg3, uint32_t shotClass, uint32_t visualIdx, uint32_t arg6, float damage, uint32_t shooterEntId);
void* __cdecl Hook_MissileLaunch(const void* rocketDesc, void* ownerShip, const float* launchPos, const float* launchQuat, float initSpeed, void* targetShip, uint32_t extraParam);
void* __fastcall Hook_CreateFloatingModule(void* modFactory, void*, const char* modName);
bool CollectShipCombatHudStateSEH(void* ship, uint32_t shipId, MsgShipCombatHudSync& outMsg);
bool ApplyRemoteShipCombatHudStateSEH(void* ship, const MsgShipCombatHudSync& msg);
bool ExecuteRemoteSpecialSEH(void* casterShip, void* targetShip, uint32_t actionType, bool isComplex, bool isClientReplay);
int __fastcall Hook_ComplexSpecialExecuteBase(void* ecx, void*, void* targetShip);
int __fastcall Hook_SimpleSpecialExecuteBase(void* ecx, void*);
void* ReadBigShipHangarSEH(void* bigShip);
void* HangarGetShipSEH(void* hangar, int32_t slotIdx);
int32_t HangarFindShipSlotSEH(void* hangar, void* ship);
void ResetLaunchControllerBayLockSEH(void* hangar, bool zeroLaunchTimer);
void EnsureDockLuaCallbacksRegisteredSEH();
int __fastcall Hook_SetCurrentTradeStation(void* ecx, void*, void* stationCarcass);
int32_t __fastcall Hook_HangarPlaceShip(void* ecx, void*, void* fighterShip, int32_t flag);
int32_t __fastcall Hook_HangarLaunchShip(void* ecx, void*, int32_t slotIdx);
bool PatchLocMapEntrySEH(const char* upperKey, const char* textCp1250);
void EnsureLobbyMenuLocPatched();
void __fastcall Hook_SetPause(void* ecx, void*, int32_t mode);
void EnforceArenaNoCampaignUiFlagSEH();
void SwitchBaseWindowTabSEH(void* baseWin, int32_t tabId);
void* __fastcall Hook_PushScreen(void* ecx, void*, int32_t screenId, int32_t flag);
int __fastcall Hook_PopScreen(void* ecx, void*, int32_t flag);
int __fastcall Hook_BaseWindow2Init(void* ecx, void*);
bool EnsureEmptyArenaLevelFiles();
bool VfsFileExistsSEH(const char* path);
bool StartLevelAndEnterGameSEH(void* worldMgr, const char* levelName);

} // namespace swmp::hooks_detail
