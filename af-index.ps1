[CmdletBinding(DefaultParameterSetName='emit')]
param(
 [Parameter(Mandatory=$true)][string]$Python,
 [Parameter(Mandatory=$true)][string]$Game,
 [Parameter(Mandatory=$true)][string]$Plan,
 [Parameter(Mandatory=$true,ParameterSetName='emit')][string]$Out,
 [Parameter(Mandatory=$true,ParameterSetName='verify')][string]$Verify
)
$ErrorActionPreference='Stop'
$root=$PSScriptRoot
$checked=@($root,$Python,$Game,$Plan)
if($PSCmdlet.ParameterSetName -eq 'emit'){$checked+=$Out}else{$checked+=$Verify}
foreach($p in $checked){if(-not $p.StartsWith('D:\',[StringComparison]::OrdinalIgnoreCase)){throw 'Only absolute D: paths are permitted.'}}
$env:TEMP=Join-Path $root 'tmp'
if(-not (Test-Path -LiteralPath $env:TEMP)){$null=New-Item -ItemType Directory -Path $env:TEMP}
$env:TMP=$env:TEMP
$env:PYTHONDONTWRITEBYTECODE='1'
$a=@('-I','-B','-u',(Join-Path $root 'tools\af-index.py'),'--game',$Game,'--plan',$Plan)
if($PSCmdlet.ParameterSetName -eq 'emit'){$a+=@('--out',$Out)}else{$a+=@('--verify',$Verify)}
Push-Location -LiteralPath $root
try {& $Python @a; $status=$LASTEXITCODE} finally {Pop-Location}
exit $status

