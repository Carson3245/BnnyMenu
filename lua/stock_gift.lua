-- stock_gift.lua — YimMenuV2 Lua
-- Gifts to players who run no menu. Stock path only: the car is spawned beside
-- the recipient, tagged for their account, ownership is migrated to them, and
-- they are seated. They store it from their own garage door.
-- Needs the fork build with the Lua bridge for PlayerCommand and StringCommand
-- (CommandMgr.cpp patch: get_command returns PlayerCommand + StringCommand).

local MENU_NAME = "Stock Gift"

local function cmd(name)
    return commandmgr.get_command(name)
end

local function set(name, value)
    local c = cmd(name)
    if not c then return false end
    c:set_value(value)
    return true
end

local function fire(name)
    local c = cmd(name)
    if not c then return false end
    c:call()
    return true
end

-- Car list: model name, display name. Verified keys.
local CARS = {
    { "oppressor2", "Oppressor Mk II" },
    { "deluxo", "Deluxo" },
    { "vigilante", "Vigilante" },
    { "scramjet", "Scramjet" },
    { "ruiner2", "Ruiner 2000" },
    { "stromberg", "Stromberg" },
    { "thruster", "Thruster" },
    { "insurgent3", "Insurgent Pick-Up Custom" },
    { "khanjali", "TM-02 Khanjali" },
    { "nightshark", "Nightshark" },
    { "menacer", "Menacer" },
    { "apc", "APC" },
    { "chernobog", "Chernobog" },
    { "halftrack", "Half-track" },
    { "barrage", "Barrage" },
    { "technical", "Technical" },
    { "cerberus", "Apocalypse Cerberus" },
    { "monster", "Monster" },
    { "marshall", "Marshall" },
    { "dubsta3", "Dubsta 6x6" },
    { "sultanrs", "Sultan RS" },
    { "elegy2", "Elegy RH8" },
    { "deveste", "Deveste Eight" },
    { "emerus", "Emerus" },
    { "krieger", "Krieger" },
    { "tyrant", "Tyrant" },
    { "autarch", "Autarch" },
    { "reaper", "Reaper" },
    { "le7b", "RE-7B" },
    { "nero2", "Nero Custom" },
    { "entity2", "Entity XXR" },
    { "cyclone", "Cyclone" },
    { "vagner", "Vagner" },
    { "osiris", "Osiris" },
    { "zentorno", "Zentorno" },
    { "t20", "T20" },
    { "adder", "Adder" },
    { "italigto", "Itali GTO" },
    { "comet6", "Comet S2" },
    { "comet3", "Comet Retro Custom" },
    { "banshee2", "Banshee 900R" },
    { "jester3", "Jester Classic" },
    { "massacro2", "Massacro (Racecar)" },
    { "growler", "Growler" },
    { "buffalo4", "Buffalo STX" },
    { "dominator7", "Dominator ASP" },
    { "calico", "Calico GTF" },
    { "sentinel4", "Sentinel Classic Widebody" },
    { "issi7", "Issi Sport" },
    { "neon", "Neon" },
    { "raiden", "Raiden" },
    { "carbonizzare", "Carbonizzare" },
    { "sugoi", "Sugoi" },
    { "kanjo", "Blista Kanjo" },
    { "asbo", "Asbo" },
    { "everon", "Everon" },
    { "futo", "Futo" },
    { "kuruma2", "Kuruma (Armored)" },
    { "kuruma", "Kuruma" },
    { "penumbra", "Penumbra" },
    { "coquette3", "Coquette BlackFin" },
    { "coquette2", "Coquette Classic" },
    { "coquette", "Coquette" },
    { "ninef", "9F" },
    { "ninef2", "9F Cabrio" },
    { "jester2", "Jester (Racecar)" },
    { "jester", "Jester" },
    { "massacro", "Massacro" },
    { "banshee", "Banshee" },
    { "comet2", "Comet" },
    { "imorgon", "Imorgon" },
    { "hakuchou2", "Hakuchou Drag" },
    { "hakuchou", "Hakuchou" },
    { "shotaro", "Shotaro" },
    { "vortex", "Vortex" },
    { "deathbike", "Apocalypse Deathbike" },
    { "gargoyle", "Gargoyle" },
    { "bati2", "Bati 801RR" },
    { "bati", "Bati 801" },
    { "akuma", "Akuma" },
    { "hydra", "Hydra" },
    { "lazer", "P-996 LAZER" },
    { "savage", "Savage" },
    { "hunter", "FH-1 Hunter" },
    { "akula", "Akula" },
    { "buzzard", "Buzzard Attack Chopper" },
    { "pyro", "Pyro" },
    { "molotok", "V-65 Molotok" },
    { "starling", "LF-22 Starling" },
    { "nokota", "P-45 Nokota" },
    { "tula", "Tula" },
    { "cargobob", "Cargobob" },
    { "blimp2", "Xero Blimp" },
    { "blimp", "Atomic Blimp" },
}

local WEAPONS = {
    { "WEAPON_CARBINERIFLE", "Carbine Rifle" },
    { "WEAPON_ASSAULTRIFLE", "Assault Rifle" },
    { "WEAPON_SPECIALCARBINE", "Special Carbine" },
    { "WEAPON_BULLPUPRIFLE", "Bullpup Rifle" },
    { "WEAPON_HEAVYSNIPER", "Heavy Sniper" },
    { "WEAPON_MARKSMANRIFLE", "Marksman Rifle" },
    { "WEAPON_COMBATMG", "Combat MG" },
    { "WEAPON_MINIGUN", "Minigun" },
    { "WEAPON_RPG", "RPG" },
    { "WEAPON_RAILGUN", "Railgun" },
    { "WEAPON_GRENADE_LAUNCHER", "Grenade Launcher" },
    { "WEAPON_STICKYBOMB", "Sticky Bomb" },
    { "WEAPON_GRENADE", "Grenade" },
    { "WEAPON_MOLOTOV", "Molotov" },
    { "WEAPON_SMOKEGRENADE", "Smoke Grenade" },
    { "WEAPON_BZGAS", "BZ Gas" },
    { "WEAPON_PISTOL_MK2", "Pistol Mk II" },
    { "WEAPON_REVOLVER", "Heavy Revolver" },
}

local PLATES = { "GIFTED", "GIFT", "STOCK", "BNNY", "ENJOY", "FREE" }

local carEntries, wpnEntries = {}, {}
for i, row in ipairs(CARS) do carEntries[i] = { i, row[2] } end
for i, row in ipairs(WEAPONS) do wpnEntries[i] = { i, row[2] } end

-- Register pickers before drawing anything.
local modelHandle = commandmgr.add_list_command(
    "sg_model", "Gift Model", "Model name written to givevehmodel before the handover.", carEntries, 1)
local weaponHandle = commandmgr.add_list_command(
    "sg_weapon", "Pickup Weapon", "Weapon name written to giftweaponname before the pickup.", wpnEntries, 1)

local plateIdx = 1

local function currentModel()
    local i = modelHandle:get_value() or 1
    local row = CARS[i]
    return row and row[1] or "adder"
end

local function currentWeapon()
    local i = weaponHandle:get_value() or 1
    local row = WEAPONS[i]
    return row and row[1] or "WEAPON_CARBINERIFLE"
end

local function currentPlate()
    return PLATES[plateIdx]
end

local function selected()
    local p = players.get_selected()
    if not p or not p:is_valid() then return nil end
    return p
end

-- One stock handover, synchronous on the script coroutine.
local function giftCar(p)
    set("givevehstock", true)
    set("givevehmodel", currentModel())
    set("givevehplate", currentPlate())
    players.set_selected(p)
    fire("giftowned")
    script.yield(250)
end

-- First run: Stock Target on, plate seeded.
set("givevehstock", true)
set("givevehplate", currentPlate())

menu.set_menu_name(MENU_NAME)
local root = menu.get_submenu()
local cat = root:add_category(MENU_NAME)

-- Target strip.
local tgt = cat:add_group("Target", 1)
tgt:imgui(function()
    local p = selected()
    if p then
        ImGui.Text("Selected: " .. p:get_name() .. "  [#" .. tostring(p:get_id()) .. "]")
    else
        ImGui.Text("Selected: none — pick a player in the Player list first.")
    end
end)

-- Car gift.
local car = cat:add_group("Car Gift — Stock", 2)
car:add_list_command("sg_model")
car:add_bool_command("givevehstock")
car:add_bool_command("givevehmaxed")
car:add_bool_command("givevehseat")

car:add_button("sg_gift_selected", "Gift Car to Selected",
    "Spawns the selected model beside the selected player, tags it for their account, migrates ownership and seats them. They store it from their own garage door.",
    function()
        local p = selected()
        if not p then notify.error(MENU_NAME, "No selected player.") return end
        if p:is_local() then notify.error(MENU_NAME, "Select another player first.") return end
        giftCar(p)
        notify.info(MENU_NAME, currentModel() .. " handed to " .. p:get_name() .. ". They store it at a garage door.")
    end)

car:add_button("sg_gift_all", "Gift Car to Everyone",
    "Runs the stock handover on every other player in the session, one at a time.",
    function()
        local n = 0
        for _, p in ipairs(players.get_all()) do
            if p:is_valid() and not p:is_local() then
                giftCar(p)
                n = n + 1
                script.yield(1200)
            end
        end
        notify.info(MENU_NAME, "Car queued for " .. tostring(n) .. " player(s).")
    end)

car:add_button("sg_plate", "Cycle Gift Plate",
    "Steps givevehplate through the preset plates.",
    function()
        plateIdx = (plateIdx % #PLATES) + 1
        set("givevehplate", currentPlate())
        notify.info(MENU_NAME, "Plate: " .. currentPlate())
    end)

car:add_button("sg_meet", "Stage Selected Model at Meet",
    "Spawns the selected model beside you and tags it as your PV so the LS Car Meet offers it for sale to other players.",
    function()
        set("givevehmodel", currentModel())
        fire("meetstage")
    end)

car:add_command("giftcheck")
car:add_command("claimgifted")

-- Cash: job share is the route that reaches a stock client.
local cash = cat:add_group("Cash — Job Share", 2)
cash:add_int_command("giftcashamount")
cash:add_list_command("giftroute")

cash:add_button("sg_cash_selected", "Give Cash to Selected",
    "Runs the job-share path against the selected player. Gift Route is forced to Job share, which is the route a stock client can accept.",
    function()
        local p = selected()
        if not p then notify.error(MENU_NAME, "No selected player.") return end
        if p:is_local() then notify.error(MENU_NAME, "Select another player first.") return end
        set("giftroute", 0)
        players.set_selected(p)
        fire("givecash")
        script.yield(250)
        notify.info(MENU_NAME, "Cash share sent to " .. p:get_name() .. ".")
    end)

cash:add_button("sg_cash_all", "Give Cash to Everyone",
    "Runs the job-share path on every other player in the session.",
    function()
        local n = 0
        for _, p in ipairs(players.get_all()) do
            if p:is_valid() and not p:is_local() then
                set("giftroute", 0)
                players.set_selected(p)
                fire("givecash")
                n = n + 1
                script.yield(600)
            end
        end
        notify.info(MENU_NAME, "Cash share queued for " .. tostring(n) .. " player(s).")
    end)

-- Weapon pickup.
local wpn = cat:add_group("Weapon Pickup", 2)
wpn:add_list_command("sg_weapon")
wpn:add_int_command("giftweaponammo")

wpn:add_button("sg_wpn_selected", "Drop Weapon on Selected",
    "Writes the selected weapon to giftweaponname and runs giveweapon. A stock recipient collects the pickup dropped beside them.",
    function()
        local p = selected()
        if not p then notify.error(MENU_NAME, "No selected player.") return end
        if p:is_local() then notify.error(MENU_NAME, "Select another player first.") return end
        set("giftweaponname", currentWeapon())
        players.set_selected(p)
        fire("giveweapon")
        script.yield(250)
        notify.info(MENU_NAME, "Pickup dropped on " .. p:get_name() .. ".")
    end)

-- RP: only a menu client applies the remote event.
local rp = cat:add_group("RP — Menu Client Only", 1)
rp:imgui(function()
    ImGui.Text("A stock client ignores the RP event. It lands on menu clients with Accept Remote Gifts on.")
end)
rp:add_int_command("giftrpamount")
rp:add_button("sg_rp_selected", "Give RP to Selected",
    "Sends the RP gift event to the selected player. Only a menu client with Accept Remote Gifts on applies it.",
    function()
        local p = selected()
        if not p then notify.error(MENU_NAME, "No selected player.") return end
        if p:is_local() then notify.error(MENU_NAME, "Select another player first.") return end
        players.set_selected(p)
        fire("giverp")
        script.yield(250)
        notify.info(MENU_NAME, "RP gift sent to " .. p:get_name() .. ".")
    end)

-- Sale receipts: the buyer's client fires TU event 310328211 at the seller
-- when the LS Car Meet clone purchase commits (func_8243, 1.73).
local sales = {}
local receipts = cat:add_group("Meet Sale Receipts", 1)
receipts:imgui(function()
    if #sales == 0 then
        ImGui.Text("No sales yet. Stage a car at the meet and have them buy it.")
    else
        for i = #sales, math.max(1, #sales - 4), -1 do
            local s = sales[i]
            ImGui.Text(s.at .. "  " .. s.name)
        end
    end
end)

event.register_handler(menu_event.ScriptedGameEventReceived, function(player, args)
    if not args or args[1] ~= 310328211 then return end
    local name = (player and player:is_valid() and player:get_name()) or ("player " .. tostring(args[2]))
    sales[#sales + 1] = { name = name, at = os.date("%H:%M:%S") or "?", id = args[2] }
    notify.success(MENU_NAME, "Meet sale: " .. name .. " bought the staged car.")
end)

log.info("stock_gift loaded: " .. tostring(#CARS) .. " models, " .. tostring(#WEAPONS) .. " weapons")
