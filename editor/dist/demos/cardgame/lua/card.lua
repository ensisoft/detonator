-- Entity script for the 'Card' entity: how a dealt card moves.
--
-- A dealt card is spawned at the shoe, face down. It slides to its target
-- position on the table, twists and settles to a small random tilt, and as it
-- lands it flips over to show its face. The game script only decides where
-- the card should go by setting script variables on the entity:
--
--   target_x, target_y  where the card should end up. These change when a
--                       third card is dealt and the hand is centered again.
--   tile                the index of the face in the card deck tile map
--   dealt               true for cards that animate themselves. The cards of
--                       the title screen fan are placed by the game script.
--   shown               set by this script when the card is face up.
--
-- The card starts from the position it was spawned at.

-- how much the face down card is twisted when it is dealt and how much it is
-- tilted when it has landed (radians)
local CARD_TILT = 0.07
local CARD_DEAL_TWIST = 0.30
-- the cards don't land perfectly, a little offset to the target in game units
local CARD_JITTER_X = 2
local CARD_JITTER_Y = 6
-- a dealt card is this much bigger (a fraction) while it is held up high above the table
local CARD_LIFT = 0.10
-- exponential smoothing rate for the card sliding to its spot (lower is slower)
local FLY_SPEED = 8.5
-- seconds for the card flip
local FLIP_TIME = 0.28

-- The script environment is shared by every instance of the entity class so
-- the per instance state is kept in a table keyed by the entity id.
local cards = {}

local function Random(amount)
    return (math.random() * 2.0 - 1.0) * amount
end

local function GetCard(entity)
    local id = entity:GetId()
    local c = cards[id]
    if c == nil then
        local position = entity:GetNode(0):GetTranslation()
        c = {
            x = position.x,
            y = position.y,
            rot = Random(CARD_TILT),          -- the tilt the card ends up with
            cur_rot = Random(CARD_DEAL_TWIST), -- and the twist it is dealt with
            jit_x = Random(CARD_JITTER_X),
            jit_y = Random(CARD_JITTER_Y),
            age = 0.0,
            flip = nil
        }
        cards[id] = c
        if entity.dealt then
            -- cards are dealt face down and flipped when they arrive.
            -- the +0.25 keeps the value a float so the sampler uniform stays a float
            -- tile index. the shader truncates it to an integer.
            local face = entity:FindNode('Face')
            local back = entity:FindNode('Back')
            face:GetDrawable():SetUniform('kTileIndex', math.floor(entity.tile) + 0.25)
            face:GetDrawable():SetVisible(false)
            back:GetDrawable():SetVisible(true)
        end
    end
    return c
end

-- Called when the entity has been spawned and the game play begins for it.
function BeginPlay(entity, scene, map)
    GetCard(entity)
end

-- Called when the entity is being removed from the scene.
function EndPlay(entity, scene, map)
    cards[entity:GetId()] = nil
end

-- Called on every game update.
function Update(entity, game_time, dt)
    if not entity.dealt then
        return
    end
    local c = GetCard(entity)
    local tx = entity.target_x + c.jit_x
    local ty = entity.target_y + c.jit_y
    local dist = math.sqrt((tx - c.x) ^ 2 + (ty - c.y) ^ 2)
    -- the card slows down the closer it gets so that it lands softly
    local soft = 0.65 + 0.35 * math.min(1.0, dist / 60.0)
    local k = math.min(1.0, dt * FLY_SPEED * soft)
    c.x = c.x + (tx - c.x) * k
    c.y = c.y + (ty - c.y) * k
    c.cur_rot = c.cur_rot + (c.rot - c.cur_rot) * k
    c.age = c.age + dt

    -- a dealt card starts a little bigger, as if it was held up above the
    -- table, and comes down to its normal size as it lands.
    local lift = 1.0 + CARD_LIFT * math.min(1.0, dist / 220.0)

    -- the flip starts as the card is about to land
    if c.flip == nil and c.age > 0.30 and dist < 14.0 then
        c.flip = 0.0
    end
    local squash = 1.0
    if c.flip ~= nil and c.flip < FLIP_TIME then
        c.flip = c.flip + dt
        local t = math.min(1.0, c.flip / FLIP_TIME)
        -- squash the card to nothing, swap the side, grow back.
        squash = math.max(math.abs(1.0 - 2.0 * t), 0.02)
        if t >= 0.5 and not entity.shown then
            entity.shown = true
            entity:FindNode('Face'):GetDrawable():SetVisible(true)
            entity:FindNode('Back'):GetDrawable():SetVisible(false)
        end
    end

    local root = entity:GetNode(0)
    root:SetScale(squash * lift, lift)
    root:SetTranslation(c.x, c.y)
    root:SetRotation(c.cur_rot)
end
