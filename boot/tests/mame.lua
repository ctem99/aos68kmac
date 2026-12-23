-- tests/mame.py's side of a MAME run: the machine goes on by the seconds asked for and stands while the host reads a line
-- from the FIFO MAME_BED_IN, a statement in Lua; its result (one line, or the error behind "!") goes to MAME_BED_OUT. The host
-- gone: the read ends and so does the run. Everything happens at a time of the machine's own clock (emu.wait), whatever the
-- host's load.
local fi = assert(io.open(os.getenv("MAME_BED_IN"), "r"))
local fo = assert(io.open(os.getenv("MAME_BED_OUT"), "w"))
local m, bed = manager.machine, { fields = {} }
local cpu = m.devices[":maincpu"]
local sp = cpu.spaces["program"]

function bed.time() return string.format("%.6f", m.time:as_double()) end

-- n bytes at a logical address (the CPU's translation tables)
function bed.read(a, n)
  local t = {}
  for i = 0, n - 1 do t[#t + 1] = string.format("%02x", sp:readv_u8(a + i)) end
  return table.concat(t)
end

function bed.write(a, hex)
  for i = 0, #hex // 2 - 1 do sp:writev_u8(a + i, tonumber(hex:sub(2 * i + 1, 2 * i + 2), 16)) end
end

function bed.regs()
  local t = {}
  for _, k in ipairs({ "PC", "SR", "D0", "D1", "D2", "D3", "D4", "D5", "D6", "D7", "A0", "A1", "A2", "A3", "A4", "A5", "A6", "SP", "VBR" }) do
    local ok, v = pcall(function() return cpu.state[k].value end)
    if ok then t[#t + 1] = string.format("%s=%x", k, v) end
  end
  return table.concat(t, " ")
end

for tag, port in pairs(m.ioport.ports) do
  if tag:find("macadb:KEY") then
    for name, f in pairs(port.fields) do bed.fields[name:lower():match("^(%S)  ") or name:lower()] = f end   -- "t  T": t
  end
end

function bed.keys()
  local t = {}
  for k in pairs(bed.fields) do t[#t + 1] = k end
  table.sort(t)
  return table.concat(t, "\t")
end

function bed.key(name, down) bed.fields[name]:set_value(down) end

local function field(port)
  for _, f in pairs(m.ioport.ports[":macadb:" .. port].fields) do return f end
end

function bed.button(down) m.ioport.ports[":macadb:MOUSE0"].fields["Mouse Button 0"]:set_value(down) end

-- the mouse's counters x and y (0-255) set
function bed.mouse(x, y)
  field("MOUSE1"):set_value(x); field("MOUSE2"):set_value(y)
end

-- the screen as the video chip draws it: "<width> <height>", the pixels (32-bit, host's byte order) into the file
function bed.picture(path)
  local s = m.screens[":iosb:screen"] or m.screens:at(1)
  local p, w, h = s:pixels()
  local f = assert(io.open(path, "wb")); f:write(p); f:close()
  return string.format("%d %d", w, h)
end

-- MAME 0.289 stacks the 68040's access fault frame with SIZE 0, a long, for every access (m68kcpu.h m68ki_stack_frame_0111).
-- M68040 User's Manual 8.4.6.2: "The SIZE field corresponds to the original access size" (SSW bits 6-5: 0 long, 1 byte, 2 word,
-- 3 line). The cartridge takes the registers written from it: a byte written to BLTCON0L at $5B counted as BLTSIZV and
-- BLTSIZH too and started a blit. So the field is filled in from the instruction, after the frame is on the stack and before
-- the handler runs: when the CPU reads vector 2.
bed.sized = 0
local function op_size(op)
  local t, s = op >> 12, (op >> 6) & 3
  local bits = ({ [0] = 1, 2, 0 })[s]
  if t == 1 then return 1 elseif t == 3 then return 2 elseif t == 2 or t == 6 or t == 7 then return 0 end
  if t == 0 then
    if op & 0xF9C0 == 0x08C0 and op & 0x0600 ~= 0 then return ({ 1, 2, 0 })[(op >> 9) & 3] end   -- CAS
    if op & 0x0100 ~= 0 or op & 0xFF00 == 0x0800 then return 1 end                                -- bit instructions, MOVEP
    return bits or 0
  elseif t == 4 then
    if op & 0xFFC0 == 0x4AC0 or op & 0xFFC0 == 0x4800 then return 1 end                           -- TAS, NBCD
    if op & 0xFFC0 == 0x40C0 or op & 0xFFC0 == 0x42C0 then return 2 end                           -- MOVE from SR, CCR
    if op & 0xFB80 == 0x4880 then return s == 2 and 2 or 0 end                                    -- MOVEM
    if op & 0xFFC0 == 0x4840 or op & 0xFF00 == 0x4E00 then return 0 end                           -- PEA, JSR, LINK
    if s == 3 then return 2 end                                                                   -- MOVE to CCR, SR
    return bits
  elseif t == 5 then return bits or 1                                                             -- ADDQ, SUBQ; Scc
  elseif t == 8 or t == 12 then
    if op & 0x01F0 == 0x0100 then return 1 end                                                    -- SBCD, ABCD
    return bits or 2
  elseif t == 9 or t == 11 or t == 13 then return bits or (op & 0x0100 ~= 0 and 0 or 2)
  elseif t == 14 then return op & 0x0800 == 0 and 2 or 0                                          -- shifts; bit fields
  elseif op & 0xFF00 == 0xF600 then return 3 end                                                  -- MOVE16
  return 0
end

local busy = false
local function fill_size()
  if busy or cpu.state.VBR == nil then return end
  busy = true
  local f = cpu.state.SP.value
  if sp:readv_u16(f + 6) == 0x7008 then
    local ssw = sp:readv_u16(f + 12)
    if ssw & 0x0460 == 0x0400 and ssw & 3 == 1 then      -- an MMU fault on data
      local n = op_size(sp:readv_u16(sp:readv_u32(f + 2)))
      if n ~= 0 then sp:writev_u16(f + 12, ssw | n << 5); bed.sized = bed.sized + 1 end
    end
  end
  busy = false
end

-- the taps on vector 2: at address 0 and in every table VBR has pointed to, by its physical address
local taps, seen_vbr = {}, { [0] = true }
local function tap_vector(p) taps[#taps + 1] = sp:install_read_tap(p + 8, p + 11, "vector2", function() fill_size() end) end
local function watch_vbr()
  local v = cpu.state.VBR.value
  if seen_vbr[v] or v & 3 ~= 0 then return end
  seen_vbr[v] = true
  local w = {}
  for i = 0, 15 do w[i] = sp:readv_u32(v + 4 * i) end
  for p = v & 0xFFF, 0x87FFFFF, 0x1000 do
    if sp:read_u32(p + 8) == w[2] then
      local same = true
      for i = 0, 15 do if sp:read_u32(p + 4 * i) ~= w[i] then same = false; break end end
      if same then tap_vector(p) end
    end
  end
end
tap_vector(0)

-- MAME 0.289 loads the VIA's timer 1 anew from its counter at every write to the ACR (6522via.cpp, case VIA_ACR); in the
-- timer's last 3 clocks the counter it computes is below 0 and becomes $FFFF, and the timer stands still for 84 ms. The ADB
-- writes the ACR at every change of direction. No counter that runs freely is above its latch: one that is gets the latch.
bed.t1_mended = 0
local VIA1 = 0x50F00000
local function mend_t1()
  if sp:read_u8(VIA1 + 0x1600) & 0x40 == 0 then return end
  local latch = sp:read_u8(VIA1 + 0x0E00)
  if sp:read_u8(VIA1 + 0x0A00) > latch then
    sp:write_u8(VIA1 + 0x0A00, latch); bed.t1_mended = bed.t1_mended + 1
  end
end
taps[#taps + 1] = sp:install_write_tap(VIA1 + 0x1600, VIA1 + 0x1603, "acr", function()
  coroutine.wrap(function() emu.wait(5e-6); mend_t1() end)()
end)

-- dafb.cpp ends MAME with a fatal error when the animation line's interrupt (Swatch interrupt mask +$104, bit 1) is enabled:
-- the bit is taken out of the write, so that interrupt never comes on this bed
taps[#taps + 1] = sp:install_write_tap(0xF9800104, 0xF9800107, "swatch", function(_, data) return data & ~2 end)

local env = setmetatable({ bed = bed, m = m, cpu = cpu, sp = sp }, { __index = _G })
local STEP = emu.attotime.from_msec(20)
local function serve()
  while true do
    fo:write(bed.time(), "\n"); fo:flush()
    while true do
      local l = fi:read("l")
      if l == nil then m:exit(); return end
      local s = l:match("^run ([%d.]+)$")
      if s then
        -- in steps of 20 ms, so that a table VBR is set to has its tap soon after
        local till = m.time + emu.attotime.from_double(tonumber(s))
        while till - m.time > STEP do emu.wait(STEP); watch_vbr() end
        emu.wait(till - m.time)
        break
      end
      if l == "exit" then m:exit(); return end
      local fn, err = load(l, "host", "t", env)
      local ok, r = false, err
      if fn then ok, r = pcall(fn) end
      fo:write(ok and "" or "!", (tostring(r):gsub("\n", " ")), "\n"); fo:flush()
    end
  end
end

-- an error outside a statement ends the run (the host sees MAME's end), not the script alone
coroutine.wrap(function()
  local ok, err = pcall(serve)
  if not ok then io.stderr:write("mame.lua: ", tostring(err), "\n"); m:exit() end
end)()
