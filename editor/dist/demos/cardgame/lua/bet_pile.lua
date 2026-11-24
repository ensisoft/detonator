-- Entity script for the 'Bet Pile' entity: the few banknotes pushed into the
-- middle of the table that show the bet.
--
-- The entity has a loose fan of notes. The nodes 'Bet Note 1', 'Bet Note 2'
-- and so on, each with a 'Bet Shadow N' and a 'Bet Paper N' child, are
-- stacked bottom note first. The number of notes the entity has is the most it
-- can show. The script variable 'bet_count' says how many of them are shown,
-- which is one for every 'value_per_bet_note' of the bet.
--
-- The game script changes the pile by calling:
--
--   CallMethod(pile, 'SetBet', money)  -- one note for every 'value_per_bet_note'
--                                      -- of the bet, rounded up

-- Find out how many notes the entity has.
local function MaxNotes(entity)
    local count = 0
    while entity:FindNode('Bet Paper ' .. (count + 1)) ~= nil do
        count = count + 1
    end
    return count
end

-- Show the first bet_count notes and hide the rest.
local function Apply(entity)
    local max = MaxNotes(entity)
    local count = math.max(0, math.min(max, entity.bet_count))
    if count ~= entity.bet_count then
        entity.bet_count = count
    end
    for i = 1, max do
        local visible = i <= count
        entity:FindNode('Bet Shadow ' .. i):GetDrawable():SetVisible(visible)
        entity:FindNode('Bet Paper ' .. i):GetDrawable():SetVisible(visible)
    end
end

-- Called when the entity has been spawned and the game play begins for it.
function BeginPlay(entity, scene, map)
    Apply(entity)
end

-- Show a note for every started 'value_per_bet_note' of the bet. There are only
-- so many notes in the entity, a bigger bet shows all of them.
function SetBet(entity, amount)
    local n = math.ceil(amount / entity.value_per_bet_note)
    if n == entity.bet_count then
        return
    end
    entity.bet_count = n
    Apply(entity)
end
