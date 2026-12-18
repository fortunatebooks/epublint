# Run from a Windows SDK developer prompt with a trusted signing certificate.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidatePattern('^[A-Fa-f0-9]{40}$')][string] $Thumbprint,
    [Parameter(Mandatory)][ValidatePattern('^https?://')][string] $TimestampUrl,
    [string] $Stage = 'stage'
)
$ErrorActionPreference = 'Stop'
$Tool = (Get-Command signtool.exe -CommandType Application -ErrorAction Stop).Source
$Certificate = Get-Item -LiteralPath "Cert:\CurrentUser\My\$Thumbprint" -ErrorAction Stop
if (-not $Certificate.HasPrivateKey -or $Certificate.NotAfter -le (Get-Date)) {
    throw "Select an unexpired signing certificate with its private key."
}
foreach ($Name in 'epublint.exe', 'epublint.dll') {
    $File = (Get-Item -LiteralPath (Join-Path $Stage "bin\$Name")).FullName
    & $Tool sign /sha1 $Thumbprint /fd SHA256 /tr $TimestampUrl /td SHA256 $File
    if ($LASTEXITCODE -ne 0) { throw "Could not sign $Name." }
    & $Tool verify /pa /all /tw $File
    if ($LASTEXITCODE -ne 0) { throw "Could not verify the signature on $Name." }
    $Signature = Get-AuthenticodeSignature -LiteralPath $File
    if ($Signature.Status -ne 'Valid' -or $Signature.SignerCertificate.Thumbprint -ne $Thumbprint) {
        throw "Unexpected signer or signature on $Name."
    }
}
