# Windows twin of scripts/regen.sh: regenerate everything derived from the XBE
# -- analysis, the per-function asm split (decomp\) and the lifted C
# (src\recomp\gen\). Neither output is in git (both are the game's code), so
# run this after cloning and whenever an override is added to
# src\ssxot_overrides.c (it excludes those bodies).
#
#   powershell -ExecutionPolicy Bypass -File scripts\regen.ps1          # all steps
#   powershell -ExecutionPolicy Bypass -File scripts\regen.ps1 lift     # only the C lift
#
# Reads game\default.xbe, a real file: the analysis JSON is written beside it,
# so game\ must never be a link to a backup.
param([string]$Step = "all")
# Native tools write progress to stderr, which "Stop" would turn into a
# fatal error under Windows PowerShell 5.1: exit codes are checked instead.
$ErrorActionPreference = "Continue"
$here = Split-Path -Parent $PSScriptRoot
$tk = Join-Path (Split-Path -Parent $here) "xboxrecomp-ssxot"
$py = Join-Path $tk ".venv\Scripts\python.exe"
if (-not (Test-Path $py)) { throw "no toolkit venv: run scripts\setup.ps1 first" }
$game = Join-Path $here "game"
$xbe = Join-Path $game "default.xbe"
if (-not (Test-Path $xbe)) { throw "game\default.xbe not found: put your own rip (default.xbe and data\) in game\" }
foreach ($p in @($game, $xbe)) {
    # LinkType, not the ReparsePoint attribute: folders in OneDrive have that one too.
    if ((Get-Item -Force $p).LinkType -in "SymbolicLink", "Junction") {
        throw "$p is a link: it must be a real copy, since the analysis is written beside it"
    }
}
$analysis = Join-Path $game "default_analysis.json"
# DOLBY is DSP56300 microcode for the audio chip, not x86: never disassemble it.
$sections = @("--text-only", "--extra-sections", "D3D,D3DX,XGRPH,DSOUND,XPP")
# Entry points only reached through function pointers, measured at runtime.
$seeds = @("--seed-functions", (Join-Path $here "analysis\icall_seeds.json"))
$gen = Join-Path $here "src\recomp\gen"
# The sources are UTF-8; Python on Windows would read them in the ANSI code page.
$env:PYTHONUTF8 = "1"
function Py { & $py @args; if ($LASTEXITCODE) { throw "python $($args[0..1] -join ' ') failed" } }

# Only the NTSC-U build has its code at the addresses the overrides use.
Py -I (Join-Path $here "tools\check_xbe.py") $xbe

Push-Location $tk
try {
    if ($Step -eq "all") {
        Py -m tools.xbe_parser $xbe --json $analysis | Out-Null
        Py -m tools.disasm $xbe @sections @seeds
        Py -m tools.func_id $xbe
        Py -m tools.abi_analysis $xbe
        # tools.split ignores names in functions.json; split_named.py does not.
        Py (Join-Path $here "tools\split_named.py") --xboxrecomp $tk $xbe --out (Join-Path $here "decomp") @sections @seeds
    }
    Py -m tools.recomp $xbe --all --split 250 --game-name "SSX On Tour" `
        --gen-dir $gen `
        --exclude-manual (Join-Path $here "src\ssxot_overrides.c")
    # cmd's python gets no wildcard expansion: pass the files themselves.
    Py (Join-Path $here "tools\explicit_stores.py") @(Get-ChildItem (Join-Path $gen "*.c") | ForEach-Object { $_.FullName })
} finally { Pop-Location }
"regen done ($Step)"
