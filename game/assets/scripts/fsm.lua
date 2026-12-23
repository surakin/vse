-- A small state machine for a behaviour. A state is a function of the instance (and whatever it is stepped with)
-- that returns the name of the state to go to, or nothing to stay.
local fsm = {}

-- Enters `state`; `on_enter[state]`, if given, runs once.
function fsm.go(self, state, on_enter)
  self.state = state
  self.entered = time.now()
  local enter = on_enter and on_enter[state]
  if enter then enter(self) end
end

-- The seconds spent in the state.
function fsm.elapsed(self)
  return time.now() - self.entered
end

function fsm.step(self, states, on_enter, with)
  local next_state = states[self.state](self, with)
  if next_state and next_state ~= self.state then fsm.go(self, next_state, on_enter) end
end

return fsm
