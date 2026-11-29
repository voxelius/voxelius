biomes.add("vox2_ocean", {
  temperature = 15,
  humidity = 60,

  palette = {
    base = { name = "stone" },
    land_filler = { name = "gravel" },
    land_surface = { name = "sand" },
    fluid = { name = "water", states = { level = "8", source = "true" } },
    shore_surface = { name = "sand" },
    shore_filler = { name = "sand" },
  },

  tints = {
    water = { 0.20, 0.45, 0.75 },
  },
})
