<#
    mcp_test.ps1 - probe ladder for the in-menu MCP server.

    The server speaks one JSON-RPC request per line on 127.0.0.1:48211.
    Nothing here touches the game; every call is a normal tool call and gets
    the same gate the game client uses (FiberPool fiber, 8 s timeout).

    Usage:
        .\mcp_test.ps1
        .\mcp_test.ps1 -Port 48211 -SkipNotify
        .\mcp_test.ps1 -Call native_call -Args '{"name":"PLAYER_ID","args":[]}'
#>
param(
    [string]$HostName = "127.0.0.1",
    [int]$Port = 48211,
    [string]$Call,
    [string]$Arguments = "{}",
    [switch]$SkipNotify,
    [switch]$Verbose
)

$ErrorActionPreference = "Stop"

function New-Client {
    $client = New-Object System.Net.Sockets.TcpClient
    $client.NoDelay = $true
    $client.Connect($HostName, $Port)
    $stream = $client.GetStream()
    $reader = New-Object System.IO.StreamReader($stream)
    $writer = New-Object System.IO.StreamWriter($stream)
    $writer.AutoFlush = $true
    [pscustomobject]@{ Client = $client; Reader = $reader; Writer = $writer; Id = 0 }
}

function Send-Notify {
    param($Conn, [string]$Method, $Params = @{})

    $request = @{ jsonrpc = "2.0"; method = $Method; params = $Params }
    $Conn.Writer.WriteLine((($request | ConvertTo-Json -Depth 12 -Compress)))
}

function Send-Rpc {
    param($Conn, [string]$Method, $Params = $null)

    $Conn.Id++
    $request = @{ jsonrpc = "2.0"; id = $Conn.Id; method = $Method }
    if ($null -ne $Params) { $request.params = $Params }

    $line = ($request | ConvertTo-Json -Depth 24 -Compress)
    $Conn.Writer.WriteLine($line)

    $reply = $Conn.Reader.ReadLine()
    if ([string]::IsNullOrEmpty($reply)) { throw "server closed the connection" }
    return ($reply | ConvertFrom-Json)
}

function Invoke-Tool {
    param($Conn, [string]$Name, $Arguments = @{})

    $reply = Send-Rpc -Conn $Conn -Method "tools/call" -Params @{ name = $Name; arguments = $Arguments }
    if ($null -eq $reply.result) {
        throw ("rpc error: " + ($reply.error | ConvertTo-Json -Compress))
    }

    $text = $reply.result.content[0].text
    if ($reply.result.isError) { throw ("tool error: " + $text) }

    try { return ($text | ConvertFrom-Json) } catch { return $text }
}

$results = New-Object System.Collections.Generic.List[object]

function Check {
    param([string]$Name, [scriptblock]$Body)

    try {
        $value = & $Body
        $results.Add([pscustomobject]@{ Name = $Name; Ok = $true; Detail = "" })
        Write-Host ("[PASS] {0}" -f $Name) -ForegroundColor Green
        if ($Verbose) { Write-Host ($value | ConvertTo-Json -Depth 6) }
        return $value
    }
    catch {
        $results.Add([pscustomobject]@{ Name = $Name; Ok = $false; Detail = $_.Exception.Message })
        Write-Host ("[FAIL] {0} :: {1}" -f $Name, $_.Exception.Message) -ForegroundColor Red
        return $null
    }
}

$conn = $null
try {
    $conn = Check "connect $HostName`:$Port" { New-Client }
    if ($null -eq $conn) { exit 1 }

    $init = Check "initialize" { Send-Rpc -Conn $conn -Method "initialize" -Params @{ protocolVersion = "2024-11-05"; capabilities = @{}; clientInfo = @{ name = "mcp_test.ps1"; version = "1" } } }
    if ($init) {
        $null = Check "serverInfo.name" {
            if ($init.result.serverInfo.name -ne "bnnymenu-gta") { throw ("unexpected name: " + $init.result.serverInfo.name) }
            return $init.result.serverInfo
        }
    }

    $null = Check "notifications/initialized" {
        Send-Notify -Conn $conn -Method "notifications/initialized"
        return "sent"
    }

    if ($Call) {
        $parsed = @{}
        if ($Arguments) {
            $object = $Arguments | ConvertFrom-Json
            foreach ($property in $object.PSObject.Properties) { $parsed[$property.Name] = $property.Value }
        }
        Invoke-Tool -Conn $conn -Name $Call -Arguments $parsed | ConvertTo-Json -Depth 12
        exit 0
    }

    $tools = Check "tools/list" { Send-Rpc -Conn $conn -Method "tools/list" -Params @{} }
    if ($tools) {
        Check "tool count" {
            $count = $tools.result.tools.Count
            if ($count -lt 20) { throw "only $count tools registered" }
            return $count
        }
    }

    $null = Check "health" {
        $h = Invoke-Tool -Conn $conn -Name "health"
        if ($h.pid -le 0) { throw "no pid" }
        if (-not $h.freemode) { throw "freemode thread not running (are you at the loading screen or offline?)" }
        return $h
    }

    $null = Check "session" {
        $s = Invoke-Tool -Conn $conn -Name "session"
        if ($s.local_id -lt 0) { throw "no local player id" }
        return $s
    }

    $null = Check "self" {
        $me = Invoke-Tool -Conn $conn -Name "self"
        if (-not $me.ped) { throw "no local ped" }
        return @{ ped = $me.ped.handle; pos = $me.ped.position }
    }

    $null = Check "players" {
        $p = Invoke-Tool -Conn $conn -Name "players"
        if ($p.count -lt 1) { throw "no players reported" }
        return @{ count = $p.count }
    }

    $null = Check "script_threads" {
        $t = Invoke-Tool -Conn $conn -Name "script_threads"
        if ($t.count -lt 1) { throw "no script threads" }
        return @{ count = $t.count }
    }

    $null = Check "script_locals freemode" {
        $l = Invoke-Tool -Conn $conn -Name "script_locals" -Arguments @{ script = "freemode"; index = 0; count = 4 }
        if ($l.locals.Count -lt 1) { throw "no locals returned" }
        return $l.locals
    }

    $null = Check "pointers" {
        $ptr = Invoke-Tool -Conn $conn -Name "pointers"
        if (-not $ptr.script_globals -or $ptr.script_globals -eq "0x0") { throw "script globals not resolved" }
        return $ptr
    }

    $null = Check "natives_search" {
        $n = Invoke-Tool -Conn $conn -Name "natives_search" -Arguments @{ query = "PLAYER_ID"; cap = 5 }
        if ($n.count -lt 1) { throw "native table empty - run tools/gen_native_table.ps1 and rebuild" }
        return $n.natives
    }

    $null = Check "native_call PLAYER_ID" {
        $r = Invoke-Tool -Conn $conn -Name "native_call" -Arguments @{ name = "PLAYER_ID"; args = @() }
        return $r
    }

    $null = Check "commands" {
        $c = Invoke-Tool -Conn $conn -Name "commands" -Arguments @{ filter = "gift" }
        if ($c.count -lt 1) { throw "no commands matched 'gift'" }
        return @{ count = $c.count }
    }

    $null = Check "read_memory at script globals" {
        $ptr = Invoke-Tool -Conn $conn -Name "pointers"
        $addr = [Convert]::ToInt64($ptr.script_globals, 16)
        $m = Invoke-Tool -Conn $conn -Name "read_memory" -Arguments @{ address = $addr; length = 32 }
        if (-not $m.hex) { throw "empty read" }
        return $m.hex
    }

    if (-not $SkipNotify) {
        $null = Check "notify" {
            $n = Invoke-Tool -Conn $conn -Name "notify" -Arguments @{ title = "MCP"; message = "probe ladder reached the script context"; type = "success" }
            if (-not $n.shown) { throw "notification not posted" }
            return $n
        }
    }
}
finally {
    if ($conn) { $conn.Client.Close() }
}

$failed = @($results | Where-Object { -not $_.Ok })
Write-Host ""
Write-Host ("{0} checks, {1} failed" -f $results.Count, $failed.Count) -ForegroundColor ($(if ($failed.Count) { "Red" } else { "Green" }))
if ($failed.Count) { $failed | ForEach-Object { Write-Host ("  FAIL {0}: {1}" -f $_.Name, $_.Detail) }; exit 1 }
exit 0
