param(
    [string]$GameDir = $env:STAR_WOLVES_DIR,
    [string]$BuildDir = ""
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
if ([string]::IsNullOrWhiteSpace($BuildDir)) {
    $BuildDir = Join-Path $RepoRoot "build"
}

function Find-StarWolvesDir {
    $localEnv = Join-Path $PSScriptRoot "local.env"
    if (Test-Path $localEnv) {
        foreach ($line in Get-Content $localEnv) {
            if ($line -match '^\s*STAR_WOLVES_DIR\s*=\s*(.+?)\s*$') {
                $candidate = $Matches[1].Trim('"', "'")
                if (Test-Path (Join-Path $candidate "StarWolves.exe")) { return $candidate }
            }
        }
    }
    $steamPaths = @()
    foreach ($regPath in @("HKCU:\Software\Valve\Steam", "HKLM:\SOFTWARE\WOW6432Node\Valve\Steam", "HKLM:\SOFTWARE\Valve\Steam")) {
        if (Test-Path $regPath) {
            $val = (Get-ItemProperty $regPath -ErrorAction SilentlyContinue).SteamPath
            if ($val) { $steamPaths += $val }
        }
    }
    $libraries = [System.Collections.Generic.HashSet[string]]::new([System.StringComparer]::OrdinalIgnoreCase)
    foreach ($sp in $steamPaths) {
        $norm = $sp -replace '/', '\'
        [void]$libraries.Add($norm)
        $vdf = Join-Path $norm "steamapps\libraryfolders.vdf"
        if (Test-Path $vdf) {
            foreach ($line in Get-Content $vdf) {
                if ($line -match '"path"\s+"([^"]+)"') {
                    [void]$libraries.Add(($Matches[1] -replace '\\\\', '\'))
                }
            }
        }
    }
    foreach ($lib in $libraries) {
        $candidate = Join-Path $lib "steamapps\common\Star Wolves"
        if (Test-Path (Join-Path $candidate "StarWolves.exe")) { return $candidate }
    }
    foreach ($drive in (Get-PSDrive -PSProvider FileSystem)) {
        foreach ($rel in @("SteamLibrary\steamapps\common\Star Wolves", "Program Files (x86)\Steam\steamapps\common\Star Wolves", "Games\Star Wolves", "GOG Games\Star Wolves")) {
            $candidate = Join-Path $drive.Root $rel
            if (Test-Path (Join-Path $candidate "StarWolves.exe")) { return $candidate }
        }
    }
    return $null
}

if ([string]::IsNullOrWhiteSpace($GameDir) -or -not (Test-Path (Join-Path $GameDir "StarWolves.exe"))) {
    $GameDir = Find-StarWolvesDir
}
if ([string]::IsNullOrWhiteSpace($GameDir) -or -not (Test-Path (Join-Path $GameDir "StarWolves.exe"))) {
    throw "Could not locate StarWolves.exe. Set STAR_WOLVES_DIR or scripts/local.env."
}

Write-Host "=== Running Live In-Engine Spike 2 (RescuePod) E2E Test ===" -ForegroundColor Cyan
Write-Host "GameDir: $GameDir" -ForegroundColor DarkGray
Write-Host "BuildDir: $BuildDir" -ForegroundColor DarkGray

$env:SW_TEST_GAME_DIR = $GameDir
$env:SW_TEST_BUILD_DIR = $BuildDir

$ps32 = Join-Path $env:WINDIR "SysWOW64\WindowsPowerShell\v1.0\powershell.exe"
& $ps32 -NoProfile -Command {
    $GameDir = $env:SW_TEST_GAME_DIR
    $BuildDir = $env:SW_TEST_BUILD_DIR

    Add-Type @"
using System;
using System.Runtime.InteropServices;
using System.Text;
public class Spike2Runner32 {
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
    [DllImport("kernel32.dll")] public static extern bool GetExitCodeProcess(IntPtr h, out uint code);
    [DllImport("kernel32.dll")] public static extern uint ResumeThread(IntPtr ht);
    [DllImport("kernel32.dll")] public static extern bool TerminateProcess(IntPtr hp, uint code);
    [DllImport("kernel32.dll")] public static extern bool CloseHandle(IntPtr h);

    public static int RunTest(string exe, string dir, string dll, out uint procExitCode) {
        procExitCode = 999;
        var si = new STARTUPINFO();
        si.cb = Marshal.SizeOf(si);
        si.dwFlags = 1; // STARTF_USESHOWWINDOW
        si.wShowWindow = 7; // SW_SHOWMINNOACTIVE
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
        if (w != 0 || ec == 0 || ec == 259) {
            TerminateProcess(pi.hProcess, 1);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            return -2;
        }
        ResumeThread(pi.hThread);
        CloseHandle(pi.hThread);
        uint pw = WaitForSingleObject(pi.hProcess, 60000);
        if (pw == 0) {
            GetExitCodeProcess(pi.hProcess, out procExitCode);
        } else {
            procExitCode = 258; // WAIT_TIMEOUT
            TerminateProcess(pi.hProcess, 1);
        }
        CloseHandle(pi.hProcess);
        return pi.dwProcessId;
    }
}
"@

    $t0 = (Get-Date).AddSeconds(-2)
    $env:SW_MP_SPIKE2_TEST = "1"
    $env:SW_MP_POD_GRACE_MS = "2500"
    $gameExe = Join-Path $GameDir "StarWolves.exe"
    $dll = Join-Path $BuildDir "sw_mp.dll"
    [uint32]$procExit = 999
    $pidOut = [Spike2Runner32]::RunTest($gameExe, $GameDir, $dll, [ref]$procExit)
    $logPath = Join-Path $BuildDir "sw_mp_$pidOut.log"
    $profPath = Join-Path $BuildDir "spike2_test.profile"

    Write-Host "PID=$pidOut ProcExit=$procExit"
    $passed = $false
    if (Test-Path $logPath) {
        $lines = Get-Content $logPath
        $lines | Where-Object { $_ -match "\[SPIKE2|\[POD\]|\[BOOT\]|\[ERROR\]" } | ForEach-Object { Write-Host $_ }
        $raw = $lines -join "`n"
        $passed = ($procExit -eq 0) -and ($raw -match "\[SPIKE2-E2E\] RESULT: PASS")
    } else {
        Write-Host "MISSING_LOG=$logPath" -ForegroundColor Red
    }

    if (Test-Path $profPath) {
        Write-Host "`n--- spike2_test.profile ---" -ForegroundColor Yellow
        $profLines = Get-Content $profPath
        $profLines | ForEach-Object { Write-Host $_ }
        $profText = $profLines -join "`n"
        if (-not ($profText -match "(?m)^id=Corsair\r?\n(?:[^\[]*\r?\n)*?dead=1\b")) {
            Write-Host "PROFILE CHECK FAILED: Corsair dead=1 not found!" -ForegroundColor Red
            $passed = $false
        }
        if (-not ($profText -match "(?m)^id=Ace\r?\n(?:[^\[]*\r?\n)*?dead=0\b")) {
            Write-Host "PROFILE CHECK FAILED: Ace dead=0 not found!" -ForegroundColor Red
            $passed = $false
        }
    } else {
        Write-Host "MISSING_PROFILE=$profPath" -ForegroundColor Red
        $passed = $false
    }

    $crashes = Get-WinEvent -FilterHashtable @{LogName='Application'; Id=1000; StartTime=$t0} -ErrorAction SilentlyContinue |
        Where-Object { $_.Message -match 'StarWolves|sw_mp' }
    if (@($crashes).Count -gt 0) {
        Write-Host "APPCRASH detected in Event Log!" -ForegroundColor Red
        $crashes | Select-Object -First 2 | ForEach-Object { Write-Host $_.Message }
        $passed = $false
    }

    if ($passed) { exit 0 } else { exit 1 }
}

$rc = $LASTEXITCODE
Remove-Item Env:SW_TEST_GAME_DIR, Env:SW_TEST_BUILD_DIR -ErrorAction SilentlyContinue
if ($rc -ne 0) {
    throw "Live Spike 2 E2E test failed (exit=$rc)!"
}
Write-Host "=== Live Spike 2 E2E Test PASSED ===" -ForegroundColor Green
