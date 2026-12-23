<#
.SYNOPSIS
  Drives the Release build of the editor against the pretend Voyager (tools\voyager_sim.py).

.DESCRIPTION
  Needs PowerShell 7, Python 3 and loopMIDI's virtual MIDI driver. Close the editor first, and leave the
  keyboard alone while it runs (about a minute): it sends real key presses, only while the editor is
  in front, and stops at the first failure. Saved editor settings are set aside and put back.

.EXAMPLE
  pwsh -File tools\sim-test.ps1             MIDI: panel, live edits, librarian, faults
  pwsh -File tools\sim-test.ps1 -Dialogs    Checks that every control in each dialog has a name
#>
param([switch]$Dialogs)
$root = Split-Path $PSScriptRoot
if (Get-Process VoyagerEditor -ErrorAction Ignore) { throw 'The Voyager Editor is running. Close it, then start this again.' }
Add-Type -AssemblyName System.Windows.Forms
$audit = Get-Content "$PSScriptRoot\a11y-audit.ps1" -Raw
$i = $audit.IndexOf('@"') + 2
Add-Type ($audit.Substring($i, $audit.IndexOf('"@', $i) - $i) + @"
public static class Win {
  [StructLayout(LayoutKind.Sequential)] struct GTI { public int cb, flags; public IntPtr active, focus, capture, menu, move, caret; public int l, t, r, b; }
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint p);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, int m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] static extern bool GetGUIThreadInfo(uint t, ref GTI g);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern IntPtr SendMessageW(IntPtr h, int m, IntPtr w, StringBuilder l);
  [DllImport("user32.dll", CharSet=CharSet.Unicode, EntryPoint="SendMessageW")] static extern IntPtr SendText(IntPtr h, int m, IntPtr w, string l);
  public static void SetText(IntPtr h, string t) { SendText(h, 0xC, IntPtr.Zero, t); }
  public static string Text(IntPtr h) { var b = new StringBuilder(500000); SendMessageW(h, 0xD, (IntPtr)b.Capacity, b); return b.ToString(); }
  public static IntPtr Focus() { uint p; var g = new GTI(); g.cb = Marshal.SizeOf(typeof(GTI)); GetGUIThreadInfo(GetWindowThreadProcessId(GetForegroundWindow(), out p), ref g); return g.focus; }
}
"@)

$app = $null; $sim = $null; $script:mark = 0; $failures = 0
function Name-Of($h) { $m = if ($h -ne [IntPtr]::Zero) { [A11yAudit]::Msaa($h) }; if ($m) { [string]$m[0] } else { '' } }
function Focus-Name { Name-Of ([Win]::Focus()) }
function Focus-Text { [Win]::Text([Win]::Focus()) }
function Controls { [A11yAudit]::All([uint32]$app.Id) | Where-Object { [Win]::IsWindowVisible($_) } }
function Find-Control($class, $name) { foreach ($h in Controls) { if ([A11yAudit]::Cls($h) -eq $class -and (Name-Of $h) -like $name) { return $h } }; [IntPtr]::Zero }
function Text-Of($class, $name) { $h = Find-Control $class $name; if ($h -ne [IntPtr]::Zero) { [Win]::Text($h) } else { '' } }
function Log { [Win]::Text($script:logBox) }
function Mark { $script:mark = (Log).Length }
function Logged($pattern) { $t = Log; $t.Substring([Math]::Min($script:mark, $t.Length)) -like "*$pattern*" }
function Wait-For($what, [scriptblock]$condition, $seconds = 5) {
    $t = [Diagnostics.Stopwatch]::StartNew()
    while ($t.Elapsed.TotalSeconds -lt $seconds) { if (& $condition) { "PASS $what"; return }; Start-Sleep -Milliseconds 50 }
    "FAIL $what"
    "  focus: '$(Focus-Name)', text '$(Focus-Text)'. End of the log:"
    if ($script:logBox) { (Log) -split "`r?`n" | Select-Object -Last 12 | ForEach-Object { "  $($_.Substring(0, [Math]::Min(170, $_.Length)))" } }
    if ($sim) { "  simulator: $(Sim 'state' | ConvertTo-Json -Compress -Depth 4)" }
    throw 'stopped at the first failure'
}
function In-Front { $p = [uint32]0; [void][Win]::GetWindowThreadProcessId([Win]::GetForegroundWindow(), [ref]$p); $p -eq $app.Id }
function Send-Key($keys) {
    if (-not (In-Front)) { [void](New-Object -ComObject WScript.Shell).AppActivate($app.Id); Start-Sleep -Milliseconds 200 }
    if (-not (In-Front)) { throw 'the editor is not in front, so no more keys were sent' }
    [Windows.Forms.SendKeys]::SendWait($keys)
    Start-Sleep -Milliseconds 120  # the list misses Shift when keys arrive with no gap
}
function Press($button) {
    $h = Find-Control 'Button' $button
    if ($h -eq [IntPtr]::Zero) { throw "no button called $button" }
    [void][Win]::PostMessage($h, 0xF5, [IntPtr]::Zero, [IntPtr]::Zero)
}
function Sim($command) { $script:pipe.WriteLine($command); $script:pipe.Flush(); $script:reader.ReadLine() | ConvertFrom-Json }
function Test-Names($what) {
    $n = 0; $missing = @()
    foreach ($h in Controls) {
        $class = [A11yAudit]::Cls($h)
        if ($class -notmatch '^(Button|ComboBox|Edit|ListBox|SysListView32|msctls_progress32|RICHEDIT50W|_wx_SysTabCtl32)$') { continue }
        if ($class -eq 'Button' -and ([A11yAudit]::GetWindowLong($h, -16) -band 0xF) -eq 7) { continue }
        $n++
        if (-not (Name-Of $h) -or -not [A11yAudit]::UiaName($h)) { $missing += "$class '$(Name-Of $h)' / '$([A11yAudit]::UiaName($h))' text '$([Win]::Text($h))'" }
    }
    if ($missing) { "FAIL $what, controls without a name:"; $missing | ForEach-Object { "  $_" }; $script:failures++ }
    else { "PASS $what, $n controls named, focus on '$(Focus-Name)'" }
}

$settings = "$env:APPDATA\VoyagerEditor\settings.xml"; $key = 'HKCU\Software\VoyagerEditor\VoyagerEditor'
$backup = Join-Path ([IO.Path]::GetTempPath()) "voyager-sim-test-$PID"
New-Item -ItemType Directory $backup | Out-Null
$hadFile = Test-Path $settings
if ($hadFile) { Copy-Item $settings $backup -ErrorAction Stop; Remove-Item $settings }
reg query $key *> $null; $hadKey = $LASTEXITCODE -eq 0
if ($hadKey) {
    reg export $key "$backup\settings.reg" /y > $null
    if ($LASTEXITCODE) { if ($hadFile) { Copy-Item "$backup\settings.xml" $settings }; throw 'could not back up the settings in the registry' }
    reg delete $key /f > $null
}
try {
    if (-not $Dialogs) {
        $sim = Start-Process python -ArgumentList '-u', "`"$PSScriptRoot\voyager_sim.py`"" -PassThru -WindowStyle Hidden -RedirectStandardError "$backup\sim-error.txt" -RedirectStandardOutput "$backup\sim-output.txt"
        for ($n = 0; $n -lt 50 -and -not $script:pipe; $n++) {
            Start-Sleep -Milliseconds 100
            try { $tcp = [Net.Sockets.TcpClient]::new('127.0.0.1', 47800); $script:pipe = [IO.StreamWriter]::new($tcp.GetStream()); $script:reader = [IO.StreamReader]::new($tcp.GetStream()) } catch {}
        }
        if (-not $script:pipe) { throw "the simulator did not start: $(Get-Content "$backup\sim-error.txt" -Raw)" }
    }
    $app = Start-Process "$root\bin\x64\Release\VoyagerEditor.exe" -PassThru
    Wait-For 'window opened' { $app.Refresh(); $app.MainWindowHandle -ne 0 }
    Start-Sleep -Milliseconds 500
    $script:logBox = Find-Control 'RICHEDIT50W' 'MIDI log'

    if ($Dialogs) {
        foreach ($d in @(@('MIDI Settings', '^m'), @('Find Setting', '^f'), @('Copy Pot Map or Axis', '^+p'), @('Randomise', '^r'), @('Keyboard Shortcuts', '+{F1}'))) {
            Send-Key $d[1]; Start-Sleep -Milliseconds 700; Test-Names $d[0]; Send-Key '{ESC}'; Start-Sleep -Milliseconds 300
        }
        Send-Key '^m'; Start-Sleep -Milliseconds 500; Send-Key '{F1}'; Start-Sleep -Milliseconds 2500
        Test-Names 'F1 help over MIDI Settings'; Send-Key '{ESC}'; Start-Sleep -Milliseconds 500; Send-Key '{ESC}'
        return
    }

    # ---- Editor ----
    Wait-For 'the first run finds the synth' { Logged 'Voyager connected.' } 10
    Mark; Send-Key '^g'
    Wait-For 'Get Panel' { (Text-Of 'Edit' 'Preset name') -eq 'Sim A001' }
    [void](Sim 'program 5')
    Wait-For 'a preset change on the synth is followed' { (Text-Of 'Edit' 'Preset name') -eq 'Sim A006' }
    Send-Key '^f'; Wait-For 'Find Setting opens' { (Focus-Name) -eq 'Search' }
    Send-Key 'cutoff{ENTER}'; Wait-For 'Find Setting goes to Cutoff' { (Focus-Name) -eq 'Cutoff' }
    [void](Sim 'cc 19 64'); [void](Sim 'cc 51 0')
    Wait-For 'a knob turned on the synth shows in the editor' { (Focus-Text) -like '128*' }
    Send-Key '^a'; Send-Key '200{ENTER}'
    Wait-For 'a live edit reaches the synth in 14 bits' { (Sim 'state').cutoff -eq 51403 }
    Send-Key '%n'; Wait-For 'Alt+N goes to the name' { (Focus-Name) -eq 'Preset name' }
    Send-Key '^a'; Send-Key 'Live Name'
    Wait-For 'a name edit is sent as a panel dump' { (Sim 'state').panel -eq 'Live Name' }
    if ((Sim 'state').cutoff -ne 51400) { throw "the panel dump changed the cutoff: $((Sim 'state').cutoff)" }
    [void](Sim 'program 7'); Start-Sleep -Milliseconds 1500
    Wait-For 'unsaved changes are kept when the synth changes preset' { (Text-Of 'Edit' 'Preset name') -eq 'Live Name' }
    Send-Key '^g'; Wait-For 'Get Panel asks before replacing them' { (Find-Control 'Button' '*Yes*') -ne [IntPtr]::Zero }
    Send-Key '{ENTER}'; Wait-For 'and then replaces them' { (Text-Of 'Edit' 'Preset name') -eq 'Sim A008' }

    # ---- Librarian ----
    Send-Key '^l'; Wait-For 'Librarian' { (Focus-Name) -like 'Preset slots*' }
    Send-Key '{HOME}'; Send-Key '+{DOWN}'; Send-Key '+{DOWN}'
    Mark; Press 'Fetch selected'
    Wait-For 'fetch three presets' { Logged 'Transfer complete: fetched 3 presets.' }
    Send-Key '%o'; Send-Key '{DOWN}'
    Mark; Press 'Fetch bank dump'
    Wait-For 'fetch bank B in one dump' { Logged 'fetched 128 presets into bank B' } 15
    Send-Key '^f'; Send-Key 'b001{ENTER}'
    Send-Key '{F2}'; Wait-For 'the bank dump is decoded' { (Focus-Text) -eq 'Sim B001' }
    Test-Names 'Rename dialog'
    Send-Key '^a'; Send-Key 'Renamed{ENTER}'; Start-Sleep -Milliseconds 300
    Mark; Press 'Send selected*'
    Wait-For 'sending asks first' { (Find-Control 'Button' '*Yes*') -ne [IntPtr]::Zero }
    Send-Key '{ENTER}'
    Wait-For 'write and verify' { Logged 'wrote and verified 1 preset.' }
    Wait-For 'it is in bank B on the synth' { (Sim 'name 1 0').name -eq 'Renamed' -and (Sim 'name 0 0').name -eq 'Sim A001' }

    # ---- Library files ----
    function File-Dialog($name) {
        Wait-For 'file dialog' { (Focus-Name) -like 'File name*' }
        [Win]::SetText([Win]::Focus(), $name); Send-Key '{ENTER}'
    }
    Mark; Send-Key '^f{ENTER}'; Send-Key '^d'
    Wait-For 'Ctrl+D makes a favourite' { Logged 'B001 Renamed, favourite.' }
    Mark; Send-Key '^+s'; File-Dialog "$backup\library.syx"
    Wait-For 'the library is saved' { Logged 'Saved 131 presets' }
    Send-Key '^n'; Send-Key '%o{HOME}'
    Wait-For 'a new library is empty' { (Find-Control 'SysListView32' '*none found') -ne [IntPtr]::Zero }
    Mark; Send-Key '^o'; File-Dialog "$backup\library.syx"
    Wait-For 'the library is opened' { Logged 'Opened library.syx: 131 presets.' }
    Send-Key '^f{DEL}'; Send-Key '%l'
    Wait-For 'the favourite was saved' { (Find-Control 'SysListView32' 'Preset slots, 1 favourite') -ne [IntPtr]::Zero }
    Send-Key '%l'
    Mark; Send-Key '%f'; Send-Key 'm'; File-Dialog "$backup\library.syx"
    Wait-For 'merging the same library adds nothing' { Logged 'Merged library.syx: 0 presets added, 131 already in the library.' }
    Send-Key '^e'; Start-Sleep -Milliseconds 600; Mark; Send-Key '^+p'
    Wait-For 'Copy Pot Map opens' { (Focus-Name) -eq 'Copy from' }
    Send-Key '+{TAB}'; Wait-For 'From preset' { (Focus-Name) -eq 'From preset' }
    Send-Key 'b001'; Send-Key '{TAB}'; Send-Key '{ENTER}'
    Wait-For 'a pot map comes from the library' { Logged 'Pot map 1 of B001 Renamed' }
    Send-Key '^l'; Start-Sleep -Milliseconds 700; Send-Key '^f'; Send-Key 'b001{ENTER}'

    # ---- Faults ----
    [void](Sim 'fault corrupt'); Mark; Press 'Send selected*'
    Wait-For 'asks again' { (Find-Control 'Button' '*Yes*') -ne [IntPtr]::Zero }
    Send-Key '{ENTER}'
    Wait-For 'a preset stored wrongly is reported' { Logged 'Different when read back: B001' }
    [void](Sim 'fault silent'); Mark; Press 'Fetch selected'
    Wait-For 'no reply is reported' { Logged 'No reply for B001' } 15
    [void](Sim 'fault slow'); Mark; Press 'Fetch selected'
    Wait-For 'a slow reply is accepted' { Logged 'Transfer complete: fetched 1 preset.' } 10
    [void](Sim 'fault none')
    Send-Key '^f'; Send-Key '{DEL}'
    Mark; Press 'Fetch shown'; Start-Sleep -Milliseconds 900; Send-Key '{ESC}'
    Wait-For 'Escape cancels a long fetch' { Logged 'Transfers cancelled: ' }
    [void](Sim 'fault silent'); Mark; Send-Key '^k'
    Wait-For 'a lost connection is reported' { Logged 'Connection to the Voyager lost.' } 10
    [void](Sim 'fault none')
    Wait-For 'and its return' { Logged 'Voyager reconnected.' } 12
    [void](Sim 'fault wrongid'); Mark; [void](Sim 'sendpanel')
    Wait-For 'another device ID is adopted' { Logged 'uses SysEx device ID 6' }
    Mark; Send-Key '^k'
    Wait-For 'and used' { Logged '< F0 04 01 05 02' }
    if ((Sim 'state').bad) { throw "the synth was sent messages it would not understand: $((Sim 'state').bad)" }
    'PASS every message sent was one the synth understands'
} catch { "STOPPED: $_"; $failures++ } finally {
    if ($app -and -not $app.HasExited) { $app.Refresh(); [void]$app.CloseMainWindow(); if (-not $app.WaitForExit(1500)) { $app.Kill(); $app.WaitForExit() } }
    if ($script:pipe) { try { [void](Sim 'quit') } catch {} }
    if ($sim -and -not $sim.WaitForExit(5000)) { $sim.Kill() }
    if (Test-Path $settings) { Remove-Item $settings }
    if ($hadFile) { Copy-Item "$backup\settings.xml" $settings }
    reg delete $key /f *> $null
    $restored = $true
    if ($hadKey) { reg import "$backup\settings.reg" *> $null; $restored = $LASTEXITCODE -eq 0 }
    if ($restored) { Remove-Item $backup -Recurse } else { "Could not restore the registry settings. They are saved in $backup\settings.reg"; $failures++ }
    "failures: $failures"
}
exit $failures
