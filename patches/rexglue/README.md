# ReXGlue patches for Dock UI

Dock UI works on a stock ReXGlue SDK. This patch adds what the in-game glass needs to frost what
is behind it. It is numbered to follow on from the game ports' series (3on3NHL-recomp `0001`-
`0015`, nbajam-recomp `0016`-`0030`) and applies after them:

```
cd rexglue-sdk
git apply <path-to-dock-ui>/patches/rexglue/0031-overlay-backdrop-blur.patch
cmake --build out/build/win-amd64 --target install
```

Rebuild the game afterwards: the patch changes SDK headers that Dock UI checks for.

| Patch | Without it | What it does |
|---|---|---|
| `0031-overlay-backdrop-blur.patch` | The in-game glass (achievements panel, toasts) is smoked but can't blur the game behind it, so busy scenes show through sharp, and the glass has to stay dark to keep text readable. | When the overlay draws with `ImmediateDrawer::backdrop_texture()`, the D3D12 presenter renders a blurred copy of the guest output in the next frames, before the UI: the frame where it sits in the window (letterbox included) downsampled to 360 lines, then a separable Gaussian (sigma 8 texels, 24 px at 1080p, scaling with the window). UI samples it at screen position over screen size. It only runs in frames after one that used it, so it costs nothing while no glass is up; at 4K it is three draws into two 640x360 textures. Defines `REX_UI_HAS_BACKDROP_BLUR`, which Dock UI uses to turn the frost on. The Vulkan presenter doesn't make the blur yet: draws with the texture are skipped there and the glass stays as before. Shader source: `src/ui/shaders/d3d12_overlay_backdrop.hlsl` (bytecode built with the Windows SDK's `fxc`, commands in the file). |
