[CmdletBinding()]
param(
    [string]$Username = 'hotrod5150',
    [string]$ChessRoot = 'C:\Chess\chesscom',
    [string]$EnginePath = 'C:\Chess\external\stockfish\stockfish\stockfish-windows-x86-64.exe',
    [int]$Depth = 5,
    [int]$MaxGames = 0,
    [switch]$CatalogOnly
)

$ErrorActionPreference = 'Stop'
$accountRoot = Join-Path $ChessRoot $Username
$pgnPath = Join-Path $accountRoot 'all-games.pgn'
$reviewRoot = Join-Path $accountRoot 'engine-review'
$catalogRoot = Join-Path $accountRoot 'engine-catalog'
$reviewScript = Join-Path $PSScriptRoot 'stockfish_archive_review.py'
$catalogScript = Join-Path $PSScriptRoot 'catalog_stockfish_review.py'

foreach ($path in @($pgnPath, $EnginePath, $reviewScript, $catalogScript)) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
        throw "Required file not found: $path"
    }
}

if (-not $CatalogOnly) {
    $reviewArgs = @(
        $reviewScript,
        '--pgn', $pgnPath,
        '--engine', $EnginePath,
        '--output', $reviewRoot,
        '--username', $Username,
        '--depth', $Depth
    )
    if ($MaxGames -gt 0) { $reviewArgs += @('--max-games', $MaxGames) }
    & python @reviewArgs
    if ($LASTEXITCODE -ne 0) { throw "Stockfish review failed with exit code $LASTEXITCODE" }
}

& python $catalogScript --pgn $pgnPath --engine-review $reviewRoot --output $catalogRoot --username $Username
if ($LASTEXITCODE -ne 0) { throw "Catalog generation failed with exit code $LASTEXITCODE" }

Write-Output "Report: $($catalogRoot)\report.md"
Write-Output "Catalog: $($catalogRoot)\catalog.csv"
