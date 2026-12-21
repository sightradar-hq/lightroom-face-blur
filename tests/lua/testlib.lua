-- Tiny test helper for Lua 5.1. MIT licence, SightRadar team.
local T = { passed = 0, failed = 0 }
function T.eq(a, b, msg)
  if a ~= b then error(string.format("%s: expected %s, got %s", msg or "eq", tostring(b), tostring(a)), 2) end
end
function T.ok(v, msg) if not v then error((msg or "expected true"), 2) end end
function T.case(name, fn)
  local ok, err = pcall(fn)
  if ok then T.passed = T.passed + 1; print("ok   " .. name)
  else T.failed = T.failed + 1; print("FAIL " .. name .. "\n     " .. tostring(err)) end
end
function T.finish()
  print(string.format("\n%d passed, %d failed", T.passed, T.failed))
  os.exit(T.failed == 0 and 0 or 1)
end
return T
