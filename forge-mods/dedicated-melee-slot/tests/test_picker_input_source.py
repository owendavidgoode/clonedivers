"""Execute owned Lua decisions in Lua 5.1 with fake UI/OS/file adapters only.

Run: uv run --python 3.13 --no-project --with lupa python -m unittest discover
     -s forge-mods/dedicated-melee-slot/tests -p test_picker_input_source.py -v
No game DLL, capture, process, config, or input API is opened.
"""
from pathlib import Path
import sys
import unittest

from lupa.lua51 import LuaRuntime

SOURCE = Path(__file__).resolve().parents[1] / "picker/src/melee_picker.lua"


def between(text, first, last):
    return text[text.index(first):text.index(last, text.index(first))]


class PickerSourceTests(unittest.TestCase):
    def setUp(self):
        self.source = SOURCE.read_text(encoding="utf-8")
        self.lua = LuaRuntime(unpack_returned_tuples=True)
        setup = r'''
local focused, card_visible = true, true
local keys, writes, blocks = {}, {}, {}
local worlds, slot, widget, payload = {1, 2}, 0, 20, 30
local save_ok = true
local ui = {visible=true, handles={}, choice="none", notes=0}
local cfg = {hold_diverkit=0}
local state = {frames=1}
local TIP = {delay=.5,wall=function() return 0 end}
local sample = {x=10,y=10,down=false}
local engine = {Gui={resolution=function() return 1920,1080 end}, Application={},World={}}
engine.Application.main_world=function() return 1 end
engine.Application.worlds=function() return worlds end
local user = {GetAsyncKeyState=function(k) return keys[k] and 32768 or 0 end}
local bit = {band=function(a,b) return a==32768 and b==32768 and 32768 or 0 end}
local function game_focused() return focused end
local function find_card() if card_visible then return {x=0,y=111,w=420,h=42,slot=slot,card=widget,payload=payload} end end
local destroyed, destroy_error = {}, false
engine.World.destroy_gui=function(world, gui)
 destroyed[#destroyed+1]={world,gui}
 if destroy_error then error("simulated cleanup failure") end
end
local function ui_note() end
local function log() end
local function load_cfg() end
local function read_handles() return {} end
local function read_choice() return ui.choice end
local function pointer_sample() if focused then return sample end end
local function layout(card,opened) return {s=1,regions={},open=opened} end
local function hit(regions,x,y) if x<50 then return "box" elseif x<100 then return "m:machete" end end
local function write_choice(id) writes[#writes+1]=id; return save_ok end
local function draw(_,_,_,_,_,_,_,_,target) ui.world=target or worlds[2] end
local REVISION="picker lifecycle fixture"
local function prepare_scan() end
local function scan_step() return true end
local function resolve_globals() end
local function block_keys() blocks[#blocks+1]=state.frames end
local MELEES = {{id="none"},{id="machete"},{id="saber"}}
'''
        nav = between(self.source, "local VK_I,", "-- ------------------------------------------------------------------ signatures")
        pointer = between(self.source, "local function pointer_step", "local function draw")
        clear = between(self.source, "local function ui_clear()", "local TITLE_H")
        step = between(self.source, "local function ui_hide", "-- ------------------------------------------------------------------ driver")
        hold = between(self.source, "-- Holds DiverKit", "local function ui_hide")
        driver = self.source[self.source.index("local previous_update ="):]
        self.api = self.lua.execute(setup + nav + pointer + hold + clear + step +
                                    "\nlocal function start_driver()\n" + driver + "\nend\n" + r'''
return {
 tick=function(f6, i, k, x, down, focus, card, native)
   keys[0x75], keys[0x49], keys[0x4b] = f6, i, k
   keys[32], keys[87], keys[83] = native, native, native
   sample={x=x or 10,y=10,down=down or false}
   focused=focus~=false; card_visible=card~=false
   state.frames=state.frames+1; ui_step()
   return ui.open==true,#writes,ui.sel,writes[#writes]
 end,
 state=ui,
 cfg=cfg,
 transition=function(kind)
   if kind=="missing" then worlds={1}
   elseif kind=="menu" then worlds={1,3}
   elseif kind=="same" then worlds={1,2,3}
   elseif kind=="slot" then slot=slot+1; payload=payload+1
   elseif kind=="card" then widget=widget+1
   elseif kind=="owner" then widget=widget+1; payload=payload+1 end
 end,
 disable_gui=function() engine.Gui=nil end,
 worlds=function(live) worlds=live~=nil and (live and {1,2} or {1}) or nil end,
 hide_with_destroy_error=function() card_visible=false; destroy_error=true end,
 destroyed=destroyed,
 start=function()
    _G.update=function() end
    _G.shutdown=function(arg) return arg,42 end
    assert(start_driver())
    for _=1,242 do _G.update() end
 end,
 fail_draw=function() draw=function() error("simulated redraw failure") end end,
 block_count=function() return #blocks end,
 save_ok=function(value) save_ok=value end,
}
''')

    def tick(self, f6=False, i=False, k=False, x=10, down=False, focus=True, card=True, native=False):
        return self.api.tick(f6, i, k, x, down, focus, card, native)

    def hold_visible_panel(self):
        dk = self.lua.table(visible=True)
        self.api.cfg.hold_diverkit = 1
        self.lua.globals().CodexLoadouts = dk
        self.tick()
        self.assertFalse(dk.visible)
        return dk

    def test_hidden_card_restores_only_panel_held_by_picker(self):
        dk = self.hold_visible_panel()
        self.tick(card=False)
        self.assertTrue(dk.visible)
        self.setUp()
        hidden = self.lua.table(visible=False)
        self.lua.globals().CodexLoadouts = hidden
        self.api.cfg.hold_diverkit = 1
        self.tick()
        self.tick(card=False)
        self.assertFalse(hidden.visible)

    def test_replaced_panel_never_inherits_visibility_from_old_panel(self):
        old = self.hold_visible_panel()
        replacement = self.lua.table(visible=False)
        self.lua.globals().CodexLoadouts = replacement
        for _ in range(3):
            self.tick(x=140)
        self.assertTrue(old.visible)
        self.assertFalse(replacement.visible)

    def test_normal_idle_release_still_waits_three_frames(self):
        dk = self.hold_visible_panel()
        for _ in range(2):
            self.tick(x=140)
            self.assertFalse(dk.visible)
        self.tick(x=140)
        self.assertTrue(dk.visible)

    def test_invisible_picker_cannot_save_or_suppress_input(self):
        dk = self.hold_visible_panel()
        self.tick(f6=True)
        self.tick()
        self.tick(k=True)
        self.tick()
        before = self.api.block_count()
        self.api.transition("missing")  # loadout card still reports visible
        self.assertEqual(self.tick(f6=True)[:2], (False, 0))
        self.assertEqual(self.api.block_count(), before)
        self.assertTrue(dk.visible)
        for _ in range(25):
            self.assertEqual(self.tick()[:2], (False, 0))
        self.assertEqual(self.api.block_count(), before)
        self.assertTrue(dk.visible)

    def test_card_or_surface_change_cancels_press_then_allows_fresh_selection(self):
        for change in ("missing", "menu", "slot", "card", "owner"):
            with self.subTest(change=change):
                self.setUp()
                dk = self.hold_visible_panel()
                self.tick(f6=True)
                self.tick()
                self.tick(x=70, down=True)
                self.api.transition(change)
                self.assertEqual(self.tick(x=70)[:2], (False, 0))
                self.assertTrue(dk.visible)
                if change == "missing":
                    self.api.transition("menu")
                for _ in range(12):
                    self.assertEqual(self.tick(f6=True)[:2], (False, 0))
                self.tick()
                self.assertTrue(self.tick(f6=True)[0])
                self.tick()
                self.tick(x=70, down=True)
                self.assertEqual(self.tick(x=70), (False, 1, None, "machete"))

    def test_new_world_list_same_surface_preserves_selection(self):
        self.tick()
        self.tick(f6=True)
        self.tick()
        self.tick(x=70, down=True)
        self.api.transition("same")
        self.assertEqual(self.tick(x=70), (False, 1, None, "machete"))

    def test_gui_loss_releases_panel(self):
        dk = self.hold_visible_panel()
        self.api.disable_gui()
        self.tick()
        self.assertTrue(dk.visible)

    def test_gui_loss_retires_only_our_live_surface_once(self):
        for alive in (True, False):
            with self.subTest(live_world=alive):
                self.setUp()
                self.api.start()
                panel = self.hold_visible_panel()
                state = self.api.state
                state.gui, state.world, state.sig = "owned", 2, "drawn"
                self.api.worlds(alive)
                self.api.disable_gui()
                self.lua.globals().update()
                self.assertTrue(state.dead and panel.visible)
                self.assertEqual(len(self.api.destroyed), int(alive))
                if alive:
                    self.assertEqual((self.api.destroyed[1][1], self.api.destroyed[1][2]), (2, "owned"))
                self.assertEqual((state.gui, state.world, state.sig), (None, None, None))
                self.lua.globals().update()
                self.lua.globals().shutdown("done")
                self.assertEqual(len(self.api.destroyed), int(alive))

    def test_missing_world_list_defers_gui_release_to_shutdown(self):
        self.api.start()
        state = self.api.state
        state.gui, state.world = "owned", 2
        self.api.worlds(None)
        self.api.disable_gui()
        self.lua.globals().update()
        self.assertTrue(state.dead)
        self.assertEqual(len(self.api.destroyed), 0)
        self.api.worlds(True)
        self.lua.globals().shutdown("done")
        self.assertEqual(len(self.api.destroyed), 1)
        self.assertIsNone(state.gui)

    def test_failed_destroy_stops_replacement_and_never_retries_a_stale_handle(self):
        self.api.start()
        panel = self.hold_visible_panel()
        state = self.api.state
        state.gui, state.world = "owned", 2
        self.api.hide_with_destroy_error()
        self.lua.globals().update()
        self.assertTrue(state.dead and panel.visible)
        self.assertIsNone(state.gui)
        self.lua.globals().shutdown("done")
        self.assertEqual(len(self.api.destroyed), 1)

    def test_shutdown_forwards_return_values_even_if_destroy_throws(self):
        self.api.start()
        panel = self.hold_visible_panel()
        self.api.state.gui = "owned"
        self.api.hide_with_destroy_error()
        self.assertEqual(self.lua.globals().shutdown("done"), ("done", 42))
        self.assertTrue(panel.visible)
        self.assertIsNone(self.api.state.gui)
        self.assertEqual(len(self.api.destroyed), 1)

    def test_unknown_world_cancels_actions_before_deferred_surface_cleanup(self):
        panel = self.hold_visible_panel()
        self.tick(f6=True)
        self.tick()
        self.tick(x=70, down=True)
        state = self.api.state
        state.gui = "owned"
        before = self.api.block_count()
        self.api.worlds(None)
        for _ in range(22):
            self.assertEqual(self.tick(x=70)[:2], (False, 0))
        self.assertTrue(panel.visible)
        self.assertEqual(self.api.block_count(), before)
        self.assertEqual((state.gui, len(self.api.destroyed)), ("owned", 0))
        self.api.worlds(True)
        for _ in range(22):
            self.assertEqual(self.tick(f6=True)[:2], (False, 0))
        self.assertEqual(len(self.api.destroyed), 1)
        self.tick()
        self.assertTrue(self.tick(f6=True)[0])

    def test_error_and_shutdown_restore_held_panel(self):
        for event in ("draw error", "shutdown"):
            with self.subTest(event=event):
                self.setUp()
                self.api.start()
                dk = self.hold_visible_panel()
                if event == "shutdown":
                    self.assertEqual(self.lua.globals().shutdown("done"), ("done", 42))
                else:
                    self.api.fail_draw()
                    self.lua.globals().update()
                    self.assertTrue(self.api.state.dead)
                self.assertTrue(dk.visible)

    def test_fresh_f6_opens_without_selection_then_new_press_selects(self):
        self.tick()
        self.assertEqual(self.tick(f6=True)[:2], (True, 0))
        for _ in range(35):
            self.assertEqual(self.tick(f6=True)[:2], (True, 0))
        self.tick()
        self.tick(k=True)
        self.tick()
        self.assertEqual(self.tick(f6=True), (False, 1, None, "machete"))

    def test_already_held_on_first_hover_requires_release(self):
        self.assertFalse(self.tick(f6=True)[0])
        self.assertFalse(self.tick(f6=True)[0])
        self.tick()
        self.assertTrue(self.tick(f6=True)[0])

    def test_native_confirm_and_movement_are_never_bound_or_suppressed(self):
        self.tick()
        for x in (10, 120, 10):
            self.assertEqual(self.tick(x=x, native=True)[:2], (False, 0))
            self.tick(x=x)
        self.assertTrue(self.tick(f6=True, x=120)[0])
        self.tick()
        for _ in range(35):
            self.assertEqual(self.tick(native=True)[:3], (True, 0, 1))
        self.tick()
        self.assertEqual(self.tick(f6=True)[:2], (False, 1))
        for _ in range(12):
            self.assertEqual(self.tick(native=True)[:2], (False, 1))
        self.assertEqual(self.api.block_count(), 0)
        self.assertNotIn("consume_type", self.source)
        self.assertNotIn("MENU_ACTIONS", self.source)

    def test_focus_or_card_loss_disarms(self):
        for lost in ({"focus": False}, {"card": False}):
            with self.subTest(lost=lost):
                self.setUp()
                self.tick()
                self.tick(**lost)
                # A hidden card is rediscovered only every ten frames.
                for _ in range(20):
                    self.assertFalse(self.tick(f6=True)[0])
                self.tick()
                self.assertTrue(self.tick(f6=True)[0])

    def test_f6_works_off_badge_and_held_pointer_prevents_open(self):
        self.tick(x=120)
        self.assertTrue(self.tick(f6=True, x=120)[0])
        self.tick(x=120, down=True)
        self.assertFalse(self.tick(x=120)[0])
        self.tick(down=True, x=120)
        self.assertFalse(self.tick(f6=True, down=True)[0])
        self.assertFalse(self.tick(f6=True)[0])

    def test_mouse_drag_and_focus_loss_during_selection_cannot_save(self):
        for event in ({"focus": False}, {"x": 95, "down": True}, {"x": 120, "down": True}):
            with self.subTest(event=event):
                self.setUp()
                self.tick()
                self.tick(f6=True)
                self.tick(x=70, down=True)
                self.tick(**event)
                self.assertEqual(self.tick(x=70)[1], 0)

    def test_held_navigation_and_confirm_do_not_spill_into_mouse_open(self):
        self.tick()
        self.tick(down=True, k=True, f6=True)
        for _ in range(35):
            self.assertEqual(self.tick(k=True, f6=True)[:3], (True, 0, 1))
        self.tick()
        self.assertEqual(self.tick(k=True)[2], 2)

    def test_mouse_press_release_and_existing_navigation(self):
        self.tick()
        self.assertFalse(self.tick(down=True)[0])
        self.assertTrue(self.tick()[0])
        self.tick(i=True)
        self.assertEqual(self.api.state.sel, 3)
        self.tick()
        self.tick(k=True)
        self.assertEqual(self.api.state.sel, 1)
        self.tick()
        self.assertEqual(self.tick(f6=True)[3], "none")

    def test_mouse_held_on_entry_and_drag_do_not_click(self):
        self.tick(down=True)
        self.assertFalse(self.tick()[0])
        self.tick(down=True)
        self.tick(x=30, down=True)
        self.assertFalse(self.tick(x=30)[0])

    def test_closed_then_held_f6_cannot_reopen(self):
        self.tick()
        self.tick(f6=True)
        self.tick()
        self.tick(f6=True)
        self.assertFalse(self.tick(f6=True)[0])
        self.tick()
        self.assertTrue(self.tick(f6=True)[0])

    def test_failed_save_stays_open_and_retry_clears_visible_error(self):
        self.tick(); self.tick(f6=True); self.tick(); self.tick(k=True); self.tick()
        self.api.save_ok(False)
        self.assertTrue(self.tick(f6=True)[0])
        self.assertEqual(self.api.state.choice, 'none')
        self.assertTrue(self.api.state.save_error)
        self.assertFalse(bool(self.api.state.dead))
        self.tick(); self.api.save_ok(True)
        self.assertFalse(self.tick(f6=True)[0])
        self.assertEqual(self.api.state.choice, 'machete')
        self.assertFalse(bool(self.api.state.save_error))

    def test_save_error_redraws_actual_box_and_clears_on_success(self):
        clear = between(self.source, "local function ui_clear()", "local TITLE_H")
        draw_source = between(self.source, 'local function draw(', 'local function ui_note(')
        api = self.lua.execute(r'''
local ui,cfg,MELEES={}, {box_alpha=220,grid_alpha=220}, {}
local cfg_rev=0
local texts,created,destroyed,unavailable={},0,0,false
local function short_of() return "NONE" end
local engine={Application={},World={},Gui={},Material={},IdString64={from_hex=function(v)return v end}}
engine.Application.main_world=function()return 1 end
engine.Application.worlds=function()
 if unavailable then return nil end
 return {1,2}
end
engine.World.destroy_gui=function()destroyed=destroyed+1 end
engine.World.create_screen_gui=function()created=created+1;return {} end
engine.Color=function(...)return {...} end
engine.Vector3=function(...)return {...} end
engine.Vector2=setmetatable({x=function(v)return v[1] end},{__call=function(_,...)return {...} end})
engine.Gui.material=function()return {} end
engine.Gui.rect=function()end
engine.Gui.text_extents=function(gui,value,font,size)return {0,0},{#value*size*.5,size} end
engine.Gui.text=function(gui,value)texts[#texts+1]=value end
for _,name in ipairs({"set_scalar","set_vector2","set_vector4","set_texture"}) do engine.Material[name]=function()end end
''' + clear + draw_source + r'''
return function(failed, lost)
 unavailable=lost
 ui.save_error=failed
 draw({x=0,y=0,w=420,h=28},{s=1,box={x=0,y=0,w=200,h=28,text=12},open=true},
      {key="same",font="f",material="m",atlas="a"},"box",1280,720,"none",nil,2)
 return created,texts[#texts],destroyed
end
''')
        count, normal, destroyed = api(False)
        self.assertEqual((count, destroyed), (1, 0))
        # A redraw finds a target but cannot recheck its previous world.
        for i in range(40):
            count, _, destroyed = api(i % 2 == 0, True)
        self.assertEqual((count, destroyed), (1, 0))
        count, failed, destroyed = api(True)
        self.assertEqual((count, destroyed), (2, 1))
        self.assertIn('SAVE FAILED', failed)
        count, after, destroyed = api(False)
        self.assertEqual((count, after, destroyed), (3, normal, 2))

    def test_real_layout_clears_controls_and_hit_targets_at_all_scales(self):
        choices = between(self.source, "local MELEES =", "-- The stats panel")
        settings = between(self.source, "local SETTINGS =", "local function load_cfg")
        layout = between(self.source, "local TITLE_H", "-- Mouse position")
        render = self.lua.execute(choices + settings + layout + r"""
cfg = parse_cfg("box_x=213\nbox_y=82\neq_box_x=213\neq_box_y=78\nequip_y=370\nblock_keys=1\n")
return function(scale, slot, open)
 local card = {x=(75+450*slot)*scale,y=111*scale,w=420*scale,h=42*scale}
 local lay = layout(card,open)
 local function at(x,y) return hit(lay.regions,card.x+x*scale,y*scale) end
 assert(at(210,110)==nil and at(210,111)==nil and at(210,135)==nil)
 assert(at(210,72)=="box" and at(210,102)=="box" and at(210,70)==nil)
 assert(at(-1,90)==nil and at(421,90)==nil)
 assert(lay.box.x==card.x and lay.box.w==card.w)
 for _,y in ipairs({56,192,277,451,493,370,410,330}) do
   assert(at(210,y)==nil, "footer, card or Equipment collision")
 end
 if open then
   for i,m in ipairs(MELEES) do
     local row = lay.cells[i]
     assert(row.w==card.w and row.x==card.x)
     assert(at(210,511+(7-i)*34+17)=="m:"..m.id, m.id)
   end
   assert(at(210,750)=="grid" and at(210,779)==nil)
   return lay.box.y/scale,lay.grid.y/scale,(lay.grid.y+lay.grid.h)/scale
 end
 assert(not lay.grid and at(210,625)==nil)
 return lay.box.y/scale
end
""")
        for scale in (0.5, 2 / 3, 1, 4 / 3, 1.5, 2, 3, 4):
            for slot in range(4):
                with self.subTest(scale=scale, slot=slot):
                    self.assertAlmostEqual(render(scale, slot, False), 71)
                    for got, expected in zip(render(scale, slot, True), (71, 511, 777), strict=True):
                        self.assertAlmostEqual(got, expected)

    def test_full_source_syntax_and_visible_hint(self):
        # Compile only: the full module is never executed against FFI/native APIs.
        self.lua.execute("assert(loadstring(...))", self.source.replace("--@SIGS@", "{}"))
        self.assertIn("[F6]", self.source)
        self.assertNotIn("[SPACE]", self.source)
        self.assertNotIn("VK_SPACE", self.source)

    def test_filetime_precedence_executes_current_text(self):
        block = between(self.source, "local mtime_ok", "-- The melee id now")
        choose = self.lua.execute(r'''
local times,contents={},{}
local function doc_path() return "docs" end
local function env_path() return "logs" end
local ffi={cdef=function() end,new=function() return {written={}} end,C={}}
ffi.C.GetFileAttributesExA=function(path,level,info)
 local t=times[path]; if not t then return 0 end
 info.written.hi,info.written.lo=t[1],t[2]; return 1
end
local io={open=function(path)
 local text=contents[path]; if text==nil then return nil end
 return {read=function() return text end,close=function() end}
end}
''' + block + r'''
return function(ahi,alo,bhi,blo,a,b)
 times={docs=ahi and {ahi,alo},logs=bhi and {bhi,blo}}
 contents={docs=a,logs=b}; return current_text()
end
''')
        base = 134404704000000000
        for delta in (-17, -1, 0, 1, 17):
            a, b = base + delta, base
            self.assertEqual(choose(a >> 32, a & 0xffffffff, b >> 32, b & 0xffffffff,
                                    "machete", "saber"), "saber" if b > a else "machete")
        self.assertEqual(choose(1, 0xffffffff, 2, 0, "a", "b"), "b")
        self.assertEqual(choose(None, 0, None, 0, "a", "b"), "a")
        self.assertEqual(choose(None, 0, 2, 1, "a", "b"), "b")
        self.assertEqual(choose(2, 1, None, 0, "a", "b"), "a")
        self.assertEqual(choose(None, 0, 2, 1, None, "b"), "b")
        self.assertEqual(choose(2, 1, None, 0, "a", None), "a")


class PersistenceSourceTests(unittest.TestCase):
    def setUp(self):
        source = SOURCE.read_text(encoding='utf-8')
        owned = between(source, 'local function write_to(', 'local function label_of(')
        self.run_choice = LuaRuntime(unpack_returned_tuples=True).execute(r'''
local modes,events,closed,retained
local function env_path()return "logs" end
local function doc_path()return "docs" end
local function read_choice()return retained end
local function log(text)events[#events+1]=text end
local io={open=function(path)
 local mode=modes[path]
 if mode=="open-error" then return nil,"permission denied" end
 if mode=="open-throw" then error("open failed") end
 local file={}
 file.write=function()
   if mode=="write-error" then return nil,"disk full" end
   if mode=="write-throw" then error("write failed") end
   return file
 end
 file.close=function()
   closed=closed+1
   if mode=="close-error" then return nil,"flush failed" end
   if mode=="close-throw" then error("close failed") end
   return true
 end
 return file
end}
''' + owned + r'''
return function(logs,docs,readback)
 modes={logs=logs,docs=docs};events={};closed=0;retained=readback
 local ok,result=pcall(write_choice,"machete")
 return ok,result,table.concat(events,"\n"),closed
end
''')

    def test_failed_open_write_close_do_not_pass_from_stale_matching_readback(self):
        for mode in ('open-error', 'write-error', 'close-error'):
            with self.subTest(mode=mode):
                ok, result, log, closed = self.run_choice(mode, mode, 'machete')
                self.assertTrue(ok)
                self.assertFalse(result)
                self.assertNotIn('pick saved:', log)
                self.assertEqual(closed, 0 if mode=='open-error' else 2)

    def test_exceptional_io_refuses_without_crashing_and_still_closes(self):
        for mode in ('open-throw','write-throw','close-throw'):
            with self.subTest(mode=mode):
                ok, result, log, closed = self.run_choice(mode, mode, 'machete')
                self.assertTrue(ok)
                self.assertFalse(result)
                self.assertNotIn('pick saved:', log)
                self.assertEqual(closed, 0 if mode=='open-throw' else 2)

    def test_mixed_paths_need_one_success_and_matching_effective_readback(self):
        for logs,docs in (('success','write-error'),('close-error','success'),
                          ('open-error','success'),('success','open-error')):
            for readback in ('machete','saber'):
                with self.subTest(logs=logs,docs=docs,readback=readback):
                    ok,result,log,_ = self.run_choice(logs,docs,readback)
                    self.assertTrue(ok)
                    self.assertEqual(result,readback=='machete')
                    self.assertEqual('pick saved: machete' in log,readback=='machete')

    def test_both_success_still_require_readback_and_log_only_real_success(self):
        for readback in ('machete','saber'):
            ok,result,log,closed=self.run_choice('success','success',readback)
            self.assertTrue(ok)
            self.assertEqual(result,readback=='machete')
            self.assertEqual('pick saved: machete' in log,readback=='machete')
            self.assertEqual(closed,2)


if __name__ == "__main__":
    unittest.main(testRunner=unittest.TextTestRunner(stream=sys.stdout, verbosity=2))
