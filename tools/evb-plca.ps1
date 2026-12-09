# SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
# SPDX-License-Identifier: Apache-2.0
<#
.SYNOPSIS
Turns PLCA on or off in the EVB-LAN8670-USB, a PLCA follower on the bus.

.DESCRIPTION
The EVB's driver keeps its 10BASE-T1S settings as advanced properties of
the network adapter. This script shows them, or sets them for one mode
and starts the adapter again, which is how the driver takes them.

  .\tools\evb-plca.ps1               shows the settings
  .\tools\evb-plca.ps1 plca          PLCA follower: node ID 1
  .\tools\evb-plca.ps1 csma          CSMA/CD, link always up
  .\tools\evb-plca.ps1 csma -WhatIf  says what it would set, sets nothing

Setting needs a PowerShell started with "Run as administrator". Showing
and -WhatIf do not. In CSMA/CD there are no BEACONs, so the link status
comes from the user setting "Link Up" instead of from PLCA.

docs/usage.md, "PLCA on and off", gives the order for the whole bus.

.PARAMETER Mode
plca or csma. Without it, the script shows the settings.

.PARAMETER Name
The adapter's name. By default, the one adapter with 10BASE-T1S settings.
#>

[CmdletBinding(SupportsShouldProcess = $true)]
param(
	[Parameter(Position = 0)]
	[ValidateSet('plca', 'csma')]
	[string]$Mode,
	[string]$Name
)

$ErrorActionPreference = 'Stop'

# The settings of each mode, in the order they are set. The PLCA ones
# are the bus plan's: follower ID 1 and TO timer 32. The Pi is the
# coordinator. A follower does not use the node count and the burst
# settings; they keep the bus plan's 8 nodes and no bursts.
$settings = @{
	plca = [ordered]@{
		T1sModeEn          = '1'   # PLCA
		T1sLocalNodeId     = '1'
		T1sNodeCount       = '8'
		T1sToTimer         = '32'
		T1sMaxBurstCount   = '0'
		T1sBurstTimer      = '128'
		T1sLinkStatusSel   = '1'   # link status reflects PLCA status
	}
	csma = [ordered]@{
		T1sModeEn               = '0'   # CSMA/CD
		T1sLinkStatusSel        = '2'   # user configurable
		T1sLinkStatusUserConfig = '1'   # link up
	}
}
$shown = @('T1sModeEn', 'T1sLocalNodeId', 'T1sNodeCount', 'T1sToTimer',
	'T1sMaxBurstCount', 'T1sBurstTimer', 'T1sLinkStatusSel',
	'T1sLinkStatusUserConfig')

function Get-T1sAdapter {
	if ($Name) {
		return (Get-NetAdapter -Name $Name)
	}
	$found = @(Get-NetAdapterAdvancedProperty -AllProperties `
			-RegistryKeyword T1sModeEn -ErrorAction SilentlyContinue)
	if ($found.Count -eq 0) {
		throw 'no adapter has 10BASE-T1S settings: is the EVB plugged in?'
	}
	if ($found.Count -gt 1) {
		throw ('more than one adapter has 10BASE-T1S settings; give ' +
			'-Name: ' + (($found | ForEach-Object { $_.Name }) -join ', '))
	}
	return (Get-NetAdapter -Name $found[0].Name)
}

function Show-T1sSettings([string]$AdapterName) {
	$props = Get-NetAdapterAdvancedProperty -Name $AdapterName -AllProperties
	foreach ($k in $shown) {
		$p = $props | Where-Object { $_.RegistryKeyword -eq $k }
		if ($null -eq $p) {
			continue
		}
		$v = $p.DisplayValue
		if (-not $v) {
			$v = ($p.RegistryValue -join ',')
		}
		'{0,-40} {1}' -f $p.DisplayName, $v
	}
	$a = Get-NetAdapter -Name $AdapterName
	$ip = Get-NetIPAddress -InterfaceAlias $AdapterName -AddressFamily IPv4 `
		-ErrorAction SilentlyContinue | Select-Object -First 1
	$addr = 'no IPv4 address'
	if ($ip) {
		$addr = $ip.IPAddress
	}
	'{0,-40} {1}, {2}' -f 'Adapter', $a.Status, $addr
}

$adapter = Get-T1sAdapter
"evb-plca: $($adapter.Name), $($adapter.InterfaceDescription)"

if (-not $Mode) {
	Show-T1sSettings $adapter.Name
	return
}

$admin = ([Security.Principal.WindowsPrincipal] `
		[Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
	[Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin -and -not $WhatIfPreference) {
	throw 'setting needs a PowerShell started with "Run as administrator"'
}

$want = $settings[$Mode]
foreach ($k in $want.Keys) {
	$what = "$k = $($want[$k])"
	if ($PSCmdlet.ShouldProcess($adapter.Name, "set $what")) {
		Set-NetAdapterAdvancedProperty -Name $adapter.Name `
			-RegistryKeyword $k -RegistryValue $want[$k] -NoRestart
		"set $what"
	}
}
if ($PSCmdlet.ShouldProcess($adapter.Name, 'restart the adapter')) {
	Restart-NetAdapter -Name $adapter.Name
	# The adapter comes back with its link once the driver has started.
	# While it restarts, Windows may list no adapter by that name for a
	# moment, so a failed look counts as not up yet.
	$until = (Get-Date).AddSeconds(15)
	while ((Get-Date) -lt $until -and
		(Get-NetAdapter -Name $adapter.Name `
			-ErrorAction SilentlyContinue).Status -ne 'Up') {
		Start-Sleep -Milliseconds 200
	}
	Show-T1sSettings $adapter.Name
	$props = Get-NetAdapterAdvancedProperty -Name $adapter.Name -AllProperties
	foreach ($k in $want.Keys) {
		$p = $props | Where-Object { $_.RegistryKeyword -eq $k }
		if ($null -eq $p -or ($p.RegistryValue -join ',') -ne $want[$k]) {
			throw "evb-plca: $k did not keep $($want[$k])"
		}
	}
	if ((Get-NetAdapter -Name $adapter.Name).Status -ne 'Up') {
		throw "evb-plca: $($adapter.Name) has no link"
	}
	"evb-plca: $Mode"
}
