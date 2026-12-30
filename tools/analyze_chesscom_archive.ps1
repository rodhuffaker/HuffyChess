param(
    [Parameter(Mandatory = $true)]
    [string]$Username,
    [Parameter(Mandatory = $true)]
    [string]$InputDirectory,
    [Parameter(Mandatory = $true)]
    [string]$OutputDirectory
)

$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null

$games = [System.Collections.Generic.List[object]]::new()
$files = Get-ChildItem -LiteralPath $InputDirectory -Filter '????-??.pgn' | Sort-Object Name
foreach ($file in $files) {
    $archive = Get-Content -LiteralPath $file.FullName -Raw | ConvertFrom-Json
    foreach ($game in $archive.games) {
        $isWhite = $game.white.username -ieq $Username
        $player = if ($isWhite) { $game.white } else { $game.black }
        $opponent = if ($isWhite) { $game.black } else { $game.white }
        $result = switch ([string]$game.pgn) {
            { $_ -match '\[Result "1-0"\]' } { if ($isWhite) { 'Win' } else { 'Loss' }; break }
            { $_ -match '\[Result "0-1"\]' } { if ($isWhite) { 'Loss' } else { 'Win' }; break }
            { $_ -match '\[Result "1/2-1/2"\]' } { 'Draw'; break }
            default { [string]$player.result }
        }
        $opening = ''
        if ($game.eco) {
            $opening = ([string]$game.eco).Split('/')[-1] -replace '-', ' '
        }
        $date = [datetimeoffset]::FromUnixTimeSeconds([int64]$game.end_time).DateTime
        $whiteMove = ''
        $blackMove = ''
        if ([string]$game.pgn -match '(?s)\n\s*1\.\s+([^\s{]+).*?1\.\.\.\s+([^\s{]+)') {
            $whiteMove = $Matches[1]
            $blackMove = $Matches[2]
        }
        $accuracy = $null
        if ($game.accuracies) {
            $accuracy = if ($isWhite) { [double]$game.accuracies.white } else { [double]$game.accuracies.black }
        }
        $games.Add([pscustomobject]@{
            Date = $date.ToString('yyyy-MM-dd')
            Year = $date.Year
            Month = $date.ToString('yyyy-MM')
            Link = [string]$game.url
            Color = if ($isWhite) { 'White' } else { 'Black' }
            Result = $result
            Rating = [int]$player.rating
            Opponent = [string]$opponent.username
            OpponentRating = [int]$opponent.rating
            OpponentFirstMove = if ($isWhite) { $blackMove } else { $whiteMove }
            PlayerReply = if ($isWhite) { $whiteMove } else { $blackMove }
            Accuracy = $accuracy
            OpponentAccuracy = if ($game.accuracies) { if ($isWhite) { [double]$game.accuracies.black } else { [double]$game.accuracies.white } } else { $null }
            TimeClass = [string]$game.time_class
            TimeControl = [string]$game.time_control
            ECO = [string]$game.eco
            Opening = $opening
            Termination = [string]$game.termination
        })
    }
}

$csvPath = Join-Path $OutputDirectory 'games.csv'
$games | Export-Csv -LiteralPath $csvPath -NoTypeInformation -Encoding UTF8

$scored = @($games | Where-Object { $null -ne $_.Accuracy })
$wins = @($games | Where-Object Result -eq 'Win').Count
$losses = @($games | Where-Object Result -eq 'Loss').Count
$draws = @($games | Where-Object Result -eq 'Draw').Count
$winRate = if ($games.Count) { [math]::Round(100 * ($wins + 0.5 * $draws) / $games.Count, 1) } else { 0 }
$avgAccuracy = if ($scored.Count) { [math]::Round(($scored | Measure-Object Accuracy -Average).Average, 2) } else { $null }

function Get-GroupRows([object[]]$items, [string]$property) {
    foreach ($group in ($items | Group-Object -Property $property | Sort-Object Name)) {
        $withAccuracy = @($group.Group | Where-Object { $null -ne $_.Accuracy })
        [pscustomobject]@{
            Name = if ([string]::IsNullOrWhiteSpace($group.Name)) { '(unknown)' } else { $group.Name }
            Games = $group.Count
            Wins = @($group.Group | Where-Object Result -eq 'Win').Count
            Losses = @($group.Group | Where-Object Result -eq 'Loss').Count
            Draws = @($group.Group | Where-Object Result -eq 'Draw').Count
            AvgAccuracy = if ($withAccuracy.Count) { [math]::Round(($withAccuracy | Measure-Object Accuracy -Average).Average, 2) } else { $null }
        }
    }
}

$byColor = Get-GroupRows $games 'Color'
$byTime = Get-GroupRows $games 'TimeClass'
$byYear = Get-GroupRows $games 'Year'
$byOpening = @($games | Where-Object { $_.Opening } | Group-Object Opening | ForEach-Object {
    $withAccuracy = @($_.Group | Where-Object { $null -ne $_.Accuracy })
    [pscustomobject]@{ Name = $_.Name; Games = $_.Count; Wins = @($_.Group | Where-Object Result -eq 'Win').Count; Losses = @($_.Group | Where-Object Result -eq 'Loss').Count; Draws = @($_.Group | Where-Object Result -eq 'Draw').Count; AvgAccuracy = if ($withAccuracy.Count) { [math]::Round(($withAccuracy | Measure-Object Accuracy -Average).Average, 2) } else { $null } }
} | Sort-Object Games -Descending)

function Format-Table([object[]]$rows) {
    if (-not $rows) { return '_No data._' }
    $lines = @('| Group | Games | W | L | D | Avg accuracy |', '|---|---:|---:|---:|---:|---:|')
    foreach ($row in $rows) { $lines += "| $($row.Name) | $($row.Games) | $($row.Wins) | $($row.Losses) | $($row.Draws) | $($row.AvgAccuracy) |" }
    return ($lines -join "`n")
}

$lowest = @($scored | Sort-Object Accuracy | Select-Object -First 25)
$lowestLines = @('| Date | Accuracy | Color | Result | Opponent | Time class | Link |', '|---|---:|---|---|---|---|---|')
foreach ($row in $lowest) { $lowestLines += "| $($row.Date) | $($row.Accuracy) | $($row.Color) | $($row.Result) | $($row.Opponent) | $($row.TimeClass) | [game]($($row.Link)) |" }

$report = @"
# Chess.com Analysis: $Username

Generated: $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss zzz')

## Coverage

- Games: **$($games.Count)**
- Date range: **$((($games | Sort-Object Date | Select-Object -First 1).Date))** to **$((($games | Sort-Object Date | Select-Object -Last 1).Date))**
- Scored games with Chess.com accuracy: **$($scored.Count)**
- Results: **$wins wins, $losses losses, $draws draws**
- Score rate: **$winRate%** (win = 1 point, draw = 0.5)
- Average player accuracy: **$avgAccuracy**

## By Color

$(Format-Table $byColor)

## By Time Class

$(Format-Table $byTime)

## By Year

$(Format-Table $byYear)

## Most Played Openings

$(Format-Table ($byOpening | Select-Object -First 25))

## Lowest Accuracy Games

$($lowestLines -join "`n")

Accuracy is Chess.com's supplied post-game metric, not an independent Stockfish re-analysis. The full normalized dataset is in `games.csv`; the raw monthly API responses and combined PGN are in the parent directory.
"@
Set-Content -LiteralPath (Join-Path $OutputDirectory 'report.md') -Value $report -Encoding UTF8

[pscustomobject]@{ Games = $games.Count; ScoredGames = $scored.Count; AverageAccuracy = $avgAccuracy; Csv = $csvPath; Report = (Join-Path $OutputDirectory 'report.md') }
