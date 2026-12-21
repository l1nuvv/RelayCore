param([Parameter(Mandatory)][string]$Executable)
$ErrorActionPreference = 'Stop'
$Executable = (Resolve-Path -LiteralPath $Executable).Path
$projectRoot = Split-Path -Parent $PSScriptRoot
$env:RELAYCORE_ASSET_ROOT = Join-Path (Split-Path -Parent $Executable) 'assets'
$fixture = Join-Path ([IO.Path]::GetTempPath()) ('relaycore-level-check-' + [guid]::NewGuid().ToString('N'))
[IO.Directory]::CreateDirectory($fixture) | Out-Null
function Assert-Check([bool]$Condition, [string]$Message) {
    if (-not $Condition) { throw $Message }
}
try {
    $map = Join-Path $projectRoot 'assets/levels/development_sandbox.toml'
    $report = (& $Executable $map) -join "`n" | ConvertFrom-Json
    Assert-Check ($LASTEXITCODE -eq 0 -and $report.valid) 'Valid sandbox must load without a display.'
    Assert-Check ($report.counts.enemies -eq 2 -and $report.counts.turrets -eq 5) 'Report must include prepared combat objects.'
    Assert-Check ($report.entities.Count -eq $report.counts.entities) 'Report omitted authored entities.'
    Assert-Check (@($report.entities | Where-Object { $_.source.line -gt 0 }).Count -eq $report.entities.Count) 'Report omitted source locations.'
    Assert-Check (@($report.bindings | Where-Object { $_.target -eq 'device_gate' -and $_.resolved_count -gt 0 }).Count -ge 1) 'Report omitted the resolved card reader link.'
    $entry = (& $Executable $map --entry arena) -join "`n" | ConvertFrom-Json
    Assert-Check ($LASTEXITCODE -eq 0 -and $entry.spawn[0] -eq 4 -and $entry.spawn[2] -eq 9) 'Named entry was not applied.'
    $invalidEntry = (& $Executable $map --entry missing) -join "`n" | ConvertFrom-Json
    Assert-Check ($LASTEXITCODE -eq 1 -and -not $invalidEntry.valid -and $invalidEntry.error -match 'missing level_entry') 'Missing entry needs a useful failure.'
    $sandbox = [IO.File]::ReadAllText($map)
    $spawnPattern = '(?m)(classname = "player_spawn"\r?\n)origin = \[0,0\.02,0\]'
    Assert-Check ([regex]::Matches($sandbox, $spawnPattern).Count -eq 1) 'Sandbox spawn fixture no longer matches.'
    $shifted = Join-Path $fixture 'sandbox spawn by wall.toml'
    [IO.File]::WriteAllText($shifted, [regex]::Replace($sandbox, $spawnPattern, '${1}origin = [0,0.02,6.25]'))
    $spawnError = (& $Executable $shifted) -join "`n" | ConvertFrom-Json
    Assert-Check ($LASTEXITCODE -eq 1 -and -not $spawnError.valid -and $spawnError.error -match 'player_spawn') 'A player start overlapping a solid must not validate.'
    Assert-Check ($spawnError.spawn[2] -eq 6.25 -and $spawnError.spawn_source.line -gt 0) 'The report must locate the authored player start.'
    Assert-Check ($spawnError.blocker.kind -eq 'solid' -and $spawnError.blocker.source.line -gt 0) 'The report must locate the authored wall.'
    Assert-Check ($spawnError.blocker.bounds.maxs[2] -lt $spawnError.spawn[2]) 'The fixture should catch a player box overlap even with the spawn centre outside the wall.'
    $namedControl = (& $Executable $shifted --entry arena) -join "`n" | ConvertFrom-Json
    Assert-Check ($LASTEXITCODE -eq 0 -and $namedControl.valid -and $namedControl.spawn[2] -eq 9) 'A selected safe entry must not validate the unused default spawn.'
    [IO.File]::WriteAllText($shifted, [regex]::Replace($sandbox, $spawnPattern, '${1}origin = [0,-0.0005,0]'))
    $floorControl = (& $Executable $shifted) -join "`n" | ConvertFrom-Json
    Assert-Check ($LASTEXITCODE -eq 0 -and $floorControl.valid) 'A floor contact inside the movement epsilon must remain valid.'
    $propMap = Join-Path $fixture 'sandbox spawn in prop.toml'
    $propSource = @'
[[entity]]
classname = 'player_spawn'
origin = [3,0.2,0]

[[entity]]
classname = 'prop_static'
origin = [3,0,0]
model = 'models/service_cylinder.rcmodel'
collision_mins = [-0.2,0,-0.2]
collision_maxs = [0.2,1,0.2]
collision_material = 'metal'
'@
    [IO.File]::WriteAllText($propMap, $propSource)
    $propError = (& $Executable $propMap) -join "`n" | ConvertFrom-Json
    Assert-Check ($LASTEXITCODE -eq 1 -and -not $propError.valid -and $propError.blocker.kind -eq 'prop_collider') 'A derived prop collider must also block a player start.'
    Assert-Check ($propError.blocker.entity_index -eq 1 -and $propError.blocker.source.line -gt 0) 'The report must identify the collision owner, not a derived solid index.'
    $invalid = Join-Path $fixture 'invalid.toml'
    [IO.File]::WriteAllText($invalid, "[[entity]]`nclassname = [")
    $parseError = (& $Executable $invalid) -join "`n" | ConvertFrom-Json
    Assert-Check ($LASTEXITCODE -eq 1 -and -not $parseError.valid -and $parseError.error) 'Invalid TOML must fail.'
    [IO.File]::WriteAllText($invalid, "[[entity]]`nclassname = 'render_light'`norigin = [0,2,0]`nrequired_target = 'missing_power'`n")
    $linkError = (& $Executable $invalid) -join "`n" | ConvertFrom-Json
    Assert-Check ($LASTEXITCODE -eq 1 -and -not $linkError.valid -and $linkError.error -match 'missing_power') 'Invalid activation link must fail.'
    [IO.File]::WriteAllText($invalid, "[[entity]]`nclassname = 'level_exit'`norigin = [0,0,0]`nsize = [2,2,2]`nnext_map = './absent.toml'`nnext_entry = 'entry'`n")
    $exitError = (& $Executable $invalid) -join "`n" | ConvertFrom-Json
    Assert-Check ($LASTEXITCODE -eq 1 -and -not $exitError.valid) 'Missing destination must fail before playing.'
    Assert-Check ($exitError.exit.entry -eq 'entry' -and $exitError.exit.source.line -eq 1) 'Missing destination needs authored exit context.'
    $destination = Join-Path $fixture 'valid destination.toml'
    [IO.File]::WriteAllText($destination, "[[entity]]`nclassname = 'level_entry'`ntargetname = 'arrival'`norigin = [8,0,0]`n")
    $routes = @'
[[entity]]
classname = 'level_exit'
origin = [-5,0,0]
size = [2,2,2]
next_map = './valid destination.toml'
next_entry = 'arrival'

[[entity]]
classname = 'level_exit'
origin = [5,0,0]
size = [2,2,2]
next_map = './valid destination.toml'
next_entry = 'bad_entry'
'@
    [IO.File]::WriteAllText($invalid, $routes)
    $exitError = (& $Executable $invalid) -join "`n" | ConvertFrom-Json
    Assert-Check ($LASTEXITCODE -eq 1 -and -not $exitError.valid -and $exitError.error -match 'missing level_entry') 'Invalid second exit must remain a failure.'
    Assert-Check ($exitError.exit.entry -eq 'bad_entry' -and $exitError.exit.entity_index -eq 1 -and $exitError.exit.source.line -eq 8) 'Report must identify the actual failing exit.'
    Assert-Check ((Split-Path -Leaf $exitError.exit.map) -eq 'invalid.toml' -and (Split-Path -Leaf $exitError.exit.destination) -eq 'valid destination.toml') 'Report must identify both linked maps.'
    Write-Host 'level_check_tests: passed'
} finally {
    $resolvedFixture = [IO.Path]::GetFullPath($fixture)
    $fixtureParent = [IO.Path]::GetDirectoryName($resolvedFixture)
    if ([IO.Path]::GetRelativePath([IO.Path]::GetTempPath(), $fixtureParent) -ne '.') { throw 'Unsafe fixture cleanup path.' }
    Remove-Item -LiteralPath $resolvedFixture -Recurse -Force
}
