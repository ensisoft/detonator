
local shaking    = false
local viewport   = nil
local shake_time = 0
local shake_duration = 0
local shake_strength = glm.vec2:new(0.0, 0.0)
local shake_iterations = 0.0
local shake_jitter = false
local shake_amplitude = glm.vec2:new(0.0, 0.0)

Camera = {}

Camera.SetViewport = function(vp)
  viewport = vp
end

-- Start shaking the camera. Without the 'mode' (or with 'sine') the shake is a sine wave of the given strength and the number of iterations
-- that dies down by a fixed factor on every update. A new shake is ignored while one is going on.
-- With mode 'jitter' the viewport jumps around randomly by whole game units on every update, in a range that dies down linearly with the time left
-- (iterations are not used). This looks more like an impact and keeps pixel art crisp. A new jitter shake replaces the one that is going on,
-- and a jitter shake with zero duration stops it.
Camera.Shake = function(strength, duration, iterations, mode)
   if mode == 'jitter' then
      shake_jitter = true
      shake_amplitude = strength
      shake_time = 0
      shake_duration = duration
      shaking = duration > 0
      return
   end
   if shaking then
    return
   end
   shake_jitter = false
   shake_time     = 0
   shake_duration = duration
   shake_strength = strength
   shake_iterations = iterations
   shaking = true
end


Camera.Update = function(dt)
    if shaking == false then
        return viewport
    end
    shake_time = shake_time + dt

    if shake_jitter then
        shaking = shake_time < shake_duration
        if not shaking then
            return viewport
        end
        local left = 1.0 - shake_time / shake_duration
        local ax = math.max(1, math.floor(shake_amplitude.x * left + 0.5))
        local ay = math.max(1, math.floor(shake_amplitude.y * left + 0.5))
        local v = viewport:Copy()
        v:Translate(math.random(-ax, ax), math.random(-ay, ay))
        return v
    end

    -- first level of shake
    local t = base.clamp(0.0, 1.0, shake_time / shake_duration)
    local x = math.sin(t * math.pi*2.0 * shake_iterations)

    local v = viewport:Copy()
    v:Translate(shake_strength.x * x, shake_strength.y * x)
    shake_strength = shake_strength * 0.97
    shaking = shake_time < shake_duration
    return v
end