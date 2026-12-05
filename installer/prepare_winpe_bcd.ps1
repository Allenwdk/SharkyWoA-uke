param(
    [Parameter(Mandatory)][string]$Source,
    [Parameter(Mandatory)][string]$Output
)

$ErrorActionPreference = "Stop"
if (Test-Path -LiteralPath $Output) {
    throw "Choose a new output path."
}
Copy-Item -LiteralPath $Source -Destination $Output
try {
    & bcdedit.exe /store $Output /set "{default}" testsigning on
    if ($LASTEXITCODE -ne 0) { throw "BCDEdit could not configure WinPE test signing." }
} catch {
    Remove-Item -LiteralPath $Output
    throw
}
