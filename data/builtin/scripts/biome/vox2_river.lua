biomes.add("vox2_river", {
  temperature = 15,
  humidity = 50,

  palette = {
    base = { name = "stone" },
    land_filler = { name = "sand" },
    land_surface = { name = "sand" },
    fluid = { name = "water", states = { level = "8", source = "true" } },
    shore_surface = { name = "sand" },
    shore_filler = { name = "sand" },
  },

  tints = {
    water = { 0.22, 0.48, 0.78 },
  },
})
