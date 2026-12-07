-- The frontend gate's witness (run-frontend.sh): the project's movie plays in
-- Chimera's window for a fixed number of frames, then the Game State domain
-- is written out for the gate to compare with the native reference's.
-- The job file named by MINIHAWK_JOB:
--   frames=<how many frames>   out=<folder for the dump>   meta=<the result>
local function writeAll(path, data)
	local f = assert(io.open(path, "wb"))
	f:write(data)
	f:close()
end
local meta = {}
local function finish(status, detail)
	local lines = { "status=" .. status, "detail=" .. (detail or "") }
	for k, v in pairs(meta) do
		if k ~= "path" then lines[#lines + 1] = k .. "=" .. tostring(v) end
	end
	table.sort(lines)
	if meta.path then writeAll(meta.path, table.concat(lines, "\n") .. "\n") end
	client.exit()
end
local job = {}
for line in io.lines(os.getenv("MINIHAWK_JOB")) do
	local k, v = line:match("^([^=]+)=(.*)$")
	if k then job[k] = v end
end
meta.path = job.meta
pcall(function() client.speedmode(6400) end)
pcall(function() client.invisibleemulation(true) end)
local frames = tonumber(job.frames) or 100
while emu.framecount() < frames do
	emu.frameadvance()
end
meta.frames = emu.framecount()
meta.lag = emu.lagcount()
memory.usememorydomain("Game State")
local size = memory.getcurrentmemorydomainsize()
local bytes = memory.read_bytes_as_array(0, size, "Game State")
local chunks = {}
for i = 1, #bytes do chunks[i] = string.char(bytes[i]) end
writeAll(job.out .. "/gamestate.bin", table.concat(chunks))
finish("OK")
