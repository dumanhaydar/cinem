# cinem : installation sur une carte SD (Windows, PowerShell).
#
#   .\install.ps1            cherche la carte nommee EOS_DIGITAL
#   .\install.ps1 -Card E:   carte indiquee a la main
#   .\install.ps1 -Yes       ne pas demander de confirmation
#   .\install.ps1 -Force     accepter un volume de plus de 256 Go
#
# Choix de la carte : sans lettre, le script cherche un volume dont l'etiquette
# commence par EOS_DIGITAL. Une seule trouvee : il la propose. Aucune ou
# plusieurs : il s'arrete. Il affiche la carte et sa taille, puis demande
# confirmation avant d'ecrire.
#
# Sauvegarde l'ancien autoexec.bin, copie le firmware et les polices, verifie
# la copie. Ne formate rien, ne touche ni aux videos ni aux reglages.
# Non teste sur une vraie machine Windows au moment de l'ecriture.

param([string]$Card = "", [switch]$Yes, [switch]$Force)

$ErrorActionPreference = "Stop"
$here = Split-Path -Parent $MyInvocation.MyCommand.Path

$src = $null
foreach ($d in @($here, (Join-Path $here ".."))) {
    if ((Test-Path (Join-Path $d "autoexec.bin")) -and (Test-Path (Join-Path $d "ML\fonts"))) {
        $src = (Resolve-Path $d).Path; break
    }
}
if (-not $src) { throw "autoexec.bin et ML\fonts introuvables a cote de ce script." }

if (-not $Card) {
    $vols = @(Get-Volume | Where-Object { $_.FileSystemLabel -like "EOS_DIGITAL*" -and $_.DriveLetter })
    if ($vols.Count -eq 0) { throw "Aucune carte EOS_DIGITAL trouvee. Donne sa lettre : .\install.ps1 -Card E:" }
    if ($vols.Count -gt 1) { throw "Plusieurs cartes trouvees. Donne sa lettre : .\install.ps1 -Card E:" }
    $Card = "$($vols[0].DriveLetter):"
}
$Card = $Card.TrimEnd("\")
if (-not (Test-Path "$Card\")) { throw "$Card n'est pas accessible." }
if ($Card -ieq $env:SystemDrive) { throw "$Card est le disque systeme, pas une carte SD." }

function Sum($p) { (Get-FileHash -Algorithm MD5 $p).Hash }

$new = Join-Path $src "autoexec.bin"
$old = "$Card\autoexec.bin"
$vol = Get-Volume -DriveLetter $Card.Substring(0,1) -ErrorAction SilentlyContinue
$sizeGb = if ($vol) { [int]($vol.Size / 1GB) } else { 0 }
if ($sizeGb -gt 256 -and -not $Force) { throw "$Card fait $sizeGb Go : trop grand pour une carte SD d'appareil photo. Si c'est bien la carte, relance avec -Force." }
Write-Host "Carte    : $Card ($sizeGb Go)"
Write-Host "Firmware : $new ($(Sum $new))"

$first = -not (Test-Path $old)
if (-not $Yes) {
    $answer = Read-Host "Installer cinem sur cette carte ? [o/N]"
    if ($answer -notmatch '^(o|oui|y|yes)$') { Write-Host "Annule, rien n'a ete ecrit."; exit 0 }
}
if (-not $first) {
    if ((Sum $old) -eq (Sum $new)) {
        Write-Host "Cette version est deja sur la carte."
    } else {
        New-Item -ItemType Directory -Force "$Card\CINEM_BACKUP" | Out-Null
        $bak = "$Card\CINEM_BACKUP\autoexec-$(Get-Date -Format yyyyMMdd-HHmmss).bin"
        Copy-Item $old $bak
        Write-Host "Ancien firmware sauvegarde : $bak"
    }
}

foreach ($d in @("ML\fonts", "ML\SETTINGS", "ML\LOGS")) { New-Item -ItemType Directory -Force "$Card\$d" | Out-Null }
Copy-Item (Join-Path $src "ML\fonts\*.rbf") "$Card\ML\fonts\" -Force
Copy-Item $new $old -Force
$fir = Join-Path $src "ML-SETUP.FIR"
if ((Test-Path $fir) -and -not (Test-Path "$Card\ML-SETUP.FIR")) { Copy-Item $fir "$Card\ML-SETUP.FIR" }

if ((Sum $old) -ne (Sum $new)) { throw "La copie ne correspond pas a l'original. Recommence." }
Write-Host "Copie verifiee. Ejecte la carte depuis Windows avant de la retirer."
Write-Host ""
if ($first) {
    Write-Host "Premiere installation sur cette carte :"
    Write-Host "  1. Appareil en firmware Canon 2.0.2, selecteur sur photo (pas sur A+)."
    Write-Host "  2. Menu Canon > onglet cle a molette > Firmware > mettre a jour."
    Write-Host "     Cela rend la carte et l'appareil amorcables. A faire une seule fois."
    Write-Host "  3. Eteins, mets le selecteur sur video, rallume."
} else {
    Write-Host "Mets la carte dans l'appareil, selecteur sur video, et allume."
}
