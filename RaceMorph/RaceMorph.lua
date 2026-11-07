-- WoW 3.3.5a. Local mailbox (protocol 4); reconnects across world transitions.
-- Only this character's acknowledged race choice is saved.
local races = {
    {1, "Человек", 49, 50}, {2, "Орк", 51, 52},
    {3, "Дворф", 53, 54}, {4, "Ночной эльф", 55, 56},
    {5, "Нежить", 57, 58}, {6, "Таурен", 59, 60},
    {7, "Гном", 1563, 1564}, {8, "Тролль", 1478, 1479},
    {10, "Эльф крови", 15476, 15475}, {11, "Дреней", 16125, 16126},
}
local selected, pending, pendingAt, heartbeatAt, lastHeartbeat
local desiredChoice, queuedChoice, pendingChoice
local inWorld, initialized = false, false
local enteredAt = GetTime()
local sequence = math.floor(GetTime() * 1000) % 900000000
local buttons = {}
DMORPH8_CMD = ""
-- Readiness describes this addon session. Map loading does not unload it.
DMORPH8_READY = "1"

local panel = CreateFrame("Frame", "RaceMorphFrame", UIParent)
panel:SetSize(380, 465)
panel:SetPoint("CENTER")
panel:SetFrameStrata("DIALOG")
panel:SetMovable(true)
panel:EnableMouse(true)
panel:RegisterForDrag("LeftButton")
panel:SetScript("OnDragStart", panel.StartMoving)
panel:SetScript("OnDragStop", panel.StopMovingOrSizing)
panel:SetClampedToScreen(true)
panel:SetBackdrop({bgFile="Interface\\DialogFrame\\UI-DialogBox-Background",
    edgeFile="Interface\\DialogFrame\\UI-DialogBox-Border", tile=true,
    tileSize=32, edgeSize=32, insets={left=10,right=10,top=10,bottom=10}})
table.insert(UISpecialFrames, "RaceMorphFrame")

local title = panel:CreateFontString(nil, "OVERLAY", "GameFontNormalLarge")
title:SetPoint("TOPLEFT", 20, -20)
title:SetText("RaceMorph")
local close = CreateFrame("Button", nil, panel, "UIPanelCloseButton")
close:SetPoint("TOPRIGHT", -5, -5)
local status = panel:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
status:SetPoint("TOPLEFT", 20, -49)
status:SetWidth(340)
status:SetJustifyH("LEFT")
status:SetText("Ожидание связи с морфером…")
local current = panel:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
current:SetPoint("TOPLEFT", 20, -69)
current:SetWidth(340)
current:SetJustifyH("LEFT")
current:SetText("Выбери расу и пол.")

local function connected()
    local age = heartbeatAt and GetTime() - heartbeatAt
    return DMORPH8_VERSION == 4 and age and age >= 0 and age < 3
end

local function refreshButtons()
    for i, button in ipairs(buttons) do
        if i == selected then button:LockHighlight() else button:UnlockHighlight() end
    end
end

local function validChoice(race, gender)
    if gender ~= 0 and gender ~= 1 then return false end
    if race == 0 then return true end
    for _, entry in ipairs(races) do if entry[1] == race then return true end end
    return false
end

local function initializeChoice()
    if initialized then return end
    initialized = true
    if type(RaceMorphDB) ~= "table" then RaceMorphDB = {} end
    if RaceMorphDB.enabled and validChoice(RaceMorphDB.race, RaceMorphDB.gender) then
        desiredChoice = {race=RaceMorphDB.race, gender=RaceMorphDB.gender}
    end
end

local function saveChoice(choice)
    initializeChoice()
    RaceMorphDB.enabled = choice.race ~= 0
    RaceMorphDB.race, RaceMorphDB.gender = choice.race, choice.gender
end

local function flushChoice()
    if not queuedChoice or not connected() or not inWorld or DMORPH8_WORLD == 0 then return end
    if not UnitExists("player") then return end
    sequence = sequence % 999999998 + 1
    pending, pendingAt = sequence, GetTime()
    pendingChoice, queuedChoice = queuedChoice, nil
    DMORPH8_CMD = sequence .. ":" .. pendingChoice.race .. ":" .. pendingChoice.gender
    current:SetText("Команда отправлена…")
end

local function send(race, gender, index)
    initializeChoice()
    desiredChoice = {race=race, gender=gender}
    queuedChoice = desiredChoice
    pending, pendingChoice = nil, nil
    DMORPH8_CMD = ""
    selected = index
    refreshButtons()
    current:SetText(connected() and "Выбор в очереди до загрузки персонажа." or
        "Выбор в очереди — восстановление связи…")
    flushChoice()
end

local function choose(index)
    index = (index - 1) % 20 + 1
    local row = math.floor((index - 1) / 2) + 1
    local gender = (index - 1) % 2
    send(races[row][1], gender, index)
end

local function makeButton(label, x, y, width, click)
    local button = CreateFrame("Button", nil, panel, "UIPanelButtonTemplate")
    button:SetSize(width, 24)
    button:SetPoint("TOPLEFT", x, y)
    button:SetText(label)
    button:SetScript("OnClick", click)
    return button
end

for row, race in ipairs(races) do
    local label = panel:CreateFontString(nil, "OVERLAY", "GameFontNormal")
    label:SetPoint("TOPLEFT", 22, -104 - (row - 1) * 26)
    label:SetText(race[2])
    for gender = 0, 1 do
        local index = (row - 1) * 2 + gender + 1
        local raceName, display = race[2], race[gender + 3]
        local button = makeButton(gender == 0 and "Муж." or "Жен.",
            190 + gender * 78, -98 - (row - 1) * 26, 72,
            function() choose(index) end)
        button:SetScript("OnEnter", function(self)
            GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
            GameTooltip:SetText(raceName .. (gender == 0 and " — мужчина" or " — женщина"))
            GameTooltip:AddLine("Display ID: " .. display, 1, 1, 1)
            GameTooltip:Show()
        end)
        button:SetScript("OnLeave", function() GameTooltip:Hide() end)
        buttons[index] = button
    end
end

makeButton("< Назад", 22, -366, 104, function() choose((selected or 2) - 1) end)
makeButton("Далее >", 138, -366, 104, function() choose((selected or 0) + 1) end)
makeButton("Сброс", 254, -366, 104, function() send(0, 0, nil) end)
local note = panel:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
note:SetPoint("TOPLEFT", 22, -403)
note:SetWidth(336)
note:SetJustifyH("LEFT")
note:SetText("Кошка/медведь: выбор после выхода.\nВ Shadow Form кнопки работают сразу. /rm")

local events = CreateFrame("Frame")
events:RegisterEvent("PLAYER_ENTERING_WORLD")
events:RegisterEvent("PLAYER_LEAVING_WORLD")
events:RegisterEvent("PLAYER_LOGOUT")
events:RegisterEvent("ZONE_CHANGED_NEW_AREA")
events:SetScript("OnEvent", function(self, event)
    if event == "PLAYER_LOGOUT" then
        DMORPH8_READY = nil
        return
    end
    if event == "ZONE_CHANGED_NEW_AREA" and inWorld then return end
    if event == "PLAYER_ENTERING_WORLD" or event == "ZONE_CHANGED_NEW_AREA" then
        initializeChoice()
        inWorld, enteredAt = true, GetTime()
        DMORPH8_READY = "1"
        DMORPH8_CMD = ""
        queuedChoice = desiredChoice
        pending = nil
        pendingChoice = nil
        -- Ignore the previous map's last heartbeat until a fresh one arrives.
        lastHeartbeat, heartbeatAt = DMORPH8_HEARTBEAT, nil
    else
        inWorld = false
        DMORPH8_CMD = ""
        queuedChoice = desiredChoice
        pending, pendingChoice = nil, nil
        heartbeatAt = nil
    end
end)

local elapsed = 0
events:SetScript("OnUpdate", function(self, dt)
    elapsed = elapsed + dt
    if elapsed < 0.2 then return end
    elapsed = 0
    if DMORPH8_HEARTBEAT and DMORPH8_HEARTBEAT ~= lastHeartbeat then
        lastHeartbeat, heartbeatAt = DMORPH8_HEARTBEAT, GetTime()
    end
    if not inWorld then
        status:SetText("Загрузка мира — выбор расы сохранён.")
        return
    end
    if not connected() then
        if GetTime() - enteredAt < 10 then
            status:SetText("Восстановление связи с морфером…")
        else
            status:SetText("|cffffcc66Морфер не отвечает. /rm reconnect|r")
        end
        return
    end
    if DMORPH8_WORLD == 0 then
        if GetTime() - enteredAt < 10 then
            status:SetText("Связь есть — загружается персонаж…")
        else
            status:SetText("|cffffcc66Активный персонаж не найден. /rm reconnect|r")
        end
        current:SetText("Выбор не потерян — команда остаётся в очереди.")
        return
    end
    status:SetText("|cff66ff99Морфер подключён|r  •  Display: " .. (DMORPH8_DISPLAY or "?"))
    flushChoice()
    if pending then
        if DMORPH8_ACK ~= pending then
            if GetTime() - pendingAt > 3 then current:SetText("Нет подтверждения. Нажми кнопку повторно.") end
            return
        end
        if pendingChoice then saveChoice(pendingChoice) end
        pending = nil
        pendingChoice = nil
    end
    if DMORPH8_ENABLED ~= 1 then
        current:SetText("Подмена выключена. Исходный облик.")
        selected = nil
        desiredChoice = {race=0, gender=0}
        saveChoice(desiredChoice)
        refreshButtons()
    elseif DMORPH8_DISPLAY ~= DMORPH8_SELECTED then
        current:SetText("Выбор сохранён — форма или временный эффект.")
    else
        local name = ""
        for row, race in ipairs(races) do
            for gender = 0, 1 do
                if race[gender + 3] == DMORPH8_SELECTED then
                    selected = (row - 1) * 2 + gender + 1
                    name = race[2] .. (gender == 0 and ", мужчина" or ", женщина")
                    desiredChoice = {race=race[1], gender=gender}
                end
            end
        end
        refreshButtons()
        if desiredChoice then saveChoice(desiredChoice) end
        current:SetText("Применено: " .. name)
    end
end)

local togglePanel
SLASH_RACEMORPH1 = "/rm"
SLASH_RACEMORPH2 = "/racemorph"
SlashCmdList.RACEMORPH = function(message)
    message = string.lower(message or "")
    if message == "next" then choose((selected or 0) + 1)
    elseif message == "prev" then choose((selected or 2) - 1)
    elseif message == "reset" then send(0, 0, nil)
    elseif message == "reconnect" then
        DMORPH8_READY = "1"
        DMORPH8_CMD = ""
        pending, pendingChoice = nil, nil
        queuedChoice = desiredChoice
        inWorld, enteredAt = UnitExists("player") and true or false, GetTime()
        heartbeatAt, lastHeartbeat = nil, DMORPH8_HEARTBEAT
        status:SetText("Восстановление связи с морфером…")
    else togglePanel() end
end
panel:Hide()

-- One shared selector: embedded in settings or standalone via /rm.
local options = CreateFrame("Frame", "RaceMorphOptions", UIParent)
options.name = "RaceMorph"
local embedded = false
local function fitOptions()
    if not embedded then return end
    local width, height = options:GetWidth(), options:GetHeight()
    if width > 12 and height > 12 then
        panel:SetScale(math.min(1, (width - 12) / 380, (height - 12) / 465))
    end
end
local function detachPanel()
    embedded = false
    panel:Hide()
    panel:SetParent(UIParent)
    panel:SetScale(1)
    panel:ClearAllPoints()
    panel:SetPoint("CENTER")
    panel:SetFrameStrata("DIALOG")
    panel:SetMovable(true)
    panel:RegisterForDrag("LeftButton")
    close:Show()
end
options:SetScript("OnShow", function()
    embedded = true
    panel:SetParent(options)
    panel:ClearAllPoints()
    panel:SetPoint("TOPLEFT", options, "TOPLEFT", 6, -6)
    panel:SetFrameStrata(options:GetFrameStrata())
    panel:SetMovable(false)
    panel:RegisterForDrag()
    close:Hide()
    fitOptions()
    panel:Show()
end)
options:SetScript("OnSizeChanged", fitOptions)
options:SetScript("OnHide", function()
    if embedded then detachPanel() end
end)
togglePanel = function()
    if embedded then
        -- Close registered Blizzard windows through their panel manager.
        if InterfaceOptionsFrame then HideUIPanel(InterfaceOptionsFrame) end
        if GameMenuFrame then HideUIPanel(GameMenuFrame) end
        if embedded then detachPanel() end
        panel:Show()
    elseif panel:IsShown() then
        panel:Hide()
    else
        panel:Show()
    end
end
options:Hide()
InterfaceOptions_AddCategory(options)
