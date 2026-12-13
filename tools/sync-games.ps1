# Moves every game's Dock UI submodule to Dock UI's current main, so each recomp builds with
# the latest Dock UI. Run from anywhere; tools/hooks/post-commit runs it after each commit here.
#
#   tools/sync-games.ps1            move the games' checkouts (commit nothing)
#   tools/sync-games.ps1 -Commit    also commit the new pointer in each game, on its own branch
#   tools/sync-games.ps1 -Games D:\a,D:\b   only these games
#
# A game is any folder next to this repo with a thirdparty/dock-ui checkout, so a new recomp
# joins by adding the submodule (README, "Adding it to a game"). The commits come from this
# repo directly, so a game picks them up before they're pushed.
param(
  [string[]]$Games,
  [switch]$Commit,
  [switch]$Quiet
)
$ErrorActionPreference = 'Stop'
# Run from a git hook, GIT_DIR and friends point at this repo; every git call below names its own.
foreach ($v in 'GIT_DIR','GIT_INDEX_FILE','GIT_WORK_TREE','GIT_PREFIX','GIT_OBJECT_DIRECTORY','GIT_COMMON_DIR') {
  Remove-Item "Env:$v" -ErrorAction SilentlyContinue
}
$dock = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path

function Say($text, $color = 'Gray') { if (-not $Quiet -or $color -eq 'Yellow') { Write-Host $text -ForegroundColor $color } }

$tip = (git -C $dock rev-parse main).Trim()
$short = (git -C $dock log -1 --format='%h %s' main).Trim()
if (git -C $dock status --porcelain --untracked-files=no) {
  Say "Dock UI has uncommitted changes; the games get main as committed ($short)." 'Yellow'
}

if (-not $Games) {
  $Games = Get-ChildItem (Split-Path $dock) -Directory |
    Where-Object { $_.FullName -ne $dock -and (Test-Path (Join-Path $_.FullName 'thirdparty/dock-ui/.git')) } |
    ForEach-Object FullName
}

foreach ($game in $Games) {
  $name = Split-Path $game -Leaf
  $sub = Join-Path $game 'thirdparty/dock-ui'
  if (-not (Test-Path (Join-Path $sub '.git'))) { Say "${name}: no thirdparty/dock-ui checkout, skipped." 'Yellow'; continue }
  if (git -C $sub status --porcelain) { Say "${name}: its Dock UI checkout has local changes, left alone." 'Yellow'; continue }

  $old = (git -C $sub rev-parse HEAD).Trim()
  if ($old -ne $tip) {
    git -C $sub fetch --quiet $dock main
    git -C $sub checkout --quiet --detach $tip
    Say "${name}: Dock UI $($old.Substring(0,7)) -> $short" 'Green'
  } else {
    Say "${name}: already on $short"
  }

  if ($Commit) {
    # Commit only the pointer, and only where the game already tracks the submodule (a new,
    # uncommitted submodule belongs with its .gitmodules in the game's own commit).
    if (-not (git -C $game ls-tree HEAD thirdparty/dock-ui)) { Say "${name}: submodule not committed in the game yet; pointer left uncommitted." 'Yellow'; continue }
    git -C $game diff --quiet HEAD -- thirdparty/dock-ui
    if ($LASTEXITCODE -eq 0) { continue }
    git -C $game commit --quiet -m "Dock UI: $short" -- thirdparty/dock-ui
    Say "${name}: committed the pointer on $((git -C $game branch --show-current).Trim())" 'Green'
  }
}
