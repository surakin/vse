-- The rules of the level. Taking the access code sets off the alarm and unlocks the reactor; at the reactor the
-- player starts it and holds out while it comes up. The game reads `game_rules` and does what it says.
-- params: player (the player's body), terminal (where the reactor is started).

local kHoldOut = 30 -- seconds
local kWaves = 3    -- spread over them
local kReach = 2.5  -- metres from the terminal

local kExplore, kAlarm, kHoldout, kWon, kLost = 0, 1, 2, 3, 4

behavior('level', {
  on_create = function(self)
    self.phase = kExplore
    self.wave = 0
    self.ends = 0
    persist('phase', 'wave', 'ends', 'card', 'used')
    -- The handlers only note what happened.
    event.on('pickup', function(me, pickup)
      if pickup.kind == 'keycard' then me.card = true end
    end)
    event.on('use', function(me) me.used = true end)
  end,

  on_update = function(self)
    local used = self.used
    self.used = nil
    local body = component.get(self.params.player, 'game_body')
    local here = transform.position(self.params.player)
    if self.phase ~= kWon and body and body.health <= 0 then
      self.phase = kLost
    elseif self.phase == kExplore and self.card then
      self.phase = kAlarm
      event.emit('alarm', {})
    elseif self.phase == kAlarm and used then
      local at = self.params.terminal
      local dx, dz = here.x - at.x, here.z - at.z
      if dx * dx + dz * dz <= kReach * kReach then
        self.phase = kHoldout
        self.ends = time.now() + kHoldOut
      end
    end
    local left = 0
    if self.phase == kHoldout then
      left = self.ends - time.now()
      if left <= 0 then
        left = 0
        self.phase = kWon
      else
        self.wave = math.min(kWaves, 1 + math.floor((kHoldOut - left) / (kHoldOut / kWaves)))
      end
    end
    component.set(self.entity, 'game_rules', { phase = self.phase, left = left, wave = self.wave })
  end,
})
