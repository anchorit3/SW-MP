param(
    [string]$GameDir =$env:STAR_WOLVES_DIR,
    [string]$BuildDir = ""
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
if ([string]::IsNullOrWhiteSpace($BuildDir)) {
    $BuildDir = Join-Path $RepoRoot "build"
}
$VersionHeader = Join-Path $RepoRoot "src\core\Version.h"

function Find-StarWolvesDir {
    # 1. Check optional gitignored scripts/local.env (STAR_WOLVES_DIR=...)
    $localEnv = Join-Path $PSScriptRoot "local.env"
    if (Test-Path $localEnv) {
        foreach ($line in Get-Content $localEnv) {
            if ($line -match '^\s*STAR_WOLVES_DIR\s*=\s*(.+?)\s*$') {
                $candidate =$Matches[1].Trim('"', "'")
                if (Test-Path (Join-Path $candidate "StarWolves.exe")) { return $candidate }
            }
        }
    }

    # 2. Discover Steam installation via registry and parse libraryfolders.vdf
    $steamPaths = @()
    foreach ($regPath in @("HKCU:\Software\Valve\Steam", "HKLM:\SOFTWARE\WOW6432Node\Valve\Steam", "HKLM:\SOFTWARE\Valve\Steam")) {
        if (Test-Path $regPath) {
            $val = (Get-ItemProperty $regPath -ErrorAction SilentlyContinue).SteamPath
            if ($val) { $steamPaths +=$val }
        }
    }

    $libraries = [System.Collections.Generic.HashSet[string]]::new([System.StringComparer]::OrdinalIgnoreCase)
    foreach ($sp in $steamPaths) {
        $norm =$sp -replace '/', '\'
        [void]$libraries.Add($norm)
        $vdf = Join-Path $norm "steamapps\libraryfolders.vdf"
        if (Test-Path $vdf) {
            foreach ($m in [regex]::Matches((Get-Content $vdf -Raw), '"path"\s+"([^"]+)"')) {
                [void]$libraries.Add(($m.Groups[1].Value -replace '\\\\', '\'))
            }
        }
    }

    foreach ($lib in $libraries) {
        $candidate = Join-Path $lib "steamapps\common\Star Wolves"
        if (Test-Path (Join-Path $candidate "StarWolves.exe")) {
            return $candidate
        }
    }
    return $null
}

# Parse version from Version.h
$verContent = Get-Content $VersionHeader -Raw
if ($verContent -match '"v?(\d+\.\d+\.\d+)"') {
    $Version = $Matches[1]
} elseif ($verContent -match 'MAJOR\s*=?\s*(\d+)' -and $verContent -match 'MINOR\s*=?\s*(\d+)' -and $verContent -match 'PATCH\s*=?\s*(\d+)') {
    $verContent -match 'MAJOR\s*=?\s*(\d+)' | Out-Null; $maj = $Matches[1]
    $verContent -match 'MINOR\s*=?\s*(\d+)' | Out-Null; $min = $Matches[1]
    $verContent -match 'PATCH\s*=?\s*(\d+)' | Out-Null; $pat = $Matches[1]
    $Version = "$maj.$min.$pat"
} else {
    throw "Could not parse version string from $VersionHeader"
}
$VerRegex = [regex]::Escape($Version)
Write-Host "=== Running SW-MP v$Version Smoke Tests (Windows) ===" -ForegroundColor Cyan

foreach ($artifact in @("sw_mp.dll", "sw_mp_starter.exe")) {
    if (-not (Test-Path (Join-Path $BuildDir $artifact))) { throw "Missing build artifact: $artifact" }
}

if ([string]::IsNullOrWhiteSpace($GameDir)) {$GameDir = Find-StarWolvesDir
}

if ([string]::IsNullOrWhiteSpace($GameDir) -or -not (Test-Path (Join-Path $GameDir "StarWolves.exe"))) {
    Write-Warning "StarWolves.exe not found automatically. Set STAR_WOLVES_DIR or scripts/local.env to enable DLL injection test."
    exit 0
}

Write-Host "Using game directory: $GameDir" -ForegroundColor DarkGray
Write-Host "Using game directory: $GameDir" -ForegroundColor DarkGray
$env:SW_TEST_GAME_DIR = $GameDir
$env:SW_TEST_BUILD_DIR = $BuildDir
$env:SW_TEST_VER_REGEX = $VerRegex

$ps32 = Join-Path $env:WINDIR "SysWOW64\WindowsPowerShell\v1.0\powershell.exe"
& $ps32 -NoProfile -Command {
    $GameDir = $env:SW_TEST_GAME_DIR
    $BuildDir = $env:SW_TEST_BUILD_DIR
    $VerRegex = $env:SW_TEST_VER_REGEX

    Add-Type @"
using System;
using System.Runtime.InteropServices;
using System.Text;
public class SmokeInjector32 {
    [StructLayout(LayoutKind.Sequential)] public struct STARTUPINFO { public int cb; public string lpReserved, lpDesktop, lpTitle; public int dwX, dwY, dwXSize, dwYSize, dwXCountChars, dwYCountChars, dwFillAttribute, dwFlags; public short wShowWindow, cbReserved2; public IntPtr lpReserved2, hStdInput, hStdOutput, hStdError; }
    [StructLayout(LayoutKind.Sequential)] public struct PROCESS_INFORMATION { public IntPtr hProcess, hThread; public int dwProcessId, dwThreadId; }
    [DllImport("kernel32.dll", SetLastError=true)] public static extern bool CreateProcess(string app, string cmd, IntPtr pa, IntPtr ta, bool inh, uint flags, IntPtr env, string dir, ref STARTUPINFO si, out PROCESS_INFORMATION pi);
    [DllImport("kernel32.dll", SetLastError=true)] public static extern IntPtr VirtualAllocEx(IntPtr hp, IntPtr addr, uint sz, uint at, uint prot);
    [DllImport("kernel32.dll", SetLastError=true)] public static extern bool WriteProcessMemory(IntPtr hp, IntPtr addr, byte[] buf, uint sz, out IntPtr wr);
    [DllImport("kernel32.dll")] public static extern IntPtr GetModuleHandle(string name);
    [DllImport("kernel32.dll")] public static extern IntPtr GetProcAddress(IntPtr hm, string name);
    [DllImport("kernel32.dll", SetLastError=true)] public static extern IntPtr CreateRemoteThread(IntPtr hp, IntPtr ta, uint st, IntPtr start, IntPtr param, uint fl, IntPtr tid);
    [DllImport("kernel32.dll")] public static extern uint WaitForSingleObject(IntPtr h, uint ms);
    [DllImport("kernel32.dll")] public static extern bool GetExitCodeThread(IntPtr h, out uint code);
    [DllImport("kernel32.dll")] public static extern uint ResumeThread(IntPtr ht);
    [DllImport("kernel32.dll")] public static extern bool TerminateProcess(IntPtr hp, uint code);
    [DllImport("kernel32.dll")] public static extern bool CloseHandle(IntPtr h);

    public static int LaunchAndInject(string exe, string dir, string dll) {
        var si = new STARTUPINFO(); si.cb = Marshal.SizeOf(si);
        PROCESS_INFORMATION pi;
        if (!CreateProcess(exe, "\"" + exe + "\"", IntPtr.Zero, IntPtr.Zero, false, 0x4, IntPtr.Zero, dir, ref si, out pi)) return -1;
        var bytes = Encoding.ASCII.GetBytes(dll + "\0");
        var mem = VirtualAllocEx(pi.hProcess, IntPtr.Zero, (uint)bytes.Length, 0x3000, 0x04);
        IntPtr wr; WriteProcessMemory(pi.hProcess, mem, bytes, (uint)bytes.Length, out wr);
        var pLoad = GetProcAddress(GetModuleHandle("kernel32.dll"), "LoadLibraryA");
        var ht = CreateRemoteThread(pi.hProcess, IntPtr.Zero, 0, pLoad, mem, 0, IntPtr.Zero);
        uint w = WaitForSingleObject(ht, 10000);
        uint ec = 0; GetExitCodeThread(ht, out ec);
        CloseHandle(ht);
        ResumeThread(pi.hThread);
        CloseHandle(pi.hThread);
        System.Threading.Thread.Sleep(2500);
        TerminateProcess(pi.hProcess, 0);
        CloseHandle(pi.hProcess);
        if (w != 0 || ec == 0 || ec == 259) return -2;
        return pi.dwProcessId;
    }
}
"@
    $t0 = (Get-Date).AddSeconds(-2)
    $env:SW_MP_HEADLESS = "1"
    $gameExe = Join-Path $GameDir "StarWolves.exe"
    $dll = Join-Path $BuildDir "sw_mp.dll"
    $pidOut = [SmokeInjector32]::LaunchAndInject($gameExe, $GameDir, $dll)
    $logPath = Join-Path $BuildDir "sw_mp_$pidOut.log"

    $ok = $false
    if (Test-Path $logPath) {
        $txt = Get-Content $logPath -Raw
        $hasVer = $txt -match "StarWolvesMP v$VerRegex Loaded"
        $batched = $txt -match "batched"
        $ready = $txt -match "Engine hooks ready"
        Write-Host "InjectTest: PID=$pidOut HasVer=$hasVer Batched=$batched HooksReady=$ready"
        Remove-Item $logPath -Force -ErrorAction SilentlyContinue
        $ok = ($hasVer -and $batched -and $ready)
    } else {
        Write-Host "MISSING_LOG=$logPath" -ForegroundColor Red
    }

    $crashes = Get-WinEvent -FilterHashtable @{LogName='Application'; Id=1000; StartTime=$t0} -ErrorAction SilentlyContinue |
        Where-Object { $_.Message -match 'StarWolves|sw_mp' }
    if ($ok -and @($crashes).Count -eq 0) { exit 0 } else { exit 1 }
}

Remove-Item Env:SW_TEST_GAME_DIR, Env:SW_TEST_BUILD_DIR, Env:SW_TEST_VER_REGEX -ErrorAction SilentlyContinue

if ($LASTEXITCODE -ne 0) {
    throw "32-bit DLL injection smoke test failed!"
}

Write-Host "=== All Windows Smoke Tests PASSED for v$Version ===" -ForegroundColor Green