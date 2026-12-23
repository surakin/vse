-- What an enemy notices, and where it walks. It reads its body (`game_body`), says where it looks
-- (`game_mind`), and walks its route through the navigation mesh.
-- params: kind, player (the player's body), route (points to walk in turn; none: it stands).

-- Metres, degrees either side of ahead, metres, seconds a thing noticed is attended to.
local kSenses = {
  drone = { sight = 18, half_angle = 55, hearing = 25, memory = 5 },
  skitterer = { sight = 10, half_angle = 65, hearing = 40, memory = 4 },
  trooper = { sight = 22, half_angle = 60, hearing = 30, memory = 6 },
}
local kEyes = 0.6    -- above the centre of a body
local kChest = 0.4   -- what it looks for on the player
local kReached = 0.8 -- metres from a point of the route
local kSettle = 1    -- seconds after being sent before the agent's state is about that point

local function notice(self, point)
  self.look = vec3.new(point.x, point.y, point.z)
  self.until_time = time.now() + kSenses[self.params.kind].memory
end

-- The point of the player it sees, or nil.
local function seen(self, here, yaw)
  local senses = kSenses[self.params.kind]
  local body = component.get(self.params.player, 'game_body')
  if not body or body.health <= 0 then return nil end
  local there = transform.position(self.params.player)
  local eye = vec3.new(here.x, here.y + kEyes, here.z)
  local target = vec3.new(there.x, there.y + kChest, there.z)
  local distance = vec3.distance(eye, target)
  if distance > senses.sight or distance < 0.001 then return nil end
  local dx, dz = target.x - eye.x, target.z - eye.z
  local flat = math.sqrt(dx * dx + dz * dz)
  if flat > 1 then
    local ahead = (dx * math.sin(yaw) + dz * math.cos(yaw)) / flat
    if ahead < math.cos(math.rad(senses.half_angle)) then return nil end
  end
  local way = vec3.new(dx / distance, (target.y - eye.y) / distance, dz / distance)
  if physics.raycast(eye, way, distance, 'wall') then return nil end
  return there
end

local function patrol(self, here)
  local route = self.params.route
  if not route or #route == 0 then return end
  local point = route[self.at]
  local dx, dz = point.x - here.x, point.z - here.z
  local over = dx * dx + dz * dz < kReached * kReached
  -- The crowd may give a point up short of it: something lies there, or nothing leads to it.
  if not over and self.sent == self.at and time.now() - self.sent_time > kSettle then
    local agent = nav.agent_state(self.entity)
    over = agent ~= nil and (agent.state == 'arrived' or agent.state == 'blocked' or agent.state == 'failed')
  end
  if over then
    self.at = self.at % #route + 1
    point = route[self.at]
    self.sent = nil
  end
  if self.sent ~= self.at then
    nav.walk_to(self.entity, point)
    self.sent = self.at
    self.sent_time = time.now()
  end
end

behavior('enemy', {
  on_create = function(self)
    self.at = self.params.first or 1
    self.until_time = 0
    self.look = vec3.new(0, 0, 0)
    event.on('shot', function(me, shot)
      local hearing = kSenses[me.params.kind].hearing
      if vec3.distance(transform.position(me.entity), shot.position) <= hearing then
        notice(me, shot.position)
      end
    end)
  end,

  on_update = function(self)
    local body = component.get(self.entity, 'game_body')
    if not body or body.health <= 0 then return end
    local here = transform.position(self.entity)
    local point = seen(self, here, body.yaw)
    if point then notice(self, point) end
    local attending = time.now() < self.until_time
    if attending then
      if self.sent then
        nav.stop(self.entity)
        self.sent = nil
      end
    else
      patrol(self, here)
    end
    component.set(self.entity, 'game_mind', { look = self.look, looking = attending, aware = attending })
  end,
})
