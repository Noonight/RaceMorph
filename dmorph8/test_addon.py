"""Lua 5.1 lifecycle tests with mocked WoW frames (no game access)."""
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE / "testdeps"))
from lupa.lua51 import LuaRuntime

SOURCE = (HERE.parent / "RaceMorph/RaceMorph.lua").read_text(encoding="utf-8")
MOCK = r'''
_now=100; _exists=true; _frames={}; _beat=0
UIParent={}; UISpecialFrames={}; SlashCmdList={}
function InterfaceOptions_AddCategory(frame) _category=frame end
function GetTime() return _now end
function UnitExists() return _exists end
local methods={}
function methods:SetScript(name,fn) self.scripts[name]=fn end
function methods:RegisterEvent(name) self.events[name]=true end
function methods:SetText(text) self.text=text end
function methods:Show() local was=self.shown; self.shown=true; if not was and self.scripts.OnShow then self.scripts.OnShow(self) end end
function methods:Hide() local was=self.shown; self.shown=false; if was and self.scripts.OnHide then self.scripts.OnHide(self) end end
function methods:SetParent(parent) self.parent=parent end
function methods:GetParent() return self.parent end
function methods:GetWidth() return 400 end
function methods:GetHeight() return 400 end
function methods:IsShown() return self.shown end
function methods:CreateFontString() return CreateFrame('FontString') end
function CreateFrame(kind,name,parent,template)
 local f={scripts={},events={},shown=true,kind=kind,name=name}
 setmetatable(f,{__index=function(t,k) return methods[k] or function() end end})
 table.insert(_frames,f)
 if name then _G[name]=f end
 return f
end
GameTooltip=CreateFrame('Tooltip')
function _event(name)
 for _,f in ipairs(_frames) do
  if f.events[name] and f.scripts.OnEvent then f.scripts.OnEvent(f,name) end
 end
end
function _step(dt)
 _now=_now+dt
 for _,f in ipairs(_frames) do if f.scripts.OnUpdate then f.scripts.OnUpdate(f,dt) end end
end
function _pulse(world,enabled,display,selected,ack)
 _beat=_beat+1
 DMORPH8_VERSION=4; DMORPH8_BUILD=13; DMORPH8_HEARTBEAT=_beat
 DMORPH8_WORLD=world; DMORPH8_ENABLED=enabled; DMORPH8_DISPLAY=display
 DMORPH8_SELECTED=selected; DMORPH8_ACK=ack
 _step(0.3)
end
function _command(race,gender)
 assert(type(DMORPH8_CMD)=='string' and DMORPH8_CMD~='', 'missing command')
 local seq,r,g=string.match(DMORPH8_CMD,'^(%d+):(%d+):(%d+)$')
 assert(tonumber(r)==race and tonumber(g)==gender, 'wrong command '..DMORPH8_CMD)
 return tonumber(seq)
end
function _choose(race,gender)
 if race==0 then SlashCmdList.RACEMORPH('reset')
 elseif race==1 and gender==0 then SlashCmdList.RACEMORPH('next')
 else error('fixture only chooses human male or reset') end
end
'''


def session(saved=None):
    lua = LuaRuntime(unpack_returned_tuples=True)
    lua.execute(MOCK)
    if saved:
        lua.globals().RaceMorphDB = lua.table_from(saved)
    lua.execute(SOURCE)  # Parses and executes the actual addon under Lua 5.1.
    return lua


lua = session()
lua.execute(r'''
assert(DMORPH8_READY=='1')
_event('PLAYER_ENTERING_WORLD'); _pulse(1,0,59,0,0)
_choose(1,0); local seq=_command(1,0)
_pulse(1,1,49,49,seq)
assert(RaceMorphDB.enabled and RaceMorphDB.race==1)

-- Loading lasts longer than the old heartbeat timeout.
_event('PLAYER_LEAVING_WORLD'); _exists=false
assert(DMORPH8_READY=='1','map leave must not disable bridge')
_pulse(0,1,0,49,seq); _step(20)
assert(RaceMorphDB.enabled and RaceMorphDB.race==1)
_exists=true; _event('PLAYER_ENTERING_WORLD')
-- Native state was lost too: cached addon choice restores it.
_pulse(1,0,59,0,seq); seq=_command(1,0)
assert(RaceMorphDB.enabled,'stale disabled status erased preference')
_pulse(1,1,49,49,seq)

-- A temporary event model is not a disabled morph or a lost connection.
_pulse(1,1,123456,49,seq)
assert(RaceMorphDB.enabled and RaceMorphDB.race==1)
_pulse(1,1,49,49,seq)

-- Manual reconnect needs no process restart and replays the current choice.
_step(11); SlashCmdList.RACEMORPH('reconnect')
_pulse(1,1,49,49,seq); seq=_command(1,0); _pulse(1,1,49,49,seq)

-- Fallback event restores readiness if ENTERING_WORLD was missed.
_event('PLAYER_LEAVING_WORLD'); _exists=false; _step(8)
_exists=true; _event('ZONE_CHANGED_NEW_AREA')
_pulse(1,1,49,49,seq); seq=_command(1,0); _pulse(1,1,49,49,seq)

-- Explicit reset stays reset across loading; never resurrect the old race.
_choose(0,0); seq=_command(0,0); _pulse(1,0,59,49,seq)
assert(not RaceMorphDB.enabled)
_event('PLAYER_LEAVING_WORLD'); _event('PLAYER_ENTERING_WORLD')
_pulse(1,0,59,49,seq); seq=_command(0,0); _pulse(1,0,59,49,seq)
assert(not RaceMorphDB.enabled)
_event('PLAYER_LOGOUT'); assert(DMORPH8_READY==nil)
''')

saved = session({"enabled": True, "race": 4, "gender": 1})
saved.execute(r'''
_event('PLAYER_ENTERING_WORLD'); _pulse(0,0,0,0,0)
_step(15)
assert(RaceMorphDB.race==4 and DMORPH8_CMD=='')
_pulse(1,0,59,0,0)
local seq=_command(4,1); _pulse(1,1,56,56,seq)
assert(RaceMorphDB.enabled and RaceMorphDB.race==4 and RaceMorphDB.gender==1)
''')

invalid = session({"enabled": True, "race": 9, "gender": 8})
invalid.execute(r'''
_event('PLAYER_ENTERING_WORLD'); _pulse(1,0,59,0,0)
assert(DMORPH8_CMD=='' and not RaceMorphDB.enabled)
''')
print("Lua 5.1 addon tests passed: zoning, reconnect, saved choice, effects, reset, reload.")

ui=session()
ui.execute("""
assert(not RaceMorphFrame:IsShown())
_event('PLAYER_ENTERING_WORLD'); _pulse(1,0,59,0,0)
assert(not RaceMorphFrame:IsShown())
assert(_category and _category.name=='RaceMorph')
SlashCmdList.RACEMORPH('')
assert(RaceMorphFrame:IsShown())
SlashCmdList.RACEMORPH('')
_event('PLAYER_LEAVING_WORLD'); _event('PLAYER_ENTERING_WORLD')
assert(not RaceMorphFrame:IsShown())
_category:Show()
assert(RaceMorphFrame:IsShown() and RaceMorphFrame:GetParent()==_category)
_category:Hide()
assert(not RaceMorphFrame:IsShown())
SlashCmdList.RACEMORPH('')
assert(RaceMorphFrame:IsShown() and RaceMorphFrame:GetParent()==UIParent)
""")
print('UI tests passed: hidden on login/zoning, options category opens panel.')

# Repeated round trips, as on arena entry/exit: delayed player availability
# after ENTERING_WORLD and loss of the native morph across each map load.
roundtrip=session({"enabled": True, "race": 1, "gender": 0})
roundtrip.execute(r''' 
local ack=0
for trip=1,6 do
 _event('PLAYER_LEAVING_WORLD'); _exists=false
 _pulse(0,1,0,49,ack); _step(12)
 _event('PLAYER_ENTERING_WORLD')
 _pulse(0,0,0,0,ack); _step(12)
 assert(DMORPH8_CMD=='' and RaceMorphDB.enabled)
 _exists=true; _pulse(1,0,58,0,ack)
 ack=_command(1,0); _pulse(1,1,49,49,ack)
 assert(RaceMorphDB.race==1 and RaceMorphDB.gender==0)
 assert(not RaceMorphFrame:IsShown())
end
''')
print('Repeated map round-trip tests passed (delayed player, restored choice, hidden panel).')

embedded=session()
embedded.execute(r'''
InterfaceOptionsFrame=CreateFrame('Frame','InterfaceOptionsFrame')
GameMenuFrame=CreateFrame('Frame','GameMenuFrame')
local closed={}
function HideUIPanel(frame)
 closed[frame]=true; frame:Hide()
 if frame==InterfaceOptionsFrame then _category:Hide() end
end
_event('PLAYER_ENTERING_WORLD'); _pulse(1,0,58,0,0)
for cycle=1,3 do
 _category:Show()
 assert(RaceMorphFrame:GetParent()==_category and RaceMorphFrame:IsShown())
 for _,f in ipairs(_frames) do
  if f.text=='Муж.' then f.scripts.OnClick(); break end
 end
 local seq=_command(1,0); _pulse(1,1,49,49,seq)
 assert(RaceMorphDB.race==1 and RaceMorphDB.gender==0)
 SlashCmdList.RACEMORPH('')
 assert(closed[InterfaceOptionsFrame])
 assert(RaceMorphFrame:GetParent()==UIParent and RaceMorphFrame:IsShown())
 SlashCmdList.RACEMORPH('')
 assert(not RaceMorphFrame:IsShown())
end
''')
print('Embedded options and standalone /rm tests passed.')
