--[[----------------------------------------------------------------------------
Face Blur on Export: a free Lightroom Classic plug-in by the SightRadar team.
Finds faces in exported photos and blurs, pixelates or covers them, on this
computer. MIT licence.
------------------------------------------------------------------------------]]

return {
  LrSdkVersion = 10.0,
  LrSdkMinimumVersion = 6.0,
  LrToolkitIdentifier = "com.sightradar.lightroom.faceblur",
  LrPluginName = "Face Blur on Export",
  LrPluginInfoUrl = "https://sightradar.com/tools/lightroom-face-blur-plugin?utm_source=tool&utm_medium=lightroom-face-blur-plugin",
  LrPluginInfoProvider = "PluginInfoProvider.lua",

  LrExportFilterProvider = {
    title = "Face Blur",
    file = "FaceBlurFilterProvider.lua",
    id = "com.sightradar.faceblur.filter",
  },

  LrLibraryMenuItems = {
    {
      title = "Face Blur: preview faces in selected photos…",
      file = "PreviewFaces.lua",
      enabledWhen = "photosSelected",
    },
  },
  LrExportMenuItems = {
    {
      title = "Face Blur: preview faces in selected photos…",
      file = "PreviewFaces.lua",
      enabledWhen = "photosSelected",
    },
  },

  VERSION = { major = 1, minor = 1, revision = 0, build = 1 },
}
