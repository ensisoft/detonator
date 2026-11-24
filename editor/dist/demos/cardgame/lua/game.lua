-- Chemin de Fer (Baccarat) for Detonator 2D.
--
-- You play the Banker against the Punto (Player) hand. Totals are the sum of
-- the card values modulo 10 (A=1, 2-9 = face value, 10/J/Q/K = 0).
-- Closest to 9 wins. A natural (8 or 9 on the first two cards) ends the hand.
-- Punto draws on 0-4 and stands on 6-7; on 5 the Punto draws on a coin flip.
-- The Banker (you) sees Punto's hand and always chooses whether to draw or stand.
-- Banker wins pay 1:1 minus 5% commission, Punto wins cost you your bet.
--
-- Keys: Up/Down change the bet, Enter/Space deals / continues,
--       D draws a third card, S stands.

-- the camera helper that comes with the engine: Camera.Shake and Camera.Update
require('app://scripts/utility/camera.lua')

-- Camera shake after a hand. A shake is { strength (the most it moves the view
-- in x and y, in game units), duration in seconds, number of back and forth
-- cycles }. Set one to nil for no shake. Keep the strength below about 9, the
-- background of the table is only a few units bigger than the view.
local SHAKE_LOSE = { strength = glm.vec2:new(7.0, 5.0), duration = 0.55, cycles = 9 }
local SHAKE_WIN = nil       -- for example { strength = glm.vec2:new(0.0, 5.0), duration = 0.4, cycles = 3 }

local function ShakeCamera(shake)
    if shake ~= nil then
        Camera.Shake(shake.strength, shake.duration, shake.cycles)
    end
end

local CARD_W = 112
local CARD_H = 152
local CARD_GAP = 24
local PUNTO_Y = -145
local BANKER_Y = 134
local Phase = {
    Bet = 1, -- choosing the bet
    Dealing = 2, -- animating the initial deal
    PuntoDraw = 3, -- punto resolving its third card
    BankerTurn = 4, -- waiting for the player's draw/stand choice
    Reveal = 5, -- pause before the result
    Result = 6, -- showing the result, waiting for next hand
    Title = 7, -- title screen, waiting for the player to press space
    TitleOut = 8, -- title lettering is animating away
    Help = 9 -- the rules / instructions panel is open
}

local TITLE_OUT_TIME = 1.4 -- seconds for the title to dissolve
local STATUS_Y = -17 -- where the status line sits during the game (the middle between the two rows of cards)
local TITLE_PROMPT_Y = -52 -- the title screen prompt sits under the title, which is up high
local CARD_SOUND = 'card-place-4' -- played when a card is dealt
local CARD_SOUND_DELAY = 240 -- ms, so it lands with the card on the table
local WIN_SOUND = 'banker-win' -- a jazzy fanfare and a shower of coins when the banker wins
local LOSE_SOUND = 'banker-lose' -- a jazzy sad trombone when the banker loses
local MUSIC_GAIN = 0.6 -- background music volume
local RAIN_TIME = 2.6 -- seconds of money raining after a win
local RAIN_INTERVAL = 0.09 -- seconds between bursts
-- On the title screen a bill or a coin drifts down now and then, a light drizzle
-- compared to the shower after a win. The pause between them is random.
local DRIZZLE_MIN = 0.45  -- seconds
local DRIZZLE_MAX = 1.10
local CREDIT_X = 250
local CREDIT_Y = 246

-- the smallest bet, and the bet that a game starts with. A player with less money
-- than the smallest bet has run out of money, which ends the game.
local MIN_BET = 10
local START_BET = 20

local State = {
    phase = Phase.Bet,
    bet = 20,
    game_over = nil, -- 'banker' or 'punto' when that one has run out of money
    shown_cards = 0, -- how many cards are face up, to know when to refresh the totals
    shoe = {},
    punto = {}, -- list of { card = <entity>, tile = <int>, value = <int> }
    banker = {},
    timer = 0.0,
    labels = {},
    layer = 10,
    shoe_entity = nil,
    fan = {},
    credit = nil,
    banker_char = nil, -- the banker and the punto entities. Their behavior is
    punto_char = nil, -- in the entity script lua/character.lua
    backdrops = {}, -- the soft dark panels behind the characters
    money = nil,
    rain_left = 0.0,
    rain_acc = 0.0,
    drizzle_acc = 0.0,
    drizzle_next = 0.2,
    hint = nil,
    help = nil,
    help_return = Phase.Title,
    title_fade = 0.0,
    title_t = 0.0
}

-- suits are laid out in the tile sheet in rows: spades, clubs, diamonds, hearts.
-- each row has 14 tiles: ace..king (13) + joker (only on first row).
local TILES_PER_ROW = 14

local function CardValue(rank)
    if rank >= 10 then
        return 0
    end
    return rank
end

local function BuildShoe()
    local shoe = {}
    for deck = 1, 6 do
        for suit = 0, 3 do
            for rank = 1, 13 do
                table.insert(shoe, {
                    tile = suit * TILES_PER_ROW + (rank - 1),
                    value = CardValue(rank)
                })
            end
        end
    end
    -- Fisher-Yates
    for i = #shoe, 2, -1 do
        local j = math.random(1, i)
        shoe[i], shoe[j] = shoe[j], shoe[i]
    end
    return shoe
end

local function DrawFromShoe()
    if #State.shoe < 20 then
        State.shoe = BuildShoe()
    end
    return table.remove(State.shoe)
end

local function HandTotal(hand)
    local total = 0
    for _, c in ipairs(hand) do
        total = total + c.value
    end
    return total % 10
end

local function CardX(index, count)
    local width = count * CARD_W + (count - 1) * CARD_GAP
    return -width / 2 + CARD_W / 2 + (index - 1) * (CARD_W + CARD_GAP)
end

-- Tell the cards of a hand where they belong. The cards move there on their own,
-- see card.lua. The hand is centered so this has to be done again whenever
-- a card is added to it.
local function LayoutHand(hand)
    for i, c in ipairs(hand) do
        c.card.target_x = CardX(i, #hand)
        c.card.target_y = c.home_y
    end
end

-- Where the dealt cards start from: the 'Deal Point' node of the shoe entity
-- mapped from the entity to the world, so it follows wherever the shoe is
-- placed in the scene.
function ShoeDealPosition()
    local shoe = State.shoe_entity
    return Scene:MapPointFromEntityNode(shoe, shoe:FindNode('Deal Point'), 0.0, 0.0)
end

-- Find an entity that was placed in the scene by its instance name.
function FindInScene(name)
    local entity = Scene:FindEntityByInstanceName(name)
    if entity == nil then
        Game:DebugPrint("The scene is missing the entity '" .. name .. "'.")
    end
    return entity
end

local function SetLabel(name, text)
    local label = State.labels[name]
    if label == nil then
        return
    end
    label:FindNode('Text'):GetTextItem():SetText(text)
    -- the fancy labels have a shadow that shows the same text
    local shadow = label:FindNode('Shadow')
    if shadow ~= nil then
        shadow:GetTextItem():SetText(text)
    end
end

local function CountShownCards()
    local count = 0
    for _, hand in ipairs({State.punto, State.banker}) do
        for _, c in ipairs(hand) do
            if c.card.shown then
                count = count + 1
            end
        end
    end
    return count
end

-- only count the cards that have been turned face up
local function ShownTotal(hand)
    local total, count = 0, 0
    for _, c in ipairs(hand) do
        if c.card.shown then
            total = total + c.value
            count = count + 1
        end
    end
    if count == 0 then
        return '-'
    end
    return total % 10
end

-- The two characters, the banker (you) and the punto, are entities that share
-- the entity script lua/character.lua. It makes them rock from side to side and
-- react to the result of a hand. All the game script does is tell them how the
-- hand went: 'neutral', 'win' or 'lose'.
local function SetMoods(banker_mood, punto_mood)
    if State.banker_char ~= nil then
        CallMethod(State.banker_char, 'SetMood', banker_mood)
    end
    if State.punto_char ~= nil then
        CallMethod(State.punto_char, 'SetMood', punto_mood)
    end
end

-- The bet can't be more than either of the two has.
local function MaxBet()
    return math.min(State.banker_char.bankroll, State.punto_char.bankroll)
end

-- The money of the banker is shown as a stack of banknotes in the bottom right
-- corner, the 'Cash Stack' entity in the scene. The stack has its own script,
-- see cash_stack.lua. It grows and shrinks with the bankroll and takes care of
-- never having less than one or more than it has notes. The bet is a few notes in
-- the middle of the table, the 'Bet Pile' entity, see bet_pile.lua.
local function UpdateCash()
    if State.cash ~= nil then
        CallMethod(State.cash, 'SetAmount', State.banker_char.bankroll)
    end
    if State.bet_pile ~= nil then
        CallMethod(State.bet_pile, 'SetBet', State.bet)
    end
end

local function UpdateHud()
    UpdateCash()
    local punto_total = ShownTotal(State.punto)
    local banker_total = ShownTotal(State.banker)
    SetLabel('punto', 'PUNTO  ' .. tostring(punto_total))
    SetLabel('banker', 'BANKER (YOU)  ' .. tostring(banker_total))
    SetLabel('bank', 'Bankroll: ' .. State.banker_char.bankroll)
    SetLabel('bet', 'Bet: ' .. State.bet)
    SetLabel('punto_bank', 'Bankroll: ' .. State.punto_char.bankroll)
end

local function Say(text)
    SetLabel('status', text)
end

local function AddCard(hand, y_target)
    local c = DrawFromShoe()
    State.layer = State.layer + 1
    -- The card is dealt from the shoe and is told where to go with its script
    -- variables, the rest of the animation is in the entity script card.lua.
    -- (multiplying by 1.0 makes sure the values are floats, not integers)
    local x, y = ShoeDealPosition()
    local entity = Scene:SpawnEntity('Card', {
        pos = glm.vec2:new(x, y),
        layer = State.layer,
        vars = {
            dealt = true,
            tile = c.tile * 1.0,
            target_x = CardX(#hand + 1, #hand + 1),
            target_y = y_target * 1.0
        }
    })
    c.card = entity
    c.hand = hand
    c.home_y = y_target
    table.insert(hand, c)
    LayoutHand(hand)
    -- the sound of the card landing on the felt
    -- fire and forget: cards are dealt faster than the sound lasts so every
    -- card needs its own instance of the effect.
    Audio:PlayOneShot(CARD_SOUND, CARD_SOUND_DELAY)
    return c
end

local function ClearTable()
    for _, c in ipairs(State.punto) do
        Scene:KillEntity(c.card)
    end
    for _, c in ipairs(State.banker) do
        Scene:KillEntity(c.card)
    end
    State.punto = {}
    State.banker = {}
    State.layer = 10
end

-- The banner is the panel under the status text after a hand. It is green when
-- the banker wins and red when the banker loses. SetBanner(nil) hides it.
local function SetBanner(which)
    local banner = State.banner
    if banner == nil then
        return
    end
    for _, name in ipairs({
        'Win',
        'Lose'
    }) do
        banner:FindNode(name):GetDrawable():SetVisible(name == which)
    end
end

-- Make it rain money. The particle system is in command mode, so the emission
-- is driven from Update. Bills that were already emitted keep falling after
-- the emission has stopped.
local function StartMoneyRain(duration)
    State.rain_left = duration
    State.rain_acc = 0.0
end

-- The bet changes hands: banknotes fly from the bet pile to the winner, one
-- after another. The notes are 'Bank Note' entities with the entity script
-- note_flight.lua that removes them when they get there. There are two for
-- every note in the pile.
local NOTE_FLIGHT_LAYER = 48
local NOTE_FLIGHT_STAGGER = 0.09 -- seconds between the notes taking off
local function StartCashFlow(to_x, to_y)
    local pile = State.bet_pile:GetNode(0):GetTranslation()
    -- the notes of the pile lie to the left of its position
    local from_x = pile.x - 26.0
    local from_y = pile.y + 4.0
    local count = math.min(5, math.ceil(State.bet / State.bet_pile.value_per_bet_note)) * 2
    for i = 1, count do
        Scene:SpawnEntity('Bank Note', {
            pos = glm.vec2:new(from_x, from_y),
            layer = NOTE_FLIGHT_LAYER,
            vars = {
                start_x = from_x,
                start_y = from_y,
                target_x = to_x,
                target_y = to_y,
                delay = (i - 1) * NOTE_FLIGHT_STAGGER,
                duration = 0.7 + math.random() * 0.2,
                flying = true
            }
        })
    end
end

local function Finish()
    local p = HandTotal(State.punto)
    local b = HandTotal(State.banker)
    local msg
    local note = ''
    if b > p then
        -- the punto pays the whole bet, the banker keeps it minus the 5% commission
        -- that goes to the house
        local win = State.bet - math.floor(State.bet * 0.05)
        CallMethod(State.banker_char, 'AddBankroll', win)
        CallMethod(State.punto_char, 'AddBankroll', -State.bet)
        msg = string.format('Banker %d beats Punto %d: you win %d', b, p, win)
        note = '5% commission paid   -   '
        SetBanner('Win')
        SetMoods('win', 'lose')
        ShakeCamera(SHAKE_WIN)
        StartMoneyRain(RAIN_TIME)
        Audio:PlayOneShot(WIN_SOUND)
        -- the banker's winnings go to the banker
        local winner = State.banker_char:GetNode(0):GetTranslation()
        StartCashFlow(winner.x, winner.y - 10.0)
    elseif p > b then
        CallMethod(State.banker_char, 'AddBankroll', -State.bet)
        CallMethod(State.punto_char, 'AddBankroll', State.bet)
        msg = string.format('Punto %d beats Banker %d: you lose %d', p, b,
                            State.bet)
        SetBanner('Lose')
        SetMoods('lose', 'win')
        ShakeCamera(SHAKE_LOSE)
        Audio:PlayOneShot(LOSE_SOUND)
        -- the bet goes to the punto
        local winner = State.punto_char:GetNode(0):GetTranslation()
        StartCashFlow(winner.x, winner.y + 30.0)
    else
        msg = string.format('Tie at %d: push, bet returned', b)
        SetBanner(nil) -- a tie has no banner, just the text on the felt
    end
    -- the game is over when one of them can't make the smallest bet any more
    local hint = 'SPACE for next hand'
    if State.banker_char.bankroll < MIN_BET then
        State.game_over = 'banker'
        note = 'Game over, you are broke   -   '
        hint = 'SPACE for main screen'
    elseif State.punto_char.bankroll < MIN_BET then
        State.game_over = 'punto'
        note = 'Punto is broke, you win!   -   '
        hint = 'SPACE for main screen'
    end
    if State.game_over == nil then
        State.bet = math.max(MIN_BET, math.min(State.bet, MaxBet()))
    end
    State.phase = Phase.Result
    UpdateHud()
    Say(msg)
    SetLabel('hint', note .. hint)
end

local function PuntoThirdCard()
    local p = HandTotal(State.punto)
    if p <= 4 then
        return true
    elseif p == 5 then
        return math.random() < 0.5
    end
    return false
end

-- The banker always decides: after seeing Punto's hand the player chooses
-- whether to draw a third card or stand.
local function StartBankerTurn()
    State.phase = Phase.BankerTurn
    UpdateHud()
    Say('Banker ' .. HandTotal(State.banker) .. ' vs Punto ' ..
            HandTotal(State.punto) .. '   -   D to draw, S to stand')
end

-- The felt shader draws the title lettering. kTitleFade 0 shows it and
-- 1 dissolves it. (the tiny offsets keep the value a float, never an int)
local function SetTitleFade(f)
    if State.table == nil then
        return
    end
    State.table:FindNode('Felt'):GetDrawable():SetUniform('kTitleFade',
                                                          f * 0.9998 + 0.0001)
end

-- Everything that belongs to the game table but not to the title screen.
local function SetGameUiVisible(visible)
    local table_top = State.table
    if table_top == nil then
        return
    end
    State.shoe_entity:SetVisible(visible)
    State.cash:SetVisible(visible)
    State.bet_pile:SetVisible(visible)
    for _, entity in ipairs(State.backdrops) do
        entity:SetVisible(visible)
    end
    if State.banker_char ~= nil then
        State.banker_char:SetVisible(visible)
    end
    if State.punto_char ~= nil then
        State.punto_char:SetVisible(visible)
    end
end

-- A fan of cards (a royal flush in alternating colors) tucked into the
-- bottom left corner of the title screen.
local function BuildTitleFan()
    State.fan = {}
    -- tile = suit * 14 + (rank - 1), suits: 0 spades, 1 clubs, 2 diamonds, 3 hearts
    local tiles = {
        3 * 14 + 9,
        0 * 14 + 10,
        3 * 14 + 11,
        0 * 14 + 12,
        3 * 14 + 0
    } -- 10 J Q K A
    local pivot_x, pivot_y, radius = -258.0, 250.0, 138.0
    for i, tile in ipairs(tiles) do
        local angle = 0.20 + (i - 3) * 0.21
        local entity = Scene:SpawnEntity('Card', {
            pos = glm.vec2:new(0.0, 0.0),
            layer = 3 + i
        })
        entity:FindNode('Face'):GetDrawable():SetUniform('kTileIndex',
                                                         tile + 0.25)
        entity:FindNode('Back'):GetDrawable():SetVisible(false)
        table.insert(State.fan, {
            entity = entity,
            x = pivot_x + radius * math.sin(angle),
            y = pivot_y - radius * math.cos(angle),
            angle = angle
        })
    end
end

-- Place the fan. elapsed is the time in seconds since the title started
-- leaving (0 on the title screen). Each card retracts along its own fan axis
-- back into the corner, one after another, starting with the top card.
local FAN_STAGGER = 0.11
local FAN_CARD_TIME = 0.55
local function PlaceTitleFan(elapsed)
    local count = #State.fan
    for i, c in ipairs(State.fan) do
        local delay = (count - i) * FAN_STAGGER
        local p =
            math.max(0.0, math.min(1.0, (elapsed - delay) / FAN_CARD_TIME))
        local slide = p * p * 340.0
        local node = c.entity:GetNode(0)
        node:SetRotation(c.angle - p * 0.25)
        node:SetTranslation(c.x - math.sin(c.angle) * slide,
                            c.y + math.cos(c.angle) * slide)
    end
end

-- The small 'made with' credit in the corner of the title screen. It slides
-- down out of view while the title leaves.
local function PlaceCredit(elapsed)
    if State.credit == nil then
        return
    end
    local p = math.max(0.0, math.min(1.0, (elapsed - 0.35) / 0.7))
    State.credit:GetNode(0):SetTranslation(CREDIT_X, CREDIT_Y + p * p * 130.0)
end

local function RemoveTitleFan()
    for _, c in ipairs(State.fan) do
        Scene:KillEntity(c.entity)
    end
    State.fan = {}
end

-- Show or hide the things that decorate the title screen.
local function SetTitleDecorationVisible(visible)
    for _, c in ipairs(State.fan) do
        c.entity:SetVisible(visible)
    end
    if State.credit ~= nil then
        State.credit:SetVisible(visible)
    end
    if State.hint ~= nil then
        State.hint:SetVisible(visible)
    end
    State.labels.prompt:SetVisible(visible)
end

local function OpenHelp()
    State.help_return = State.phase
    State.phase = Phase.Help
    if State.help_return == Phase.Title then
        SetTitleDecorationVisible(false)
    end
    State.help:SetVisible(true)
    -- the panel covers the top of the table, and its edge would cut the bankroll
    -- line of the punto in half
    State.labels.punto_bank:SetVisible(false)
end

local function CloseHelp()
    State.help:SetVisible(false)
    State.labels.punto_bank:SetVisible(true)
    State.phase = State.help_return
    if State.phase == Phase.Title then
        SetTitleDecorationVisible(true)
    end
end

-- Throw away the current game and go back to the title screen.
local function ReturnToTitle()
    State.help:SetVisible(false)
    State.labels.punto_bank:SetVisible(true)
    ClearTable()
    SetBanner(nil)
    SetMoods('neutral', 'neutral')
    CallMethod(State.banker_char, 'ResetBankroll')
    CallMethod(State.punto_char, 'ResetBankroll')
    State.bet = START_BET
    State.game_over = nil
    State.timer = 0.0
    State.natural = false
    State.after_punto = false
    State.finishing = false
    State.shown_cards = 0
    State.deal_step = 0
    SetGameUiVisible(false)
    SetTitleFade(0.0)
    if #State.fan == 0 then
        BuildTitleFan()
    end
    PlaceTitleFan(0.0)
    if State.credit ~= nil then
        State.credit:SetVisible(true)
        PlaceCredit(0.0)
    end
    State.title_fade = 0.0
    State.title_t = 0.0
    State.rain_left = 0.0
    State.phase = Phase.Title
    SetLabel('punto', '')
    SetLabel('punto_bank', '')
    SetLabel('banker', '')
    SetLabel('bank', '')
    SetLabel('bet', '')
    SetLabel('hint', '')
    Say('')
    SetLabel('prompt', 'Press SPACE to play')
    SetTitleDecorationVisible(true)
end

local function BeginHand()
    ClearTable()
    SetBanner(nil)
    SetMoods('neutral', 'neutral')
    State.phase = Phase.Dealing
    State.deal_step = 0
    State.timer = 0.0
    Say('Dealing...')
    SetLabel('hint', '')
    UpdateHud()
end

local function DealStep()
    State.deal_step = State.deal_step + 1
    local s = State.deal_step
    if s == 1 then
        AddCard(State.banker, BANKER_Y)
    elseif s == 2 then
        AddCard(State.punto, PUNTO_Y)
    elseif s == 3 then
        AddCard(State.banker, BANKER_Y)
    elseif s == 4 then
        AddCard(State.punto, PUNTO_Y)
    else
        local p = HandTotal(State.punto)
        local b = HandTotal(State.banker)
        UpdateHud()
        if p >= 8 or b >= 8 then
            Say('Natural!')
            State.timer = 1.0
            State.phase = Phase.Reveal
            State.natural = true
        else
            State.phase = Phase.PuntoDraw
            State.timer = 0.8
        end
        return
    end
    UpdateHud()
    State.timer = (s == 4) and 1.15 or 0.4
end

-- Called when the game is first loaded.
function LoadGame()
    Game:SetViewport(-400, -300, 800, 600)
    Camera.SetViewport(base.FRect:new(-400.0, -300.0, 800.0, 600.0))
    math.randomseed(os.time())
    return true
end

-- Called after the game has been loaded and the game can
-- be started.
function StartGame()
    Game:Play('Table')
end

function SaveGame()
end

function StopGame()
end

function BeginPlay(scene, map)
    -- smooth jazz in the background for the whole session. The 'jazz' audio
    -- graph loops forever and keeps playing through the title screen, the
    -- help and the game itself.
    Audio:SetMusicGain(MUSIC_GAIN)
    if not Audio:PlayMusic('jazz') then
        Game:DebugPrint('Failed to start the background music.')
    end
    State.shoe = BuildShoe()
    State.punto = {}
    State.banker = {}
    State.phase = Phase.Title
    State.layer = 10
    State.title_fade = 0.0
    State.title_t = 0.0
    -- Everything that stays put on the table is placed in the 'Table' scene in
    -- the editor: the table, its frame, the title lettering, the shoe, the
    -- portraits and their glows, the labels and the help panel. The script only
    -- looks them up by their instance names. The cards, the bank notes and the
    -- title fan come and go while the game is played so they are spawned here.
    State.table = FindInScene('Table Top')
    State.banner = FindInScene('Banner')
    State.credit = FindInScene('Credit')
    State.money = FindInScene('Money Rain')
    State.hint = FindInScene('Hint Label')
    State.help = FindInScene('Help')
    State.banker_char = FindInScene('Banker Portrait')
    State.punto_char = FindInScene('Punto Portrait')

    -- the shoe, a messy pile of card backs, is an entity of its own
    State.shoe_entity = FindInScene('Shoe')
    State.cash = FindInScene('Cash Stack')
    State.bet_pile = FindInScene('Bet Pile')
    BuildTitleFan()

    -- The glow behind the banker is strongest at the bottom and fades out towards
    -- the top. The glow behind the punto is the other way around. The glows stay
    -- put while the characters rock. Then a wide, even glow behind each row of cards.
    State.backdrops = {
        FindInScene('Banker Backdrop'),
        FindInScene('Punto Backdrop'),
        FindInScene('Card Glow Punto'),
        FindInScene('Card Glow Banker')
    }
    -- (the fractions keep the values floats, not integers)
    State.backdrops[1]:GetNode(0):GetDrawable():SetUniform('kCenterY', 0.80)
    State.backdrops[2]:GetNode(0):GetDrawable():SetUniform('kCenterY', 0.30)

    State.labels.punto = FindInScene('Label Punto')
    State.labels.punto_bank = FindInScene('Label Punto Bank')
    State.labels.prompt = FindInScene('Label Prompt') -- the title screen prompt keeps the plain white font
    State.labels.status = FindInScene('Label Status')
    State.labels.hint = FindInScene('Label Hint')
    State.labels.banker = FindInScene('Label Banker')
    State.labels.bank = FindInScene('Label Bank')
    State.labels.bet = FindInScene('Label Bet')
    -- the text of the labels is filled in on the first Update.
    State.hud_dirty = true
    State.banner_dirty = true
end

function EndPlay(scene, map)
    State.labels = {}
    State.punto = {}
    State.banker = {}
    State.fan = {}
    State.credit = nil
    State.shoe_entity = nil
    State.cash = nil
    State.bet_pile = nil
    State.banker_char = nil
    State.punto_char = nil
    State.backdrops = {}
    State.money = nil
    State.hint = nil
    State.help = nil
    State.table = nil
    State.banner = nil
end

function Tick(game_time, dt)
end

function Update(game_time, dt)
    -- the camera, which shakes for a moment after a hand if it has been told to
    Game:SetViewport(Camera.Update(dt))

    if State.hud_dirty then
        -- the title screen: just the lettering and a prompt, no game UI yet.
        State.hud_dirty = false
        SetGameUiVisible(false)
        SetTitleFade(0.0)
        PlaceTitleFan(0.0)
        PlaceCredit(0.0)
        State.help:SetVisible(false)
        SetLabel('punto', '')
    SetLabel('punto_bank', '')
        SetLabel('banker', '')
        SetLabel('bank', '')
        SetLabel('bet', '')
        SetLabel('hint', '')
        Say('')
        SetLabel('prompt', 'Press SPACE to play')
    end
    if State.banner_dirty and State.banner then
        State.banner_dirty = false
        SetBanner(nil)
    end

    if State.rain_left > 0.0 and State.money ~= nil then
        State.rain_left = State.rain_left - dt
        State.rain_acc = State.rain_acc + dt
        while State.rain_acc >= RAIN_INTERVAL do
            State.rain_acc = State.rain_acc - RAIN_INTERVAL
            State.money:GetNode(0):GetDrawable():Command('EmitParticles',
                                                         'count', 2)
        end
    end

    -- a gentle drizzle of money on the title screen
    if State.phase == Phase.Title and State.money ~= nil then
        State.drizzle_acc = State.drizzle_acc + dt
        if State.drizzle_acc >= State.drizzle_next then
            State.drizzle_acc = 0.0
            State.drizzle_next = DRIZZLE_MIN + math.random() * (DRIZZLE_MAX - DRIZZLE_MIN)
            State.money:GetNode(0):GetDrawable():Command('EmitParticles', 'count', 1)
        end
    end

    if State.phase == Phase.Title then
        -- gently blink the prompt
        State.title_t = State.title_t + dt
        State.labels.prompt:SetVisible(math.sin(State.title_t * 3.2) > -0.8)
        return
    elseif State.phase == Phase.TitleOut then
        State.title_fade = math.min(1.0, State.title_fade + dt / TITLE_OUT_TIME)
        SetTitleFade(State.title_fade)
        PlaceTitleFan(State.title_fade * TITLE_OUT_TIME)
        PlaceCredit(State.title_fade * TITLE_OUT_TIME)
        if State.title_fade >= 1.0 then
            RemoveTitleFan()
            if State.credit ~= nil then
                State.credit:SetVisible(false)
            end
            -- the lettering is gone, bring in the table and start the game.
            State.phase = Phase.Bet
            SetGameUiVisible(true)
            Say('Up/Down: change bet')
            SetLabel('hint', 'SPACE to deal')
            UpdateHud()
        end
        return
    end
    -- the totals only count the cards that have been flipped face up. The cards
    -- flip on their own so look at how many are shown to know when to refresh.
    -- (the table is not showing while the title screen is, or the help that was
    -- opened from it, so its labels stay empty)
    local on_title = State.phase == Phase.Title or
                         (State.phase == Phase.Help and State.help_return == Phase.Title)
    local shown = CountShownCards()
    if shown ~= State.shown_cards then
        State.shown_cards = shown
        if not on_title then
            UpdateHud()
        end
    end

    if State.phase == Phase.Dealing then
        State.timer = State.timer - dt
        if State.timer <= 0.0 then
            DealStep()
        end
    elseif State.phase == Phase.PuntoDraw then
        State.timer = State.timer - dt
        if State.timer <= 0.0 then
            if PuntoThirdCard() then
                AddCard(State.punto, PUNTO_Y)
                Say('Punto draws a card')
                UpdateHud()
            else
                Say('Punto stands')
            end
            State.timer = 1.15
            State.after_punto = true
            State.phase = Phase.Reveal
        end
    elseif State.phase == Phase.Reveal then
        State.timer = State.timer - dt
        if State.timer <= 0.0 then
            if State.natural then
                State.natural = false
                State.after_punto = false
                Finish()
            elseif State.after_punto then
                State.after_punto = false
                StartBankerTurn()
            elseif State.finishing then
                State.finishing = false
                Finish()
            else
                Finish()
            end
        end
    end
end

function OnKeyDown(symbol, modifier_bits)
    if State.phase == Phase.Help then
        -- the rules are open: F1 or Esc close them again.
        if symbol == wdk.Keys.F1 or symbol == wdk.Keys.Escape then
            CloseHelp()
        end
        return
    end

    if symbol == wdk.Keys.F1 then
        -- help is available from the main screen and between hands.
        if State.phase == Phase.Title or State.phase == Phase.Bet or State.phase ==
            Phase.Result then
            OpenHelp()
        end
        return
    end

    if symbol == wdk.Keys.Escape then
        if State.phase == Phase.Title then
            -- already on the title screen, quit the game.
            Game:Quit(0)
        else
            ReturnToTitle()
        end
        return
    end

    if State.phase == Phase.Title then
        if symbol == wdk.Keys.Space then
            State.phase = Phase.TitleOut
            State.labels.prompt:SetVisible(true)
            SetLabel('prompt', '')
            if State.hint ~= nil then
                State.hint:SetVisible(false)
            end
            Say('')
        end
        return
    elseif State.phase == Phase.TitleOut then
        return
    end

    if State.phase == Phase.Bet or State.phase == Phase.Result then
        if symbol == wdk.Keys.ArrowUp then
            State.bet = math.min(MaxBet(), State.bet + 10)
                    UpdateHud()
        elseif symbol == wdk.Keys.ArrowDown then
            State.bet = math.max(MIN_BET, State.bet - 10)
                    UpdateHud()
        elseif symbol == wdk.Keys.Enter or symbol == wdk.Keys.Space then
            if State.game_over ~= nil then
                -- the game has ended, back to the main screen for a new one
                ReturnToTitle()
            else
                BeginHand()
            end
        end
    elseif State.phase == Phase.BankerTurn then
        if symbol == wdk.Keys.KeyD then
            AddCard(State.banker, BANKER_Y)
            UpdateHud()
            State.finishing = true
            State.timer = 1.15
            State.phase = Phase.Reveal
            Say('Banker draws')
        elseif symbol == wdk.Keys.KeyS then
            Say('Banker stands')
            State.timer = 0.6
            State.phase = Phase.Reveal
        end
    end
end

function OnKeyUp(symbol, modifier_bits)
end

function OnMousePress(mouse)
end

function OnMouseRelease(mouse)
end

function OnMouseMove(mouse)
end

function OnUIOpen(ui)
end

function OnUIClose(ui, result)
end

function OnUIAction(ui, action)
end

function OnAudioEvent(event)
end

function OnGameEvent(event)
end
