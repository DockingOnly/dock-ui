// Hands the SDK's overlay backdrop blur to Dock UI's glass (dock::SetBackdrop), when the SDK has
// it: the presenter part comes from patches/rexglue/0031-overlay-backdrop-blur.patch. Without the
// patch the glass draws as before. Call at the start of each dialog's OnDraw.

#pragma once

#include <imgui.h>
#include <rex/ui/immediate_drawer.h>

#include <dock/dock_ui.h>

namespace dock {

inline void UseBackdrop(rex::ui::ImmediateDrawer* immediate) {
#if defined(REX_UI_HAS_BACKDROP_BLUR)
  if (immediate) {
    SetBackdrop(reinterpret_cast<ImTextureID>(immediate->backdrop_texture()),
                immediate->backdrop_available());
    return;
  }
#else
  (void)immediate;
#endif
  SetBackdrop(ImTextureID{}, false);
}

}  // namespace dock
