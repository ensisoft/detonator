-- Entity script for the 'Bank Note' entity: a banknote that flies from the bet
-- pile to the winner of the hand and is gone when it gets there.
--
-- The game script spawns the notes where the bet is lying and sets script
-- variables on them:
--
--   start_x, start_y    where the flight begins, which is also where the note
--                       is spawned
--   target_x, target_y  where the note is going
--   delay               seconds to wait before the note takes off, so that the
--                       notes of a bet leave one after another
--   duration            seconds the flight takes
--   flying              the note only flies when this is true
--
-- The note is hidden until it takes off. It follows a small arc, spins a little
-- and gets smaller as it gets close to the winner. Then the note removes itself
-- from the scene.

-- how high the notes arc over the straight line (game units), and how
-- much they spin on their way (radians)
local ARC_HEIGHT = 70.0
local SPIN = 1.6
-- the scale the note has when it arrives
local END_SCALE = 0.55

-- The script environment is shared by every instance of the entity class so
-- the per instance state is kept in a table keyed by the entity id.
local notes = {}

local function GetNote(entity)
    local id = entity:GetId()
    local n = notes[id]
    if n == nil then
        n = {
            time = 0.0,
            spin = (math.random() * 2.0 - 1.0) * SPIN,
            tilt = (math.random() * 2.0 - 1.0) * 0.3,
            arc = ARC_HEIGHT * (0.6 + math.random() * 0.8)
        }
        notes[id] = n
        -- waiting for the take off
        entity:SetVisible(false)
    end
    return n
end

-- Called when the entity has been spawned and the game play begins for it.
function BeginPlay(entity, scene, map)
    GetNote(entity).scene = scene
end

-- Called when the entity is being removed from the scene.
function EndPlay(entity, scene, map)
    notes[entity:GetId()] = nil
end

-- Called on every game update.
function Update(entity, game_time, dt)
    if not entity.flying then
        return
    end
    local n = GetNote(entity)
    n.time = n.time + dt
    if n.time < entity.delay then
        return
    end
    local p = (n.time - entity.delay) / entity.duration
    if p >= 1.0 then
        n.scene:KillEntity(entity)
        return
    end
    entity:SetVisible(true)

    -- ease in and out
    local e = p * p * (3.0 - 2.0 * p)
    local x = entity.start_x + (entity.target_x - entity.start_x) * e
    local y = entity.start_y + (entity.target_y - entity.start_y) * e
    -- the arc is the highest in the middle of the flight
    y = y - math.sin(p * math.pi) * n.arc
    local scale = 1.0 + (END_SCALE - 1.0) * e

    local root = entity:GetNode(0)
    root:SetTranslation(x, y)
    root:SetRotation(n.tilt + n.spin * e)
    root:SetScale(scale, scale)
end
