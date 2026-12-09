# SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
# SPDX-License-Identifier: Apache-2.0
<#
.SYNOPSIS
Turns PLCA on or off in all three nodes of the 10BASE-T1S bus.

.DESCRIPTION
For the two takes of the PLCA scene in docs/demo.md. It runs the switch
of each node in an order that keeps the mixed bus short:

  off   the EVB, the 10BASE-T1S node, then the Pi: all CSMA/CD
  on    the Pi, the EVB, then the 10BASE-T1S node: all PLCA
  (no mode) shows the three

The Pi goes last to CSMA/CD and first to PLCA, because it is the
coordinator. The other nodes' links with PLCA on need its BEACONs. The
Pi's step runs
/data/demo/plca.sh with sudo over SSH, so it asks for the Pi's password.
The node's step types "plca off" or "plca on" on its serial console.

Run it in a PowerShell started with "Run as administrator", which the
EVB's step needs. Stop tools/bus-fill.py first: the script refuses while
it runs.

.PARAMETER Mode
on or off. Without it, the script shows the three.

.PARAMETER Pi
The Pi's SSH login. Default qnxuser@qnxpi.local.

.PARAMETER Port
The 10BASE-T1S node's serial port. Default COM6.
#>

[CmdletBinding()]
param(
	[Parameter(Position = 0)]
	[ValidateSet('on', 'off')]
	[string]$Mode,
	[string]$Pi = 'qnxuser@qnxpi.local',
	[string]$Port = 'COM6'
)

$ErrorActionPreference = 'Stop'
$evb = Join-Path $PSScriptRoot 'evb-plca.ps1'

# Types one line on the node's console and prints its "plca:" lines. DTR
# and RTS stay low: on the XIAO ESP32S3 they reset the chip.
function Send-NodeCommand([string]$Line) {
	$sp = New-Object System.IO.Ports.SerialPort $Port, 115200
	$sp.DtrEnable = $false
	$sp.RtsEnable = $false
	$sp.ReadTimeout = 100
	try {
		$sp.Open()
	} catch {
		throw "cannot open $Port; close the serial monitor that holds it"
	}
	try {
		Start-Sleep -Milliseconds 100
		$sp.DiscardInBuffer()
		$sp.Write("$Line`r")
		$out = ''
		$until = (Get-Date).AddMilliseconds(1500)
		while ((Get-Date) -lt $until) {
			$out += $sp.ReadExisting()
			Start-Sleep -Milliseconds 50
		}
	} finally {
		$sp.Close()
	}
	$lines = @($out -split "`r?`n" | Where-Object { $_ -match '^plca:' })
	if ($lines.Count -eq 0) {
		throw "the node on $Port did not answer '$Line'"
	}
	$lines | ForEach-Object { "node: $_" }
}

# Windows' own ssh (OpenSSH for Windows 9.5) fails with the Pi when it
# picks the MAC umac-128-etm, with "Corrupted MAC on input". So the MAC
# is HMAC-SHA2-256, which both sides offer.
function Invoke-Pi([string]$Arg) {
	ssh -t -o MACs=hmac-sha2-256-etm@openssh.com,hmac-sha2-256 $Pi `
		"sudo /data/demo/plca.sh $Arg"
	if ($LASTEXITCODE -ne 0) {
		throw "the Pi's plca.sh $Arg failed"
	}
}

if (-not $Mode) {
	& $evb
	Invoke-Pi ''
	Send-NodeCommand 'plca'
	return
}

$admin = ([Security.Principal.WindowsPrincipal] `
		[Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
	[Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) {
	throw 'run it in a PowerShell started with "Run as administrator"'
}
$fill = @(Get-CimInstance Win32_Process |
		Where-Object { $_.CommandLine -like '*bus-fill.py*' })
if ($fill.Count -gt 0) {
	throw 'bus-fill.py is running; stop it first (Ctrl+C in its window)'
}

if ($Mode -eq 'off') {
	"plca-bus: the EVB"
	& $evb csma
	"plca-bus: the 10BASE-T1S node"
	Send-NodeCommand 'plca off'
	"plca-bus: the Pi"
	Invoke-Pi 'off'
} else {
	"plca-bus: the Pi"
	Invoke-Pi 'on'
	"plca-bus: the EVB"
	& $evb plca
	"plca-bus: the 10BASE-T1S node"
	Send-NodeCommand 'plca on'
}
"plca-bus: PLCA is $Mode in every node"
