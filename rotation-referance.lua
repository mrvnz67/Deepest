--[[
    ROTATION BOT - CLEAN REFERENCE
    Flow:
    CHECK BP -> PNB -> PLANT -> HARVEST -> LOOP

    Note:
    Script ini merupakan referensi logic.
    Sesuaikan API dan packet dengan environment bot.
]]

-- ==========================================
-- CONFIGURATION
-- ==========================================

local CONFIG = {
    blockId = 4584,
    seedId = 4585,

    world = "nama_world|idDoor",

    pnbDelay = 120,
    plantDelay = 150,
    harvestDelay = 150,
    collectDelay = 100,

    pnbWidth = 5,
    pnbDirection = "up",

    harvestBlockLimit = 180,
    plantSeedLimit = 40,

    startX = 3,
    startY = 1
}

-- ==========================================
-- STATE
-- ==========================================

local STATE = {
    CHECK_BP = "check_bp",
    PNB = "pnb",
    PLANT = "plant",
    HARVEST = "harvest",
    RECOVERY = "recovery"
}

local currentState = STATE.CHECK_BP
local running = true
local busy = false

-- ==========================================
-- UTILITIES
-- ==========================================

local function log(message)
    doLog("[ROTATION] " .. tostring(message))
end

local function sleepRandom(delay)
    sleep(math.random(delay, delay + 50))
end

local function inventoryAmount(itemId)
    for _, item in pairs(getInventory()) do
        if item.id == itemId then
            return item.amount
        end
    end

    return 0
end

local function getBlockAmount()
    return inventoryAmount(CONFIG.blockId)
end

local function getSeedAmount()
    return inventoryAmount(CONFIG.seedId)
end

local function getPosition()
    local player = getLocal()

    return math.floor(player.pos.x / 32),
           math.floor(player.pos.y / 32)
end

local function isWorldReady()
    return getLocal() ~= nil and getWorld() ~= nil
end

local function changeState(state)
    if currentState ~= state then
        currentState = state
        log("State: " .. state)
    end
end

-- ==========================================
-- COLLECT
-- ==========================================

local function collectDrops()
    local objects = getWorldObject()

    for _, object in pairs(objects) do
        if not running then
            return
        end

        sendPacketRaw(false, {
            type = 11,
            value = object.oid,
            x = object.pos.x,
            y = object.pos.y
        })

        sleep(5)
    end
end

-- ==========================================
-- MOVEMENT
-- ==========================================

local function moveTo(x, y)
    if not running then
        return false
    end

    local ok = pcall(function()
        findPath(x, y)
    end)

    if not ok then
        log("Movement failed")
        return false
    end

    sleep(CONFIG.plantDelay)

    return true
end

-- ==========================================
-- PACKET
-- ==========================================

local function sendAction(actionType, value, x, y)
    local player = getLocal()

    if not player then
        return false
    end

    local ok = pcall(function()
        sendPacketRaw(false, {
            type = actionType,
            value = value,
            x = player.pos.x,
            y = player.pos.y,
            punchx = x,
            punchy = y
        })
    end)

    return ok
end

-- ==========================================
-- PNB
-- ==========================================

local function getPNBOffsets()
    if CONFIG.pnbWidth == 1 then
        return {0}
    elseif CONFIG.pnbWidth == 3 then
        return {-1, 0, 1}
    elseif CONFIG.pnbWidth == 5 then
        return {-2, -1, 0, 1, 2}
    end

    return {0}
end

local function runPNB()
    changeState(STATE.PNB)

    if getBlockAmount() <= 0 then
        return
    end

    if not moveTo(CONFIG.startX, CONFIG.startY) then
        return
    end

    local direction = CONFIG.pnbDirection == "up" and -1 or 1

    while running and getBlockAmount() > 0 do

        if getSeedAmount() >= CONFIG.plantSeedLimit then
            break
        end

        local px, py = getPosition()
        local acted = false

        for _, offset in ipairs(getPNBOffsets()) do
            if not running or getBlockAmount() <= 0 then
                break
            end

            local tx = px + offset
            local ty = py + direction
            local tile = checkTile(tx, ty)

            if tile then
                if tile.fg == CONFIG.blockId then
                    sendAction(3, 18, tx, ty)
                    sleep(CONFIG.pnbDelay)
                    collectDrops()
                    acted = true
                    break

                elseif tile.fg == 0 then
                    -- Pastikan posisi valid dan mendukung placement.
                    local below = checkTile(tx, ty + 1)

                    if below and below.fg ~= 0 then
                        sendAction(3, CONFIG.blockId, tx, ty)
                        sleep(CONFIG.pnbDelay)
                        acted = true
                        break
                    end
                end
            end
        end

        if not acted then
            sleep(100)
        end
    end

    sleep(400)
    collectDrops()

    changeState(STATE.PLANT)
end

-- ==========================================
-- PLANT
-- ==========================================

local function findPlantTiles()
    local result = {}

    for y = 0, 53 do
        for x = 0, 99 do
            local tile = checkTile(x, y)
            local below = checkTile(x, y + 1)

            if tile and below
                and tile.fg == 0
                and below.fg ~= 0
                and below.fg % 2 == 0 then

                table.insert(result, {
                    x = x,
                    y = y
                })
            end
        end
    end

    return result
end

local function runPlant()
    changeState(STATE.PLANT)

    while running and getSeedAmount() > 0 do
        local tiles = findPlantTiles()

        if #tiles == 0 then
            break
        end

        local target = tiles[1]

        if moveTo(target.x, target.y) then
            local current = checkTile(target.x, target.y)

            if current and current.fg == 0 then
                sendAction(3, CONFIG.seedId, target.x, target.y)
                sleep(CONFIG.plantDelay)
            end
        end
    end

    collectDrops()
    changeState(STATE.HARVEST)
end

-- ==========================================
-- HARVEST
-- ==========================================

local function findReadyTrees()
    local result = {}

    for y = 0, 53 do
        for x = 0, 99 do
            local tile = checkTile(x, y)
            local extra = getExtraTile(x, y)

            if tile
                and tile.fg == CONFIG.seedId
                and extra
                and extra.ready then

                table.insert(result, {
                    x = x,
                    y = y
                })
            end
        end
    end

    return result
end

local function runHarvest()
    changeState(STATE.HARVEST)

    while running do
        if getBlockAmount() >= CONFIG.harvestBlockLimit then
            changeState(STATE.PNB)
            return
        end

        if getSeedAmount() >= CONFIG.plantSeedLimit then
            changeState(STATE.PLANT)
            return
        end

        local trees = findReadyTrees()

        if #trees == 0 then
            collectDrops()
            sleep(1000)
            return
        end

        local target = trees[1]

        if moveTo(target.x, target.y) then
            local tile = checkTile(target.x, target.y)
            local extra = getExtraTile(target.x, target.y)

            if tile
                and tile.fg == CONFIG.seedId
                and extra
                and extra.ready then

                sendAction(3, 18, target.x, target.y)

                sleep(CONFIG.harvestDelay)
                collectDrops()
            end
        end
    end
end

-- ==========================================
-- INITIALIZATION
-- ==========================================

local function initialize()
    log("Initializing Rotation")

    sendPacket(3, "action|join_request\nname|" .. CONFIG.world)

    local timeout = os.time() + 15

    while running and os.time() < timeout do
        if isWorldReady() then
            return true
        end

        sleep(250)
    end

    return false
end

-- ==========================================
-- MAIN LOOP
-- ==========================================

local function main()
    if not initialize() then
        log("World initialization failed")
        return
    end

    log("Rotation started")

    while running do

        if not isWorldReady() then
            changeState(STATE.RECOVERY)
            sleep(500)
        else
            collectDrops()

            if currentState == STATE.CHECK_BP then

                if getBlockAmount() > 0 then
                    changeState(STATE.PNB)
                else
                    changeState(STATE.HARVEST)
                end

            elseif currentState == STATE.PNB then

                runPNB()

            elseif currentState == STATE.PLANT then

                runPlant()

            elseif currentState == STATE.HARVEST then

                runHarvest()

            elseif currentState == STATE.RECOVERY then

                if isWorldReady() then
                    changeState(STATE.CHECK_BP)
                end
            end

            sleep(100)
        end
    end

    log("Rotation stopped")
end

main()