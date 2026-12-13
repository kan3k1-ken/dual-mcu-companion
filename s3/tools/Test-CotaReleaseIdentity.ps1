[CmdletBinding()]
param([string]$OutputRoot)
$ErrorActionPreference='Stop'
if(-not $OutputRoot){$OutputRoot=Join-Path $PSScriptRoot ('../../artifacts/s3/s3-cota-remote-relay-20261025/identity-tests-'+[DateTime]::UtcNow.ToString('yyyyMMddHHmmssfff'))}
$OutputRoot=[IO.Path]::GetFullPath($OutputRoot)
if(Test-Path -LiteralPath $OutputRoot){throw 'Unique test output required'}
New-Item -ItemType Directory -Path $OutputRoot|Out-Null
$repo=Join-Path $OutputRoot repo
$snapshot=Join-Path $repo '.pio/cota-release-source-identity-test'
New-Item -ItemType Directory -Path $snapshot -Force|Out-Null
& git -C $repo init --quiet
if($LASTEXITCODE){throw 'Fixture init failed'}
[IO.File]::WriteAllText((Join-Path $repo '.gitignore'),'.pio/'+[Environment]::NewLine)
[IO.File]::WriteAllText((Join-Path $repo 'source.txt'),'clean')
& git -C $repo add -- .gitignore source.txt
& git -C $repo -c user.name=IdentityTest -c user.email=identity-test@localhost commit --quiet -m fixture
if($LASTEXITCODE){throw 'Fixture commit failed'}
$commit=(& git -C $repo rev-parse HEAD).Trim()
& git -C $repo tag baseline2
& git -C $repo tag candidate3
$module=(Join-Path $PSScriptRoot 'cmake/project_version.cmake').Replace([char]92,'/')
$script=Join-Path $OutputRoot identity.cmake
$body='set(COMPANION_S3_REPOSITORY "'+$snapshot.Replace([char]92,'/')+'")'+[Environment]::NewLine+'include("'+$module+'")'+[Environment]::NewLine+'message(STATUS "ACTUAL_VERSION=@{PROJECT_VER}")'+[Environment]::NewLine
[IO.File]::WriteAllText($script,$body.Replace('@',[string][char]36))
$names=@('COMPANION_S3_RELEASE_VERSION','COMPANION_S3_RELEASE_COMMIT','COMPANION_S3_RELEASE_COUNTER')
$old=@{};foreach($name in $names){$old[$name]=[Environment]::GetEnvironmentVariable($name)}
$script:cases=0
function Check([bool]$Success,[string]$Expected){
 $result=(& cmake -P $script 2>&1|Out-String);$rc=$LASTEXITCODE
 if(($Success -and ($rc -ne 0 -or -not $result.Contains($Expected))) -or (-not $Success -and $rc -eq 0)){throw "Unexpected identity result: $result"}
 $script:cases++
}
try{
 $env:COMPANION_S3_RELEASE_COMMIT=$commit
 $env:COMPANION_S3_RELEASE_COUNTER='2'
 $env:COMPANION_S3_RELEASE_VERSION='s3-cota-c2-g'+$commit.Substring(0,12)
 Check $true $env:COMPANION_S3_RELEASE_VERSION
 $env:COMPANION_S3_RELEASE_COUNTER='3';$env:COMPANION_S3_RELEASE_VERSION='s3-cota-c3-g'+$commit.Substring(0,12)
 Check $true $env:COMPANION_S3_RELEASE_VERSION
 $env:COMPANION_S3_RELEASE_VERSION='s3-cota-c2-g'+$commit.Substring(0,12);Check $false ''
 $env:COMPANION_S3_RELEASE_COUNTER='2';$env:COMPANION_S3_RELEASE_COMMIT='0000000000000000000000000000000000000000';Check $false ''
 $env:COMPANION_S3_RELEASE_COMMIT=$commit;$env:COMPANION_S3_RELEASE_COUNTER='0';Check $false ''
 $env:COMPANION_S3_RELEASE_COUNTER='2'
 [IO.File]::WriteAllText((Join-Path $repo 'source.txt'),'modified');Check $false ''
 & git -C $repo add -- source.txt;Check $false ''
 [IO.File]::WriteAllText((Join-Path $repo 'source.txt'),'clean');& git -C $repo add -- source.txt
 [IO.File]::WriteAllText((Join-Path $repo 'extra.txt'),'untracked');Check $false ''
 Move-Item -LiteralPath (Join-Path $repo 'extra.txt') -Destination (Join-Path $OutputRoot 'extra.txt')
 [IO.File]::WriteAllText((Join-Path $snapshot '.git'),'masked');Check $false ''
 Move-Item -LiteralPath (Join-Path $snapshot '.git') -Destination (Join-Path $OutputRoot 'masked.git')
 Check $true $env:COMPANION_S3_RELEASE_VERSION
 $env:COMPANION_S3_RELEASE_VERSION=$null;$env:COMPANION_S3_RELEASE_COMMIT=$null;$env:COMPANION_S3_RELEASE_COUNTER=$null
 Check $true 'ACTUAL_VERSION='
 "PASS_RELEASE_IDENTITY_$($script:cases)_CASES"
}finally{foreach($name in $names){[Environment]::SetEnvironmentVariable($name,$old[$name])}}
