param(
    [Parameter(Mandatory)][string]$ProjectRoot,
    [Parameter(Mandatory)][string]$BuildRoot,
    [Parameter(Mandatory)][string]$RuntimeAssets,
    [string]$CMake = 'cmake'
)
$ErrorActionPreference = 'Stop'
$manifest = Join-Path $BuildRoot 'generated/runtime-models.txt'
if (-not (Test-Path -LiteralPath $manifest -PathType Leaf)) {
    throw "Missing compiled model manifest: $manifest. Rebuild the game."
}
$runtimePaths = @(Get-Content -LiteralPath $manifest)
if ($runtimePaths.Count -eq 0 -or @($runtimePaths | Sort-Object -Unique).Count -ne $runtimePaths.Count) {
    throw 'Invalid compiled model manifest. Rebuild the game.'
}
$importerHash = (Get-FileHash -LiteralPath (Join-Path $BuildRoot 'relaycore_model_import.exe')).Hash
$compilerHash = (Get-FileHash -LiteralPath (Join-Path $ProjectRoot 'cmake/compile_model_asset.cmake')).Hash
$declarations = @{}
$declarationReport = [IO.Path]::GetTempFileName()
try {
    # Query the authored rules, not the build tree: its declarations may predate the last edit.
    & $CMake "-DRELAYCORE_MODEL_DECLARATIONS_REPORT=$declarationReport" -P (Join-Path $ProjectRoot 'cmake/RelayCoreModelAssets.cmake')
    if ($LASTEXITCODE -ne 0) { throw 'Could not read the authored model declarations.' }
    foreach ($line in (Get-Content -LiteralPath $declarationReport)) {
        if ($line -notmatch '^(models/[a-zA-Z0-9_-]+\.rcmodel)=([a-fA-F0-9]{64})$' -or $declarations.ContainsKey($Matches[1])) {
            throw "Invalid authored model declaration: $line"
        }
        $declarations[$Matches[1]] = $Matches[2]
    }
} finally {
    Remove-Item -LiteralPath $declarationReport
}
if ($runtimePaths.Count -ne $declarations.Count) { throw 'Compiled model manifest is stale or differs. Rebuild the game.' }
foreach ($relative in $runtimePaths) {
    if ($relative -notmatch '^models/[a-zA-Z0-9_-]+\.rcmodel$') {
        throw "Invalid compiled model path: $relative"
    }
    if (-not $declarations.ContainsKey($relative)) {
        throw "Compiled model manifest is stale or differs: $relative. Rebuild the game."
    }
    $receiptPath = Join-Path $BuildRoot "generated/model-receipts/$relative.json"
    $receipt = Get-Content -LiteralPath $receiptPath -Raw | ConvertFrom-Json
    $expectedSource = 'content/' + [IO.Path]::ChangeExtension($relative, '.glb')
    if ($receipt.version -ne 1 -or $receipt.source -cne $expectedSource) {
        throw "Invalid model receipt: $receiptPath"
    }
    $sourceHash = (Get-FileHash -LiteralPath (Join-Path $ProjectRoot $receipt.source)).Hash
    $productHash = (Get-FileHash -LiteralPath (Join-Path $BuildRoot "generated/model-assets/$relative")).Hash
    $stagedHash = (Get-FileHash -LiteralPath (Join-Path $RuntimeAssets $relative)).Hash
    if ($sourceHash -ne $receipt.source_sha256 -or $importerHash -ne $receipt.importer_sha256 -or
        $compilerHash -ne $receipt.compiler_sha256 -or $declarations[$relative] -ne $receipt.declaration_sha256 -or
        $productHash -ne $receipt.product_sha256 -or $stagedHash -ne $productHash) {
        throw "Compiled model is stale or differs: $relative. Rebuild the game."
    }
}
$runtimePaths
