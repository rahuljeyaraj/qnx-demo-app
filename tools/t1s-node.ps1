# SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
# SPDX-License-Identifier: Apache-2.0
<#
.SYNOPSIS
Starts and stops the music and the bus filler of the 10BASE-T1S node.

.DESCRIPTION
For the PLCA scene in docs/demo.md. The script types the node's console
commands "music" and "fill" on its serial port:

  music on    streams the node's track to music-rx on the Pi, again
              and again, then shows the first second's counts
  music off   stops the music and shows the counts
  music       shows the state and the counts
  fill on     fills the bus at -Rate kbit/s, then shows the first
              second's counts
  fill off    shows the counts, then stops
  fill        shows the state and the counts

The node keeps its track in flash. The README of t1s-node-esp32s3, "The
music", says how to write it there. The filler's datagrams go to the
sink address of tools/bus-fill.py, which the Pi answers ARP for while
/t1s runs. Without it the node refuses almost every datagram, and the
script warns. docs/usage.md, "The 10BASE-T1S node's music" and "From
the 10BASE-T1S node", describes the counts.

It needs no administrator rights.

.PARAMETER Command
music or fill.

.PARAMETER Mode
on or off. Without it, the script shows the state.

.PARAMETER Rate
The rate for fill on, in kbit/s on the bus, 1 to 10000. Default 10000.
The node gets about 6000 kbit/s through the SPI link to its MAC-PHY, so
a higher rate is as fast as it can.

.PARAMETER Port
The 10BASE-T1S node's serial port. Default COM6.
#>

[CmdletBinding()]
param(
	[Parameter(Position = 0, Mandatory = $true)]
	[ValidateSet('music', 'fill')]
	[string]$Command,
	[Parameter(Position = 1)]
	[ValidateSet('on', 'off')]
	[string]$Mode,
	[Parameter(Position = 2)]
	[ValidateRange(1, 10000)]
	[int]$Rate = 10000,
	[string]$Port = 'COM6'
)

$ErrorActionPreference = 'Stop'

# Types each line on the node's console, a second apart, and returns the
# lines of its answers that start with "<Command>:". DTR and RTS stay
# low: on the XIAO ESP32S3 they reset the chip.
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
	$found = @($out -split "`r?`n" | Where-Object { $_ -match "^${Command}:" })
	if ($found.Count -lt $Lines.Count) {
		throw "the node on $Port did not answer '$($Lines -join "', '")'"
	}
	$found
}

# Prints the node's lines. Stops when the node has no track. Warns when
# the filler got few datagrams out: a fifth or less of them.
function Write-Counts([string[]]$Lines) {
	$few = $false
	foreach ($line in $Lines) {
		"node: $line"
		if ($line -match '^music: no track') {
			throw ("the node has no track in flash. The README of " +
				"t1s-node-esp32s3, `"The music`", says how to write one.")
		}
		if ($line -match '^fill: .*?(\d+) sent, (\d+) refused') {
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

switch ("$Command $Mode") {
	'music on' { Write-Counts (Send-NodeCommand @('music on', 'music')) }
	'music off' { Write-Counts (Send-NodeCommand @('music off')) }
	'fill on' { Write-Counts (Send-NodeCommand @("fill $Rate", 'fill')) }
	'fill off' { Write-Counts (Send-NodeCommand @('fill', 'fill off')) }
	default { Write-Counts (Send-NodeCommand @($Command)) }
}
