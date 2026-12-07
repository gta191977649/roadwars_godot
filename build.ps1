# Build the size-optimized standalone game; launch only with --run.
# .\build.ps1 --config Debug
# .\build.ps1 --release
# .\build.ps1 --release --rebuild-template --jobs 8
# Deployment: bin/Debug or bin/Release contains the EXE and DLL only.
param([Parameter(ValueFromRemainingArguments=$true)][string[]]$CliArgs)
$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath $PSScriptRoot
try {
    $RebuildTemplate = $CliArgs -contains '--rebuild-template'
    $BuildArgs = @($CliArgs | Where-Object { $_ -and $_ -ne '--rebuild-template' })
    $GameBuild = -not ($BuildArgs | Where-Object { $_ -in @('deps', 'core', 'test', '--help', '-h') })
    if ($GameBuild) {
        $DependencyLock = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'scripts/dependencies.lock.json') -Raw | ConvertFrom-Json
        $TemplateDirectory = Join-Path $PSScriptRoot ("build/tools/export_templates-size/" + $DependencyLock.godot_version + '.stable')
        $TemplateBinary = Join-Path $TemplateDirectory 'windows_release_x86_64.exe'
        $TemplateMetadata = Join-Path $TemplateDirectory 'roadwars_template.json'
        $Profile = Join-Path $PSScriptRoot 'platform/godot/template_size.py'
        $TemplateCurrent = $false
        if ((Test-Path -LiteralPath $TemplateBinary) -and (Test-Path -LiteralPath $TemplateMetadata)) {
            try {
                $Metadata = Get-Content -LiteralPath $TemplateMetadata -Raw | ConvertFrom-Json
                $ProfileHash = (Get-FileHash -LiteralPath $Profile -Algorithm SHA256).Hash.ToLowerInvariant()
                $BinaryHash = (Get-FileHash -LiteralPath $TemplateBinary -Algorithm SHA256).Hash.ToLowerInvariant()
                $EnginePatchHash = (Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'scripts/godot_engine_patch.py') -Algorithm SHA256).Hash.ToLowerInvariant()
                $TemplateCurrent = ($Metadata.engine_commit -eq $DependencyLock.godot_engine_commit -and
                                    $Metadata.engine_patch_sha256 -eq $EnginePatchHash -and
                                    $Metadata.profile_sha256 -eq $ProfileHash -and
                                    $Metadata.template_sha256 -eq $BinaryHash)
            } catch {
                $TemplateCurrent = $false
            }
        }
        if ($RebuildTemplate -or -not $TemplateCurrent) {
            $TemplateArgs = @()
            for ($ArgumentIndex = 0; $ArgumentIndex -lt $BuildArgs.Count; $ArgumentIndex++) {
                if ($BuildArgs[$ArgumentIndex] -eq '--jobs' -and $ArgumentIndex + 1 -lt $BuildArgs.Count) {
                    $TemplateArgs = @('--jobs', $BuildArgs[$ArgumentIndex + 1])
                } elseif ($BuildArgs[$ArgumentIndex] -like '--jobs=*') {
                    $TemplateArgs = @('--jobs', $BuildArgs[$ArgumentIndex].Substring(7))
                }
            }
            Write-Host 'Building the size-optimized Godot export template...'
            & python (Join-Path $PSScriptRoot 'scripts/build_template.py') @TemplateArgs
            if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        }
    }
    & python (Join-Path $PSScriptRoot 'scripts/build.py') @BuildArgs
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
} finally {
    Pop-Location
}
