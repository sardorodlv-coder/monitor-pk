# PawnIO с официального GitHub: сверка SHA-256 и подписи
[Console]::OutputEncoding=[Text.Encoding]::UTF8
$ProgressPreference='SilentlyContinue'
$d=Join-Path (Split-Path (Split-Path $MyInvocation.MyCommand.Path)) 'third_party'
New-Item -ItemType Directory -Force $d | Out-Null
$f=@(
 @('PawnIO_setup.exe','https://github.com/namazso/PawnIO.Setup/releases/download/2.2.0/PawnIO_setup.exe','1f519a22e47187f70a1379a48ca604981c4fcf694f4e65b734aaa74a9fba3032'),
 @('modules.zip','https://github.com/namazso/PawnIO.Modules/releases/download/0.2.12/release_0_2_12.zip','09698897ce19b92f1043a2e322cfcf0b1fe823e0b576971b178a65244fb0af9d'))
foreach($x in $f){ $p=Join-Path $d $x[0]; Invoke-WebRequest $x[1] -OutFile $p -UseBasicParsing
 $h=(Get-FileHash $p -Algorithm SHA256).Hash.ToLower(); "$($x[0]) sha256 ok=$($h -eq $x[2])"; if($h -ne $x[2]){ Remove-Item $p; throw 'hash' } }
$s=Get-AuthenticodeSignature (Join-Path $d 'PawnIO_setup.exe'); "sign: $($s.Status) | $($s.SignerCertificate.Subject)"
Expand-Archive (Join-Path $d 'modules.zip') (Join-Path $d 'modules') -Force
Get-ChildItem (Join-Path $d 'modules') -Recurse -File | ? Name -match 'Intel|LICENSE|COPY|README' | % { "$($_.FullName.Substring($d.Length)) $($_.Length)" }
