entities.add("player", {
  head = { 0, 1.62, 0 },
  collision = { width = 0.6, height = 1.8, step_height = 0.5 },
  move_mode = { value = "WALK" },
  player = {},
  transform = {},
  velocity = {},

  appearance = { skin = "player_default" },
  animation = { locomotion = "auto" },
})

entities.set_player("player")
