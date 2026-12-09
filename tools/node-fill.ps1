# SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
# SPDX-License-Identifier: Apache-2.0
<#
.SYNOPSIS
Starts and stops the bus filler of the 10BASE-T1S node.

.DESCRIPTION
For the PLCA scene in docs/demo.md. The node sends UDP datagrams
without pause, a busy node that the laptop's music has to share the bus
with. The script types the node's console command "fill" on its serial
port:

  on    fills at -Rate kbit/s, then shows the first second's counts
  off   shows the counts, then stops
  (no mode) shows the state and the counts

The datagrams go to the sink address of tools/bus-fill.py, which the Pi
answers ARP for while /t1s runs. Without it the node refuses almost
every datagram, and the script warns. docs/usage.md, "Filling the bus",
describes the counts.

It needs no administrator rights.

.PARAMETER Mode
on or off. Without it, the script shows the state.

.PARAMETER Rate
The rate for on, in kbit/s on the bus, 1 to 10000. Default 10000. The
node gets about 6000 kbit/s through the SPI link to its MAC-PHY, so a
higher rate is as fast as it can.

.PARAMETER Port
The 10BASE-T1S node's serial port. Default COM6.
#>

[CmdletBinding()]
param(
	[Parameter(Position = 0)]
	[ValidateSet('on', 'off')]
	[string]$Mode,
	[Parameter(Position = 1)]
	[ValidateRange(1, 10000)]
	[int]$Rate = 10000,
	[string]$Port = 'COM6'
)

$ErrorActionPreference = 'Stop'

# Types each line on the node's console, a second apart, and returns its
# "fill:" lines. DTR and RTS stay low: on the XIAO ESP32S3 they reset the
# chip.
function Send-NodeCommand([string[]]$Lines) {
	$sp = New-Object System.IO.Ports.SerialPort $Port, 115200
	$sp.DtrEnable = $false
	$sp.RtsEnable = $false
	try {
		$sp.Open()
	} catch {
		throw "cannot open $Port; close the serial monitor that holds it"
	}
	$out = ''
	try {
		Start-Sleep -Milliseconds 100
		$sp.DiscardInBuffer()
		foreach ($line in $Lines) {
			$sp.Write("$line`r")
			$until = (Get-Date).AddMilliseconds(1000)
			while ((Get-Date) -lt $until) {
				$out += $sp.ReadExisting()
				Start-Sleep -Milliseconds 50
			}
		}
	} finally {
		$sp.Close()
	}
	$found = @($out -split "`r?`n" | Where-Object { $_ -match '^fill:' })
	if ($found.Count -lt $Lines.Count) {
		throw "the node on $Port did not answer '$($Lines -join "', '")'"
	}
	$found
}

# Prints the node's lines, and warns when it got few datagrams out: a
# fifth or less of them.
function Write-Counts([string[]]$Lines) {
	$few = $false
	foreach ($line in $Lines) {
		"node: $line"
		if ($line -match '(\d+) sent, (\d+) refused') {
			$sent = [long]$Matches[1]
			$refused = [long]$Matches[2]
			if ($refused -gt 0 -and $sent * 4 -le $refused) {
				$few = $true
			}
		}
	}
	if ($few) {
		Write-Warning ("the node refused most datagrams. Either the bus " +
			"is full, or /t1s is not running on the Pi, which answers " +
			"ARP for the sink address.")
	}
}

switch ($Mode) {
	'on' { Write-Counts (Send-NodeCommand @("fill $Rate", 'fill')) }
	'off' { Write-Counts (Send-NodeCommand @('fill', 'fill off')) }
	default { Write-Counts (Send-NodeCommand @('fill')) }
}
