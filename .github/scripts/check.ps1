param([string]$Path, [switch]$Final)
$ErrorActionPreference = 'Stop'
$file = Get-Item -LiteralPath $Path
$v = $file.VersionInfo
if ($v.ProductName -cne 'Clipfin' -or $v.OriginalFilename -cne 'Clipfin.exe' -or
    $v.ProductVersion -cne $env:VERSION -or $v.FileVersion -cne $env:VERSION -or
    "$($v.FileMajorPart).$($v.FileMinorPart).$($v.FileBuildPart)" -ne $env:VERSION) {
    throw 'Check version and product metadata in app.rc'
}
$sig = Get-AuthenticodeSignature -LiteralPath $file.FullName
if ($Final -and $env:SIGN -eq 'true') {
    if ($sig.Status -ne 'Valid' -or $sig.SignerCertificate.Subject -notmatch '(^|, )O="?SignPath Foundation"?(,|$)' -or !$sig.TimeStamperCertificate) {
        throw 'Expected a valid timestamped SignPath Foundation signature'
    }
} elseif ($sig.Status -ne 'NotSigned') { throw 'Expected an unsigned input' }
Write-Output "Verified Clipfin $env:VERSION ($($sig.Status))"
