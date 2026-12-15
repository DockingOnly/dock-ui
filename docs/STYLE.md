# Dock UI style

One page so every surface (in-game ImGui, WPF launcher, anything later) looks like the same
product. The numbers are the defaults in `dock::Theme` (`include/dock/dock_ui.h`); the WPF
theme mirrors them. Units are pixels at 1080p.

## Surfaces

- **Glass**: smoked and see-through, so the game shows behind it. Body `#13161C` at 72%
  opacity (`surface`), lighter toward the top where it catches the light, with a faint bounce
  near the bottom.
- **Frost** (launchers): the card blurs the art behind it (28 px Gaussian) and the body
  thins to about 45-54% so that colour comes through. In game, until the SDK can blur, the
  denser 72% body stands in for it.
- **Rim**: a 1 px specular edge lit from the top left, fading down the sides. A fainter inner
  rim 1.5 px inside gives the edge thickness.
- **Lens line**: a 1 px highlight just inside the top edge, brightest left of centre.
- **Shadow**: a soft shadow offset 7 px down, fading out over 19 px, plus a tight contact
  shadow under the bottom edge. Both are drawn only outside the glass: under see-through glass a
  shadow would show through as a darker, offset copy of the shape. Glass inside glass has no
  shadow (`depth = 0`).
- **Scale**: the shadow, the rims and the lens line follow the UI scale (`dock::SetScale`) like
  the text, so a sheet drawn at 4K looks like the same sheet at 1080p.
- **Sheet**: a whole panel of text over the game (settings, achievements) is a card with a
  denser body, so text reads over a busy scene, and the accent tints it at half strength
  (`dock::DrawSheet`). Both sheets use it. The extra smoke sits under the body, never over it,
  so a sheet's rim and lens line are as bright as a card's.
- **No banding**: every soft gradient (body, rim, shadow, glow, glint, sheen, the progress
  ring's glow) blends per vertex, sampled finely enough that its curve shows no creases. Never
  build one from stacked flat layers, strips, rings or a wide flat stroke: at a few percent each,
  the steps between them show as contour lines, worst on dark glass.
- **Tint**: the accent (or the reward gold) washes about 22% into the body and the rim, and
  pools as a soft glow in the top-left corner.
- **Rounding**: 22 by default, capped at a capsule. Chips (key caps, rows, tabs) are capsules.

## Colour

| Token | Value | Use |
|---|---|---|
| accent | `#5CCCFF` (set per game) | pip, progress, selection |
| reward | `#FFC95C` | achievements, gamerscore |
| surface | `#13161C` @ 72% | glass body |
| raised | `#171B22` | solid fills on glass |
| hairline | white @ 8% | dividers |
| text | `#F2F5FA` | primary text |
| text_dim | `#A3ADBF` | secondary text |
| text_faint | `#858FA1` | timestamps, hints |

Only the accent changes per game. Do not add per-game colours elsewhere. In game it is set
once (`dock::SetTheme`); a launcher can switch it live as the selected game changes
(`DockTheme.SetAccent`), with a 0.35 s eased fade. The game follows the launcher: SetAccent
leaves the colour in `dock-theme.ini` next to the game, and `dock::SetTheme` takes it over the
game's own accent (`Theme::follow_launcher`), so the in-game panels match the launcher. Derived from it:

- **Accent glass**: the accent at the glass body's 72%, for the main button.
- **Accent text**: the accent, lifted toward white when it is too dark to read on glass.
  Captions and other accent-coloured text use it, never the raw accent.
- **On accent**: dark text on light accents, light text on dark ones (the check on a badge).

Both layers derive these the same way: `dock::AccentText` / `dock::OnAccent` in game,
`DockTheme` in launchers.
- **Accent glow**: the accent at about 19%, pooled in a tinted card's top-left corner.

## Type

Segoe UI on Windows; Inter (bundled) everywhere else. A game's own fonts folder wins over
both; failing all of them, an installed open family, then ImGui's default font.

| Role | Size | Weight |
|---|---|---|
| Body | 16 | Regular |
| Title | 18 | Semibold |
| Caption | 11.5 | Semibold, upper-case, tracked |
| Display | 28 | Bold |

Key prompts are written `{F7}` in text and drawn as glass key caps: the key's name in tracked
capitals on a chip 10 taller than a caption, rounded 7, with the arrow pairs drawn as
chevrons. Every hint uses the same cap (`dock::DrawKeyCap`), so a key looks the same in a
toast, a panel and the settings sheet.
Controller prompts are written `{pad:A}` and drawn as the connected controller shows them, in
the text colour only (no Xbox or PlayStation button colours): face buttons on round chips, with
the PlayStation shapes drawn as strokes; shoulders, triggers, sticks and menu buttons on capsules
(LB, L1, ZL; View, Options; Nintendo's − and + drawn on round chips). Never write a button's
letter as plain text in a hint; in a sentence use `PadButtonName` ("Press Triangle again").

## Motion

- Things arrive quickly and settle: ease-out cubic, or a soft spring of about 0.5 s with one
  small overshoot for glass arriving. Nothing bounces repeatedly.
- Things leave with ease-in, faster than they arrived.
- Every draw call takes an `alpha` so whole cards fade as one.
- Highlights: a single sheen sweep for rewards, and a soft glint under the pointer.

## Components

- **Toast**: top-centre stack. Caption + text, optional reward styling, and a shrinking timer
  line. Achievement unlocks add the icon, a gold ping and a sheen sweep.
- **Segmented control** (the sheets' tabs): a dim chip track 4 larger than the tabs all round,
  its edge on the content's padding; the selected tab is a bright chip washed 14% with the
  accent, gliding between tabs.
- **Sheets** share their measures: 32 padding, a 58 footer under a hairline, a 28 round close
  button 30 in from the top-right corner, 20 from the tabs to the list, and a 3 wide scroll thumb
  of white at 22%.
- **Achievements panel**: centred glass sheet. Progress ring, gamerscore, All / Unlocked /
  Locked segmented tabs, and rows with icon, badge, points and unlock date. Closes with F7, the
  close button, a click outside, or B / Back on a controller, fading out in 0.2 s. On a pad, LB / RB switch tabs,
  the sticks scroll (speed grows with tilt) and D-pad steps glide a row at a time; the footer
  hints follow whichever input was used last.
- **Settings sheet**: centred glass sheet, denser than a toast (text over the game's own text
  must read) with the accent only half-tinted. Product caption, a Display "Settings" title and
  one line saying changes save at once; section tabs as a segmented control whose thumb glides;
  rows as glass chips with an accent pip on the focused one, the value in a glass well between
  arrows (an arrow fades at its end of the list) and a dot per choice under it; "Next start"
  and "Set at launch" as faint captions after the label. The focused row's help sits under the
  rows. Footer: key hints for the input used last (arrow keys are drawn as chevrons) and
  Restore defaults, which turns gold and asks "Restore all?" before acting. Long sections
  scroll with a thin thumb; the sheet's top stays put and its height glides to the section.
  A risky display change shows "Keep? 14" on its row and a gold "Keep this setting?" footer
  with Put back and Keep (accent glass). Changes waiting for a restart say "Restart to apply"
  in gold on their row, and the subtitle turns gold to count them (with a "Restart now" link
  when the host can restart). Right after such a change the footer asks "Restart now to apply
  this change?" with Later and Restart now (accent glass), like the keep prompt.
- **Status card**: small capsule card (for example the FPS counter), Title value + captions.
  The frame counter is one: the rate in Title type with an FPS caption, then hairline-divided
  the frame time (dim) and a caption (accent "FG 120" for frame generation, gold "Paused").
  Running under target turns the rate gold and tints the glass with the reward colour. It
  crossfades with the performance window as the key cycles them.
- **Performance window**: a compact card in a corner (top left by default, 24 from the edges,
  260 wide, at a scale that grows with the square root of the screen height: 0.85 at 1080p,
  1.2 at 2160p, so it stays a small corner of a large display). One line on top: the frame rate in Title type with a small FPS caption, the frame
  time on the right ("Paused" in gold there when no frames come; the rate turns gold under 90%
  of the target). Frame generation, when on, is an accent-washed chip with the multiplier and
  the rate on screen. The graph sits in a short glass well: one bar per frame, newest on the
  right, accent fading down each bar, turning gold toward a missed frame, with a dashed guide
  at the target. Then three rows, the frame timing: range, 1% low, pacing. Below a hairline,
  the details row works like a drop-down's head: a "Details" caption with a chevron, and the
  key on the right ("More", or "Hide" when open). The key's next press drops the details open
  (eased out over 0.2 s, rows fading in as the card grows; folding is quicker): jitter, early
  and late shares, input latency, the rate on screen and the game's own lines. Rows are dim
  labels and values with hairlines between; a value that needs a look (high jitter, missed
  frames) turns gold. It fades in with a short slide from its edge and never takes input.
- **Paused card**: dimmed backdrop + tinted card with a caption, a Display title and a body line.
