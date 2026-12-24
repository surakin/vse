-- What an enemy does: it walks its route until it sees or hears something, goes after it, attacks, and (a trooper)
-- takes cover when hurt. It reads its body (`game_body`), and says where it looks, what it is doing and when it
-- attacks (`game_mind`); the game does the walking, the turning and the hitting.
-- params: type (see `enemy_types.h`), player (the player's body), route (points to walk in turn; none: it stands).

local fsm = require('fsm')

local kEyes = 0.6       -- above the centre of a body
local kChest = 0.4      -- what it looks for on the player
local kCentre = 0.92    -- of a body, over the floor
local kAlarm = 45       -- metres from the player an alarm is answered within
local kReached = 0.8    -- metres from a point of the route
local kSettle = 1       -- seconds after being sent before the agent's state is about that point
local kMoved = 1        -- metres a goal moves before the agent is sent again
local kLost = 0.6       -- seconds out of sight before an attack is given up
local kInCover = 2.5    -- seconds it waits there
local kToCover = 6      -- seconds it takes at most to get there
local kCoverRings = { 3, 5 }  -- metres
local kCoverWays = 12
local kQueries = 8      -- navigation queries a search for cover may make (all a tick allows)
local kCoverWalk = 9    -- metres it walks to a place out of sight, at most

local function flat(a, b)
  local dx, dz = b.x - a.x, b.z - a.z
  return math.sqrt(dx * dx + dz * dz)
end

-- Whether the walls hide `there` from `here`, both points at the height of a body's centre.
local function hidden(here, there)
  local eye = vec3.new(here.x, here.y + kEyes, here.z)
  local target = vec3.new(there.x, there.y + kChest, there.z)
  local distance = vec3.distance(eye, target)
  if distance < 0.001 then return false end
  local way = vec3.new((target.x - eye.x) / distance, (target.y - eye.y) / distance, (target.z - eye.z) / distance)
  return physics.raycast(eye, way, distance, 'wall') ~= nil
end

local function notice(self, point)
  self.known = vec3.new(point.x, point.y, point.z)
  self.until_time = time.now() + self.params.type.memory
end

-- The player's position if it sees it, or nil.
local function seen(self, here, yaw)
  local type = self.params.type
  local body = component.get(self.params.player, 'game_body')
  if not body or body.health <= 0 then return nil end
  local there = transform.position(self.params.player)
  local distance = vec3.distance(here, there)
  if distance > type.sight then return nil end
  local dx, dz = there.x - here.x, there.z - here.z
  local across = math.sqrt(dx * dx + dz * dz)
  -- Within arm's length, or while attacking, it does not matter which way it faces.
  if across > 1.5 and self.state ~= 'attack' then
    local ahead = (dx * math.sin(yaw) + dz * math.cos(yaw)) / across
    if ahead < math.cos(math.rad(type.half_angle)) then return nil end
  end
  if hidden(here, there) then return nil end
  return there
end

-- Sends the agent to `point`, unless it already goes there.
local function walk(self, point)
  if self.sent and flat(self.sent, point) < kMoved then return end
  nav.walk_to(self.entity, point)
  self.sent = vec3.new(point.x, point.y, point.z)
  self.sent_time = time.now()
end

local function stand(self)
  if self.sent then
    nav.stop(self.entity)
    self.sent = nil
  end
end

-- The crowd has given the last goal up or reached it.
local function walked(self)
  if not self.sent or time.now() - self.sent_time <= kSettle then return false end
  local agent = nav.agent_state(self.entity)
  return agent ~= nil and (agent.state == 'arrived' or agent.state == 'blocked' or agent.state == 'failed')
end

-- A place near where the walls hide it from `threat`, a short walk away; else one further from it.
local function cover(here, threat)
  -- The mesh is on the floor, under the body's centre.
  local from = vec3.new(here.x, here.y - kCentre, here.z)
  local queries = 0
  for _, radius in ipairs(kCoverRings) do
    for i = 0, kCoverWays - 1 do
      local angle = i * 2 * math.pi / kCoverWays
      local point = vec3.new(from.x + radius * math.sin(angle), from.y, from.z + radius * math.cos(angle))
      if queries + 2 <= kQueries and hidden(vec3.new(point.x, here.y, point.z), threat) then
        queries = queries + 1
        local on = nav.nearest_point(point, 0.5, nil)
        if on and hidden(vec3.new(on.x, here.y, on.z), threat) then
          -- Not one on the other side of a wall.
          queries = queries + 1
          local path = nav.find_path(from, on, nil)
          if path and not path.partial and path.cost <= kCoverWalk then return on end
        end
      end
    end
  end
  local away = math.max(flat(threat, here), 0.001)
  return vec3.new(here.x + (here.x - threat.x) / away * 4, here.y, here.z + (here.z - threat.z) / away * 4)
end

local function patrol(self, here)
  local route = self.params.route
  if not route or #route == 0 then
    stand(self)
    return
  end
  local point = route[self.at]
  -- The crowd may give a point up short of it: something lies there, or nothing leads to it.
  if flat(here, point) < kReached or walked(self) then
    self.at = self.at % #route + 1
    point = route[self.at]
    self.sent = nil
  end
  walk(self, point)
end

local on_enter = {
  -- The last goal of a chase says nothing about the route.
  patrol = function(self) self.sent = nil end,
  attack = function(self)
    self.winding = nil
    self.ready = time.now()
    self.saw = time.now()
  end,
  cover = function(self)
    self.cover = nil
    self.in_cover = nil
  end,
}

local function attending(self)
  return time.now() < self.until_time
end

local function in_reach(self, sense)
  return sense.point and flat(sense.here, sense.point) <= self.params.type.range
end

local states = {
  patrol = function(self, sense)
    if attending(self) then return 'notice' end
    patrol(self, sense.here)
  end,

  notice = function(self, sense)
    stand(self)
    if fsm.elapsed(self) < self.params.type.reaction then return end
    if in_reach(self, sense) then return 'attack' end
    return attending(self) and 'chase' or 'patrol'
  end,

  chase = function(self, sense)
    if in_reach(self, sense) then return 'attack' end
    if not attending(self) then return 'patrol' end
    if flat(sense.here, self.known) < kReached then
      stand(self)
    else
      walk(self, self.known)
    end
  end,

  attack = function(self, sense)
    local type = self.params.type
    local now = time.now()
    if sense.point then self.saw = now end
    local far = sense.point and flat(sense.here, sense.point) > type.range * 1.2
    if far or now - self.saw > kLost then return 'chase' end
    -- A skitterer is on the player all the way; a hurt drone comes on while it shoots.
    if type.hurt == 'rush' or (type.hurt == 'advance' and self.hurt) then
      if flat(sense.here, self.known) > 1 then walk(self, self.known) else stand(self) end
    else
      stand(self)
    end
    if self.winding then
      if now >= self.winding then
        self.winding = nil
        self.ready = now + type.cooldown
        self.attacks = self.attacks + 1
      end
    elseif sense.point and now >= self.ready then
      self.winding = now + type.windup
      self.windups = self.windups + 1
      -- A ray goes where the player was when the wind-up began: it can be stepped out of.
      self.aim = vec3.new(sense.point.x, sense.point.y + kChest, sense.point.z)
    end
    -- A shot goes at where the player is when it leaves.
    if type.attack ~= 'ray' and sense.point then
      self.aim = vec3.new(sense.point.x, sense.point.y + kChest, sense.point.z)
    end
  end,

  cover = function(self, sense)
    if not self.cover then
      self.cover = cover(sense.here, self.known)
    end
    if not self.in_cover then
      walk(self, self.cover)
      if flat(sense.here, self.cover) < kReached or walked(self) or fsm.elapsed(self) > kToCover then
        self.in_cover = time.now()
      end
      return
    end
    stand(self)
    if time.now() - self.in_cover < kInCover then return end
    self.hurt = false
    return attending(self) and 'chase' or 'patrol'
  end,
}

behavior('enemy', {
  on_create = function(self)
    self.at = self.params.first or 1
    self.until_time = 0
    self.known = vec3.new(0, 0, 0)
    self.aim = vec3.new(0, 0, 0)
    self.windups = 0
    self.attacks = 0
    self.hurt = false
    fsm.go(self, 'patrol')
    self.called = self.params.alerted or false
    persist('state', 'entered', 'at', 'until_time', 'known', 'aim', 'windups', 'attacks', 'hurt', 'called', 'heard',
      'struck', 'winding', 'ready', 'saw', 'cover', 'in_cover', 'sent', 'sent_time')
    -- The handlers only note what happened: a reload replaces what is done about it, and these stay as they were.
    event.on('shot', function(me, shot)
      me.heard = vec3.new(shot.position.x, shot.position.y, shot.position.z)
    end)
    event.on('alarm', function(me) me.called = true end)
    event.on('hit', function(me, hit)
      if hit.target == me.entity and hit.health > 0 then me.struck = true end
    end)
  end,

  on_update = function(self)
    local body = component.get(self.entity, 'game_body')
    if not body or body.health <= 0 then return end
    local here = transform.position(self.entity)
    local type = self.params.type
    if self.heard then
      if vec3.distance(here, self.heard) <= type.hearing then notice(self, self.heard) end
      self.heard = nil
    end
    if self.struck then
      self.struck = nil
      self.hurt = true
      local player = component.get(self.params.player, 'game_body')
      if player and player.health > 0 then notice(self, transform.position(self.params.player)) end
      if type.hurt == 'cover' and self.state ~= 'cover' then fsm.go(self, 'cover', on_enter) end
    end
    -- The alarm, or one that was sent after the player and has lost it.
    if self.called or (self.params.hunts and not attending(self)) then
      self.called = false
      local player = component.get(self.params.player, 'game_body')
      -- One sent after the player finds them wherever they are.
      local near = self.params.hunts or flat(here, transform.position(self.params.player)) <= kAlarm
      if player and player.health > 0 and near then
        notice(self, transform.position(self.params.player))
      end
    end
    local point = seen(self, here, body.yaw)
    if point then notice(self, point) end
    fsm.step(self, states, on_enter, { here = here, point = point })
    local state = self.state
    component.set(self.entity, 'game_mind', {
      look = self.known,
      looking = state == 'notice' or state == 'chase' or state == 'attack',
      aware = state ~= 'patrol',
      state = ({ patrol = 0, notice = 1, chase = 2, attack = 3, cover = 4 })[state],
      windups = self.windups,
      attacks = self.attacks,
      aim = self.aim,
    })
  end,
})
