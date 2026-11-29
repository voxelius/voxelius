biomes.add("vox2_deep_ocean", {
  temperature = 8,
  humidity = 60,

  palette = {
    base = { name = "stone" },
    land_filler = { name = "gravel" },
    land_surface = { name = "gravel" },
    fluid = { name = "water", states = { level = "8", source = "true" } },
    shore_surface = { name = "gravel" },
    shore_filler = { name = "gravel" },
  },

  tints = {
    water = { 0.12, 0.30, 0.62 },
  },
})
