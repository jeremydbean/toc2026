-- Drive the autopilot brain over stdin/stdout, for tests against a real
-- local game (tests/test_mudlet_autopilot.py). Each input line is a Lua
-- expression: ev("gmcp", "Room.Info", {...}), ev("line", "text"),
-- ev("tick", <seconds>), ev("cmd", "start"). Output: SEND <command> and
-- LOG <message> lines, then OK after each input line.
local here = (arg and arg[0] or ""):match("^(.*)/[^/]*$") or "."
package.path = here .. "/?.lua;" .. package.path
local AP = require("autopilot")

local clock = 0
local bot = AP.new({
  send = function(c) io.write("SEND ", c, "\n") end,
  log = function(m) io.write("LOG ", m, "\n") end,
  now = function() return clock end,
})

function ev(kind, a, b)
  if kind == "gmcp" then bot:gmcp(a, b)
  elseif kind == "line" then bot:line(a)
  elseif kind == "tick" then clock = a; bot:tick()
  elseif kind == "cmd" then bot:command(a)
  elseif kind == "set" then bot.cfg[a] = b
  end
end

for input in io.lines() do
  local chunk, err = load(input)
  if not chunk then io.write("LOG harness: ", err, "\n")
  else
    local ok, e = pcall(chunk)
    if not ok then io.write("LOG harness error: ", tostring(e), "\n") end
  end
  io.write("OK\n")
  io.flush()
end
