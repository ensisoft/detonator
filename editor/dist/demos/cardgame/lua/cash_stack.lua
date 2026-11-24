-- Entity script for the 'Cash Stack' entity: the pile of banknotes that shows
-- how much money the banker has.
--
-- The entity has a crooked stack of banknotes. The nodes 'Bank Note 1',
-- 'Bank Note 2' and so on, each with a 'Shadow N' and a 'Note N' child, are
-- stacked bottom note first. The number of notes the entity has is the limit
-- of how high the stack can grow, and the script variable 'count' says how many
-- of them are shown. There is always at least one note.
--
-- The game script changes the stack by calling:
--
--   CallMethod(stack, 'SetAmount', money)  -- one note for every 'value_per_note'
--                                          -- of money, rounded up
--   CallMethod(stack, 'SetCount', n)  -- show n notes (clamped to 1 .. max)
--   CallMethod(stack, 'Grow')         -- one more note, if there is room
--   CallMethod(stack, 'Shrink')       -- one note less, but never below one

-- Find out how many notes the entity has.
local function MaxNotes(entity)
    local count = 0
    while entity:FindNode('Note ' .. (count + 1)) ~= nil do
        count = count + 1
    end
    return count
end

-- Show the first count notes and hide the rest.
local function Apply(entity)
    local max = MaxNotes(entity)
    local count = math.max(1, math.min(max, entity.count))
    if count ~= entity.count then
        entity.count = count
    end
    for i = 1, max do
        local visible = i <= count
        entity:FindNode('Shadow ' .. i):GetDrawable():SetVisible(visible)
        entity:FindNode('Note ' .. i):GetDrawable():SetVisible(visible)
    end
end

-- Called when the entity has been spawned and the game play begins for it.
function BeginPlay(entity, scene, map)
    Apply(entity)
end

-- Show a pile that is big enough for the amount of money. The script variable
-- 'value_per_note' says how much money one note is worth. A note is shown for
-- every started value_per_note, so the pile only has the one note when the
-- money is all but gone.
function SetAmount(entity, amount)
    SetCount(entity, math.ceil(amount / entity.value_per_note))
end

function SetCount(entity, count)
    local n = math.floor(count)
    if n == entity.count then
        return
    end
    entity.count = n
    Apply(entity)
end

function Grow(entity)
    SetCount(entity, entity.count + 1)
end

function Shrink(entity)
    SetCount(entity, entity.count - 1)
end
