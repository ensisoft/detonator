-- Entity script shared by the 'Banker Portrait' and the 'Punto Portrait'
-- entities. Everything that is specific to the characters lives here, the
-- game script only tells a character how the hand went by calling the
-- SetMood method:
--
--   CallMethod(entity, 'SetMood', 'win')   -- 'neutral', 'win' or 'lose'
--
-- The characters rock gently from side to side all the time. After a hand
-- they react: a happy hop and a grin for the winner and a head shake with a
-- grimace for the loser.
--
-- The entities have two script variables that give each character its own
-- rhythm: 'sway_speed' and 'sway_phase'.
--
-- Each character also has the money they play with, kept in script variables:
-- 'bankroll' is what they have now and 'start_bankroll' is what they start
-- with, and what they get again for a new game. The game script reads
-- the bankroll variable and changes it with the AddBankroll method:
--
--   local money = CallMethod(entity, 'AddBankroll', -50)

-- how far the characters rock to each side
local SWAY = 4.5

-- The script environment is shared by every instance of the entity class so the
-- per instance state is kept in a table keyed by the entity id.
local characters = {}

-- Find the state of an entity. The base position of the character is
-- whatever position the entity was spawned at.
local function GetCharacter(entity)
    local id = entity:GetId()
    local c = characters[id]
    if c == nil then
        local position = entity:GetNode(0):GetTranslation()
        c = {
            x = position.x,
            y = position.y,
            mood = 'neutral',
            mood_time = 0.0
        }
        characters[id] = c
    end
    return c
end

-- Called when the entity has been spawned and the game play begins for it.
function BeginPlay(entity, scene, map)
    GetCharacter(entity)
end

-- Called when the entity is being removed from the scene.
function EndPlay(entity, scene, map)
    characters[entity:GetId()] = nil
end

-- Add money to the bankroll of the character, or take it away with a negative
-- amount. The character can't have less than nothing. Returns the new bankroll.
function AddBankroll(entity, amount)
    entity.bankroll = math.max(0, entity.bankroll + amount)
    return entity.bankroll
end

-- Give the character their starting money back, for a new game.
function ResetBankroll(entity)
    entity.bankroll = entity.start_bankroll
end

-- Change the expression of the character: 'neutral', 'win' or 'lose'.
-- The game script calls this with CallMethod.
function SetMood(entity, mood)
    local c = GetCharacter(entity)
    if c.mood == mood then
        return
    end
    c.mood = mood
    c.mood_time = 0.0
    entity:GetNode(0):GetDrawable():SetActiveTextureMap(mood)
end

-- Called on every game update.
function Update(entity, game_time, dt)
    local c = GetCharacter(entity)
    c.mood_time = c.mood_time + dt
    local t = c.mood_time
    local w = game_time * entity.sway_speed + entity.sway_phase

    local x = c.x + math.sin(w) * SWAY
    local y = c.y + math.sin(w * 2.0) * 0.8
    local tilt = math.sin(w + 0.6) * 0.022

    if c.mood == 'win' then
        local decay = math.exp(-t * 2.6)
        y = y - math.abs(math.sin(t * 9.0)) * 14.0 * decay          -- bouncing hops
        tilt = tilt + math.sin(t * 9.0) * 0.06 * decay
    elseif c.mood == 'lose' then
        x = x + math.sin(t * 32.0) * 6.0 * math.exp(-t * 3.0)       -- shaking the head
        y = y + math.min(1.0, t * 5.0) * 3.0                        -- and slumping
        tilt = tilt - math.min(1.0, t * 4.0) * 0.04
    end

    local node = entity:GetNode(0)
    node:SetTranslation(x, y)
    node:SetRotation(tilt)
end
